// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/nsp.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

namespace ltnx::nsp {
namespace {

constexpr size_t kHeader = 16, kEntry = 24;
constexpr size_t kMaxFiles = 4096, kMaxNames = 512 * size_t(1024), kMaxText = 64 * size_t(1024);
constexpr size_t kMetaHeader = 32, kPart = 56, kInfo = 24, kMetaInfo = 16;
constexpr uint8_t kDeltaFragment = 6;
constexpr const char* kDamaged = "The file is damaged.";

template <class T>
T get(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}
uint64_t infoSize(const uint8_t* info) { return get<uint32_t>(info + 16) | uint64_t(info[20]) << 32; }

bool endsWith(std::string_view name, std::string_view end) {
    return name.size() >= end.size() && std::equal(end.begin(), end.end(), name.end() - std::ptrdiff_t(end.size()), [](char a, char b) { return a == (b >= 'A' && b <= 'Z' ? char(b + 32) : b); });
}

// How much an update says about older updates, after everything else.
size_t extendedSize(uint8_t type, const uint8_t* head, size_t size) {
    if (type == kPatch && size >= 16) return get<uint32_t>(head + 12);
    if (type == kDataPatch && size >= 24) return get<uint32_t>(head + 20);
    return 0;
}

}  // namespace

std::string toHex(const ContentId& id) {
    constexpr char digits[] = "0123456789abcdef";
    std::string s;
    for (const uint8_t b : id) s += digits[b >> 4], s += digits[b & 15];
    return s;
}

bool fromHex(std::string_view text, ContentId& id) {
    if (text.size() != 32) return false;
    for (size_t i = 0; i < 32; ++i) {
        const char c = text[i];
        const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) return false;
        id[i / 2] = uint8_t(i % 2 ? id[i / 2] | v : v << 4);
    }
    return true;
}

std::string systemVersion(uint32_t v) { return std::to_string(v >> 26) + "." + std::to_string(v >> 20 & 63) + "." + std::to_string(v >> 16 & 15); }

uint64_t Meta::appId() const {
    if (type == kPatch) return id ^ 0x800;
    if (type == kAddOn || type == kDataPatch) return (id ^ 0x1000) & ~uint64_t(0xFFF);
    return id;
}

bool parseMeta(const std::vector<uint8_t>& d, const ContentId& own, uint64_t ownSize, Meta& out) {
    if (d.size() < kMetaHeader) return false;
    out = {};
    out.own = own;
    out.id = get<uint64_t>(d.data()), out.version = get<uint32_t>(d.data() + 8), out.type = d[12];
    const size_t headSize = get<uint16_t>(d.data() + 14), count = get<uint16_t>(d.data() + 16), metas = get<uint16_t>(d.data() + 18);
    const size_t infos = kMetaHeader + headSize, after = infos + count * kPart, end = after + metas * kMetaInfo;
    if (end > d.size()) return false;
    const uint8_t* head = d.data() + kMetaHeader;
    if ((out.type == kApplication || out.type == kPatch) && headSize >= 12) out.needsSystem = get<uint32_t>(head + 8);
    const size_t extended = extendedSize(out.type, head, headSize);
    if (extended > d.size() - end) return false;

    std::vector<uint8_t> list;
    size_t n = 1;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* p = d.data() + infos + i * kPart;
        const uint8_t* info = p + 32;
        if (info[22] == kDeltaFragment) continue;
        Meta::Part part;
        std::copy_n(p, 32, part.hash.begin());
        std::copy_n(info, 16, part.id.begin());
        part.size = infoSize(info);
        out.parts.push_back(part);
        list.insert(list.end(), info, info + kInfo);
        ++n;
    }
    // Head: sizes and counts. Then the part all this came from, the others, and room for the rest.
    std::vector<uint8_t>& r = out.record;
    r.assign(d.begin() + 14, d.begin() + 22);
    r[2] = uint8_t(n), r[3] = uint8_t(n >> 8), r[7] = 0;
    r.insert(r.end(), head, head + headSize);
    std::array<uint8_t, kInfo> self {};
    std::copy(own.begin(), own.end(), self.begin());
    for (size_t i = 0; i < 5; ++i) self[16 + i] = uint8_t(ownSize >> (8 * i));
    r.insert(r.end(), self.begin(), self.end());
    r.insert(r.end(), list.begin(), list.end());
    r.insert(r.end(), d.begin() + std::ptrdiff_t(after), d.begin() + std::ptrdiff_t(end));
    r.resize(r.size() + extended);
    return n > 1 && n <= 0xFFFF;
}

bool Package::fail(std::string why) {
    if (error_.empty()) error_ = std::move(why);
    return false;
}

// False with an error, or without one: more has to come first.
bool Package::readHeader() {
    if (head_.size() < kHeader) return false;
    if (std::memcmp(head_.data(), "PFS0", 4) != 0) return fail("This is not an NSP or NSZ.");
    const size_t count = get<uint32_t>(head_.data() + 4), names = get<uint32_t>(head_.data() + 8);
    if (!count || count > kMaxFiles || names > kMaxNames) return fail(kDamaged);
    const size_t table = kHeader + count * kEntry, size = table + names;
    if (head_.size() < size) return false;
    uint64_t need = 0;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* e = head_.data() + kHeader + i * kEntry;
        File f;
        f.from = get<uint64_t>(e), f.size = get<uint64_t>(e + 8);
        const size_t at = get<uint32_t>(e + 16);
        constexpr uint64_t kHuge = uint64_t(1) << 40;
        if (at >= names || f.from > kHuge || f.size > kHuge) return fail(kDamaged);
        const char* text = reinterpret_cast<const char*>(head_.data()) + table + at;
        const std::string_view name(text, strnlen(text, names - at));
        f.from += size;
        const auto stem = [&](size_t end) { f.stem = std::string(name.substr(0, name.size() - end)); };
        f.packed = endsWith(name, ".ncz");
        if (f.packed || endsWith(name, ".nca")) {
            f.kind = Kind::Content;
            f.real = f.size;
            f.meta = endsWith(name, ".cnmt.nca") || endsWith(name, ".cnmt.ncz");
            stem(f.meta ? 9 : 4);
            if (!fromHex(f.stem, f.id) || !f.size) return fail(kDamaged);
            need += f.size;
        } else if (endsWith(name, ".tik") || endsWith(name, ".cert")) {
            f.kind = endsWith(name, ".tik") ? Kind::Ticket : Kind::Cert;
            stem(f.kind == Kind::Ticket ? 4 : 5);
            if (f.size > kMaxText) return fail(kDamaged);
        }
        files_.push_back(std::move(f));
    }
    std::stable_sort(files_.begin(), files_.end(), [](const File& a, const File& b) { return a.from < b.from; });
    total_ = size;
    for (const File& f : files_) {
        if (f.from < total_) return fail(kDamaged);  // two in one place
        total_ = f.from + f.size;
    }
    if (std::none_of(files_.begin(), files_.end(), [](const File& f) { return f.meta; })) return fail("There is no game, update or DLC in this file.");
    if (need > sink_.freeSpace()) return fail("There is not enough space for it.");
    at_ = size;
    ready_ = true;
    return true;
}

bool Package::startFile() {
    File& f = files_[now_];
    open_ = true;
    if (f.kind != Kind::Content) return true;
    hash_ = std::make_unique<Sha256>();
    if (!f.packed) return sink_.begin(f.id, f.size, error_);
    ncz_ = std::make_unique<Ncz>([this](uint64_t size) {
        File& packed = files_[now_];
        packed.real = size;
        if (size > sink_.freeSpace()) return fail("There is not enough space for it.");
        return sink_.begin(packed.id, size, error_);
    }, [this](const uint8_t* data, size_t size) { return take(data, size); });
    return true;
}

bool Package::take(const uint8_t* data, size_t size) {
    hash_->add(data, size);
    return sink_.write(data, size, error_);
}

bool Package::endFile() {
    File& f = files_[now_++];
    open_ = false;
    if (f.kind != Kind::Content) return true;
    if (f.packed) {
        if (!ncz_->finish(error_)) return false;
        ncz_.reset();
    }
    f.hash = hash_->finish();
    // Its name is the start of its checksum.
    if (!std::equal(f.id.begin(), f.id.end(), f.hash.begin())) return fail("The file is damaged: a part of it is not what it should be.");
    return sink_.end(error_);
}

bool Package::add(const uint8_t* data, size_t size) {
    if (!error_.empty()) return false;
    while (!ready_) {  // byte for byte would do; the header says how much it needs
        if (!size) return true;
        size_t want = kHeader;
        if (head_.size() >= kHeader) want = kHeader + get<uint32_t>(head_.data() + 4) * kEntry + get<uint32_t>(head_.data() + 8);
        const size_t n = std::min(size, want - head_.size());
        head_.insert(head_.end(), data, data + n);
        data += n, size -= n;
        if (!readHeader() && !error_.empty()) return false;
    }
    while (now_ < files_.size()) {
        File& f = files_[now_];
        if (at_ < f.from) {  // nothing belongs here
            const auto n = size_t(std::min<uint64_t>(size, f.from - at_));
            data += n, size -= n, at_ += n;
            if (at_ < f.from) return true;
        }
        if (!open_ && !startFile()) return fail("It could not be written.");
        const auto n = size_t(std::min<uint64_t>(size, f.from + f.size - at_));
        if (n && f.kind == Kind::Content) {
            if (!(f.packed ? ncz_->add(data, n, error_) : take(data, n))) return fail("It could not be written.");
        } else if (n && f.kind != Kind::Skip) {
            f.text.append(reinterpret_cast<const char*>(data), n);
        }
        data += n, size -= n, at_ += n;
        if (at_ < f.from + f.size) return true;
        if (!endFile()) return fail("It could not be written.");
    }
    return true;
}

bool Package::checkParts(const Meta& m) {
    return std::all_of(m.parts.begin(), m.parts.end(), [&](const Meta::Part& p) {
        return std::any_of(files_.begin(), files_.end(), [&](const File& f) { return f.kind == Kind::Content && f.id == p.id && f.real == p.size && f.hash == p.hash; });
    });
}

bool Package::finish() {
    if (!error_.empty()) return false;
    if (!ready_ || now_ < files_.size()) return fail("The file is not complete.");
    std::vector<Meta> metas;
    for (const File& f : files_) {
        if (!f.meta) continue;
        std::vector<uint8_t> cnmt;
        if (!sink_.readMeta(f.id, cnmt, error_)) return fail(kDamaged);
        Meta m;
        if (!parseMeta(cnmt, f.id, f.size, m)) return fail(kDamaged);
        if (m.type != kApplication && m.type != kPatch && m.type != kAddOn && m.type != kDataPatch) return fail("This is a part of the system, not a game. It is left alone.");
        if (!checkParts(m)) return fail("The file is not complete: a part of it is missing.");
        metas.push_back(std::move(m));
    }
    // A game before its updates and DLC.
    std::stable_sort(metas.begin(), metas.end(), [](const Meta& a, const Meta& b) { return a.type < b.type; });
    for (const File& t : files_) {
        if (t.kind != Kind::Ticket) continue;
        const File* cert = nullptr;
        for (const File& c : files_)
            if (c.kind == Kind::Cert && (!cert || c.stem == t.stem)) cert = &c;
        if (!cert) return fail("The file is not complete: the certificate is missing.");
        if (!sink_.ticket(t.text, cert->text, error_)) return fail("The console refused its ticket.");
    }
    const uint32_t now = sink_.systemNow();
    for (const Meta& m : metas) {
        if (!sink_.commit(m, error_)) return fail("The console refused it.");
        if (now && m.needsSystem >> 16 > now >> 16) note_ = "Needs system version " + systemVersion(m.needsSystem) + " to start";
    }
    return true;
}

}  // namespace ltnx::nsp
