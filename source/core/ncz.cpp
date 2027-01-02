// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/ncz.hpp"
#include "core/i18n.hpp"

#include <zstd.h>
#include <zstd_errors.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace ltnx::nsp {
namespace {

constexpr size_t kPlain = 0x4000;  // the start of the original, as it is
constexpr size_t kSection = 64, kMaxSections = 4096, kOut = 1024 * 1024;
constexpr uint32_t kMaxBlocks = 1 << 22;
constexpr const char* kDamaged = "The file is damaged.";

template <class T>
T get(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

struct Section {
    uint64_t from = 0, end = 0;
    bool coded = false;
    std::array<uint8_t, 16> key {}, counter {};
};

#ifndef __SWITCH__
// The Switch has this in its processor. For the tests on a PC: slow and simple.
class Aes {
public:
    explicit Aes(const uint8_t* key) {
        for (int i = 0, p = 1, q = 1; i < 255; ++i) {  // p runs over all numbers, q is 1 / p
            p = p ^ (p << 1 & 0xFF) ^ (p & 0x80 ? 0x1B : 0);
            q ^= q << 1, q ^= q << 2, q ^= q << 4, q &= 0xFF;
            if (q & 0x80) q ^= 0x09;
            const auto turn = [q](int n) { return (q << n | q >> (8 - n)) & 0xFF; };
            box_[size_t(p)] = uint8_t(q ^ turn(1) ^ turn(2) ^ turn(3) ^ turn(4) ^ 0x63);
        }
        box_[0] = 0x63;
        std::copy_n(key, 16, keys_.begin());
        uint8_t round = 1;
        for (size_t i = 16; i < keys_.size(); i += 4) {
            std::array<uint8_t, 4> t {keys_[i - 4], keys_[i - 3], keys_[i - 2], keys_[i - 1]};
            if (i % 16 == 0) {
                t = {uint8_t(box_[t[1]] ^ round), box_[t[2]], box_[t[3]], box_[t[0]]};
                round = twice(round);
            }
            for (size_t k = 0; k < 4; ++k) keys_[i + k] = keys_[i - 16 + k] ^ t[k];
        }
    }
    void block(std::array<uint8_t, 16>& b) const {
        for (size_t i = 0; i < 16; ++i) b[i] ^= keys_[i];
        for (size_t round = 1; round <= 10; ++round) {
            std::array<uint8_t, 16> t {};
            for (size_t i = 0; i < 16; ++i) t[i] = box_[b[(i + 4 * (i % 4)) % 16]];
            for (size_t c = 0; round < 10 && c < 16; c += 4) {
                const std::array<uint8_t, 4> a {t[c], t[c + 1], t[c + 2], t[c + 3]};
                const uint8_t all = a[0] ^ a[1] ^ a[2] ^ a[3];
                for (size_t k = 0; k < 4; ++k) t[c + k] = uint8_t(a[k] ^ all ^ twice(a[k] ^ a[(k + 1) % 4]));
            }
            for (size_t i = 0; i < 16; ++i) b[i] = t[i] ^ keys_[round * 16 + i];
        }
    }

private:
    static uint8_t twice(int v) { return uint8_t(v << 1 ^ (v & 0x80 ? 0x1B : 0)); }
    std::array<uint8_t, 256> box_ {};
    std::array<uint8_t, 176> keys_ {};
};
#endif

}  // namespace

void aesCtr(const uint8_t key[16], const uint8_t counter[16], uint64_t at, uint8_t* data, size_t size) {
    // The second half of the counter is the number of the block.
    std::array<uint8_t, 16> c {};
    std::copy_n(counter, 8, c.begin());
    for (size_t i = 0; i < 8; ++i) c[15 - i] = uint8_t(at >> 4 >> (8 * i));
    const size_t skip = at & 15;
#ifdef __SWITCH__
    Aes128CtrContext ctx;
    aes128CtrContextCreate(&ctx, key, c.data());
    uint8_t before[16] {};
    if (skip) aes128CtrCrypt(&ctx, before, before, skip);
    aes128CtrCrypt(&ctx, data, data, size);
#else
    const Aes aes(key);
    std::array<uint8_t, 16> pad {};
    for (size_t i = 0; i < size; ++i) {
        const size_t k = (i + skip) & 15;
        if (i == 0 || k == 0) {
            pad = c;
            aes.block(pad);
            for (size_t n = 15; n >= 8 && ++c[n] == 0;) --n;
        }
        data[i] ^= pad[k];
    }
#endif
}

struct Ncz::State {
    std::function<bool(uint64_t)> begin;
    std::function<bool(const uint8_t*, size_t)> out;
    enum class Step : uint8_t { Head, Kind, Blocks, Data } step = Step::Head;
    std::vector<uint8_t> head;  // what is not used yet of the start
    std::vector<Section> sections;
    uint64_t at = 0, total = 0;  // in the original
    size_t section = 0;
    ZSTD_DStream* zstd = ZSTD_createDStream();
    std::vector<uint8_t> buffer;
    bool between = true;  // zstd: at the end of a frame
    // Cut in blocks, each on its own; one that did not get smaller is there as it was.
    bool blocks = false;
    uint64_t blockSize = 0;
    std::vector<uint32_t> sizes;
    size_t block = 0;
    uint32_t used = 0;  // of the block

    State() = default;
    ~State() { ZSTD_freeDStream(zstd); }
    State(const State&) = delete;
    State& operator=(const State&) = delete;

    bool give(uint8_t* data, size_t size, std::string& error) {
        if (size > total - at) return error = tr(kDamaged), false;
        for (size_t done = 0; done < size;) {
            while (section < sections.size() && sections[section].end <= at + done) ++section;
            size_t n = size - done;
            if (section < sections.size()) {
                const Section& s = sections[section];
                const uint64_t here = at + done;
                n = size_t(std::min<uint64_t>(n, (here < s.from ? s.from : s.end) - here));
                if (s.coded && here >= s.from) aesCtr(s.key.data(), s.counter.data(), here, data + done, n);
            }
            done += n;
        }
        at += size;
        return size == 0 || out(data, size);
    }
    bool unpack(const uint8_t* data, size_t size, std::string& error) {
        ZSTD_inBuffer in {data, size, 0};
        for (;;) {
            ZSTD_outBuffer o {buffer.data(), buffer.size(), 0};
            const size_t before = in.pos;
            const size_t rc = ZSTD_decompressStream(zstd, &o, &in);
            if (ZSTD_isError(rc)) {
                error = ZSTD_getErrorCode(rc) == ZSTD_error_memory_allocation ? tr("There is not enough memory to unpack it. Open HeliumNX over a game, not from the album.") : tr(kDamaged);
                return false;
            }
            if (o.pos || in.pos != before) between = rc == 0;
            if (!give(buffer.data(), o.pos, error)) return false;
            if (in.pos == in.size && o.pos < o.size) return true;
        }
    }
    // The sections and what comes after them. More: needs more of the file.
    enum class Got : uint8_t { More, Yes, No };
    Got readSections() {
        const uint8_t* p = head.data() + kPlain;
        if (head.size() < kPlain + 16) return Got::More;
        const uint64_t n = get<uint64_t>(p + 8);
        if (std::memcmp(p, "NCZSECTN", 8) != 0 || !n || n > kMaxSections) return Got::No;
        if (head.size() < kPlain + 16 + n * kSection) return Got::More;
        total = kPlain;
        for (uint64_t i = 0; i < n; ++i) {
            const uint8_t* e = p + 16 + i * kSection;
            Section s;
            const auto kind = get<uint64_t>(e + 16);
            s.from = get<uint64_t>(e);
            const auto size = get<uint64_t>(e + 8);
            if (s.from > uint64_t(1) << 40 || size > uint64_t(1) << 40) return Got::No;
            s.end = s.from + size, s.coded = kind == 3 || kind == 4;
            std::copy_n(e + 32, 16, s.key.begin()), std::copy_n(e + 48, 16, s.counter.begin());
            if (s.from < (sections.empty() ? 0 : sections.back().end)) return Got::No;
            sections.push_back(s);
            total = std::max(total, s.end);
        }
        return Got::Yes;
    }
    Got readBlocks() {
        if (head.size() < 24) return Got::More;
        const uint32_t n = get<uint32_t>(head.data() + 12);
        const uint8_t power = head[11];
        const auto size = get<uint64_t>(head.data() + 16);
        if (power < 14 || power > 32 || !n || n > kMaxBlocks || size != total - kPlain || (size + (uint64_t(1) << power) - 1) >> power != n) return Got::No;
        if (head.size() < 24 + size_t(n) * 4) return Got::More;
        blockSize = uint64_t(1) << power;
        sizes.resize(n);
        std::memcpy(sizes.data(), head.data() + 24, size_t(n) * 4);
        return Got::Yes;
    }
};

Ncz::Ncz(std::function<bool(uint64_t)> begin, std::function<bool(const uint8_t*, size_t)> out) : s_(std::make_unique<State>()) {
    s_->begin = std::move(begin), s_->out = std::move(out);
    s_->buffer.resize(kOut);
}
Ncz::~Ncz() = default;

bool Ncz::add(const uint8_t* data, size_t size, std::string& error) {
    State& s = *s_;
    using Step = State::Step;
    using Got = State::Got;
    if (s.step != Step::Data) {
        s.head.insert(s.head.end(), data, data + size);
        if (s.step == Step::Head) {
            const Got got = s.readSections();
            if (got == Got::No) return error = tr(kDamaged), false;
            if (got == Got::More) return true;
            if (!s.begin(s.total)) return false;
            std::vector<uint8_t> first(s.head.begin(), s.head.begin() + kPlain);
            s.at = kPlain;
            if (!s.out(first.data(), first.size())) return false;
            s.head.erase(s.head.begin(), s.head.begin() + std::ptrdiff_t(kPlain + 16 + s.sections.size() * kSection));
            s.step = Step::Kind;
        }
        if (s.step == Step::Kind) {
            if (s.head.size() < 8) return true;
            s.blocks = std::memcmp(s.head.data(), "NCZBLOCK", 8) == 0;
            s.step = s.blocks ? Step::Blocks : Step::Data;
        }
        if (s.step == Step::Blocks) {
            const Got got = s.readBlocks();
            if (got == Got::No) return error = tr(kDamaged), false;
            if (got == Got::More) return true;
            s.head.erase(s.head.begin(), s.head.begin() + std::ptrdiff_t(24 + s.sizes.size() * 4));
            s.step = Step::Data;
        }
        const std::vector<uint8_t> rest = std::exchange(s.head, {});
        return rest.empty() || add(rest.data(), rest.size(), error);
    }
    if (!s.blocks) return s.unpack(data, size, error);
    while (size > 0) {
        if (s.block >= s.sizes.size()) return error = tr(kDamaged), false;
        const uint64_t original = std::min(s.blockSize, s.total - kPlain - s.block * s.blockSize);
        const uint32_t packed = s.sizes[s.block];
        const size_t n = std::min<size_t>(size, packed - s.used);
        if (packed >= original) {
            for (size_t done = 0; done < n;) {
                const size_t k = std::min(n - done, s.buffer.size());
                std::memcpy(s.buffer.data(), data + done, k);
                if (!s.give(s.buffer.data(), k, error)) return false;
                done += k;
            }
        } else if (!s.unpack(data, n, error)) return false;
        data += n, size -= n, s.used += uint32_t(n);
        if (s.used < packed) continue;
        ++s.block, s.used = 0;
        if (s.at != kPlain + std::min<uint64_t>(s.block * s.blockSize, s.total - kPlain)) return error = tr(kDamaged), false;
    }
    return true;
}

bool Ncz::finish(std::string& error) {
    if (s_->step == State::Step::Data && s_->at == s_->total && s_->between) return true;
    error = tr(kDamaged);
    return false;
}

}  // namespace ltnx::nsp
