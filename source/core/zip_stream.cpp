// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/zip_stream.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <ctime>
#include <utility>

#ifdef __ARM_FEATURE_CRC32
#include <arm_acle.h>
#endif

namespace ltnx {
namespace {

constexpr uint64_t kMax32 = 0xFFFFFFFFULL;
constexpr uint64_t kMax16 = 0xFFFF;

void put(std::string& s, uint64_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) s += char(v >> (8 * i));
}
uint32_t low(uint64_t v) { return uint32_t(std::min(v, kMax32)); }
bool big(uint64_t v) { return v >= kMax32; }
std::string nameOf(const ZipItem& i) { return i.path.substr(i.skip) + (i.folder ? "/" : ""); }
// UTF-8 names, and for a file: its checksum comes after it.
uint16_t flags(const ZipItem& i) { return i.folder ? 0x0800 : 0x0808; }

#ifndef __ARM_FEATURE_CRC32
constexpr std::array<uint32_t, 256> makeTable() {
    std::array<uint32_t, 256> t {};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ ((c & 1) ? 0xEDB88320U : 0);
        t[i] = c;
    }
    return t;
}
constexpr std::array<uint32_t, 256> kTable = makeTable();
#endif

}  // namespace

uint32_t crc32(uint32_t crc, const void* data, size_t size) {
    const auto* p = static_cast<const uint8_t*>(data);
    crc = ~crc;
#ifdef __ARM_FEATURE_CRC32
    for (; size >= 8; size -= 8, p += 8) {
        uint64_t v = 0;
        std::memcpy(&v, p, 8);
        crc = __crc32d(crc, v);
    }
    for (; size; --size) crc = __crc32b(crc, *p++);
#else
    for (; size; --size) crc = (crc >> 8) ^ kTable[(crc ^ *p++) & 0xFF];
#endif
    return ~crc;
}

ZipStream::ZipStream(std::vector<ZipItem> items, std::function<void(int)> told) : items_(std::move(items)), done_(items_.size()), told_(std::move(told)) {
    const std::time_t now = std::time(nullptr);
    std::tm t {};
    if (localtime_r(&now, &t) && t.tm_year >= 80) {
        date_ = uint16_t(((t.tm_year - 80) << 9) | ((t.tm_mon + 1) << 5) | t.tm_mday);
        time_ = uint16_t((t.tm_hour << 11) | (t.tm_min << 5) | (t.tm_sec / 2));
    } else date_ = 0x21;  // 1 January 1980
    uint64_t at = 0, list = 0;
    for (size_t i = 0; i < items_.size(); ++i) {
        done_[i].at = at;
        at += local(items_[i]).size() + (items_[i].folder ? 0 : items_[i].size + after(items_[i], 0).size());
        list += central(items_[i], done_[i]).size();
    }
    central_ = at;
    total_ = at + list + end(at, list).size();
}

ZipStream::~ZipStream() {
    if (file_) std::fclose(file_);
    if (told_ && sent_ < total_) told_(-1);
}

std::string ZipStream::local(const ZipItem& i) const {
    const std::string name = nameOf(i);
    std::string s = "PK\x03\x04";
    put(s, big(i.size) ? 45 : 20, 2), put(s, flags(i), 2), put(s, 0, 2), put(s, time_, 2), put(s, date_, 2), put(s, 0, 4);
    put(s, low(i.size), 4), put(s, low(i.size), 4), put(s, name.size(), 2), put(s, big(i.size) ? 20 : 0, 2);
    s += name;
    if (big(i.size)) put(s, 1, 2), put(s, 16, 2), put(s, i.size, 8), put(s, i.size, 8);
    return s;
}

std::string ZipStream::after(const ZipItem& i, uint32_t crc) const {
    std::string s = "PK\x07\x08";
    const int wide = big(i.size) ? 8 : 4;
    put(s, crc, 4), put(s, i.size, wide), put(s, i.size, wide);
    return s;
}

std::string ZipStream::central(const ZipItem& i, const Done& d) const {
    const std::string name = nameOf(i);
    std::string more, s = "PK\x01\x02";
    if (big(i.size)) put(more, i.size, 8), put(more, i.size, 8);
    if (big(d.at)) put(more, d.at, 8);
    const int version = more.empty() ? 20 : 45;
    put(s, uint64_t(version), 2), put(s, uint64_t(version), 2), put(s, flags(i), 2), put(s, 0, 2), put(s, time_, 2), put(s, date_, 2), put(s, d.crc, 4);
    put(s, low(i.size), 4), put(s, low(i.size), 4), put(s, name.size(), 2), put(s, more.empty() ? 0 : more.size() + 4, 2);
    put(s, 0, 2), put(s, 0, 2), put(s, 0, 2), put(s, i.folder ? 0x10 : 0, 4), put(s, low(d.at), 4);
    s += name;
    if (!more.empty()) put(s, 1, 2), put(s, more.size(), 2), s += more;
    return s;
}

std::string ZipStream::end(uint64_t at, uint64_t bytes) const {
    const uint64_t n = items_.size();
    std::string s;
    if (n >= kMax16 || big(at) || big(bytes)) {
        s = "PK\x06\x06";
        put(s, 44, 8), put(s, 45, 2), put(s, 45, 2), put(s, 0, 4), put(s, 0, 4), put(s, n, 8), put(s, n, 8), put(s, bytes, 8), put(s, at, 8);
        s += "PK\x06\x07";
        put(s, 0, 4), put(s, at + bytes, 8), put(s, 1, 4);
    }
    s += "PK\x05\x06";
    put(s, 0, 4), put(s, std::min(n, kMax16), 2), put(s, std::min(n, kMax16), 2), put(s, low(bytes), 4), put(s, low(at), 4), put(s, 0, 2);
    return s;
}

// What comes after what was sent so far. False: that is not possible.
bool ZipStream::next() {
    text_.clear(), textAt_ = 0;
    if (files_ && index_ < items_.size()) {
        const ZipItem& i = items_[index_];
        if (!open_) {
            text_ = local(i);
            if (i.folder) return ++index_, true;
            file_ = std::fopen(i.path.c_str(), "rb");
            if (!file_) return failed_ = i.path, false;
            open_ = true, left_ = i.size;
            return true;
        }
        std::fclose(std::exchange(file_, nullptr));
        text_ = after(i, done_[index_].crc);
        open_ = false, ++index_;
        return true;
    }
    if (std::exchange(files_, false)) index_ = 0;
    if (index_ < items_.size()) text_ = central(items_[index_], done_[index_]), ++index_;
    else if (index_++ == items_.size()) text_ = end(central_, sent_ - central_);
    else return false;
    return true;
}

bool ZipStream::read(char* out, size_t n) {
    if (!failed_.empty()) return false;
    while (n) {
        size_t some = std::min(n, text_.size() - textAt_);
        if (some) {
            std::memcpy(out, text_.data() + textAt_, some);
            textAt_ += some;
        } else if (left_) {
            some = size_t(std::min<uint64_t>(n, left_));
            if (std::fread(out, 1, some, file_) != some) return failed_ = items_[index_].path, false;
            done_[index_].crc = crc32(done_[index_].crc, out, some);
            left_ -= some;
        } else {
            if (!next()) return false;
            continue;
        }
        out += some, n -= some, sent_ += some;
    }
    const int percent = total_ ? int(sent_ * 100 / total_) : 100;
    if (told_ && percent != std::exchange(percent_, percent)) told_(sent_ == total_ ? 100 : std::min(percent, 99));
    return true;
}

}  // namespace ltnx
