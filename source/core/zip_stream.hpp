// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// A folder as one zip file, made while it is sent: nothing is written to the SD card, and the size is known from
// the start. The files are stored as they are. ZIP64 where it is needed (4 GB, 65535 files).
#pragma once

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace ltnx {

struct ZipItem {
    std::string path;  // the real one
    size_t skip = 0;   // what comes after this many letters is its name in the zip
    uint64_t size = 0;
    bool folder = false;
};

uint32_t crc32(uint32_t crc, const void* data, size_t size);

class ZipStream {
public:
    // told: the percentage so far; 100 when all of it is read, -1 when it stops before that.
    ZipStream(std::vector<ZipItem> items, std::function<void(int percent)> told);
    ~ZipStream();
    ZipStream(const ZipStream&) = delete;
    ZipStream& operator=(const ZipStream&) = delete;

    uint64_t size() const { return total_; }
    // The next n bytes, no more than there are left. False: a file could not be read, or is shorter now.
    bool read(char* out, size_t n);
    const std::string& failed() const { return failed_; }

private:
    struct Done {
        uint64_t at = 0;
        uint32_t crc = 0;
    };
    std::string local(const ZipItem& i) const;
    std::string after(const ZipItem& i, uint32_t crc) const;
    std::string central(const ZipItem& i, const Done& d) const;
    std::string end(uint64_t at, uint64_t bytes) const;
    bool next();

    std::vector<ZipItem> items_;
    std::vector<Done> done_;
    std::function<void(int)> told_;
    uint16_t date_ = 0, time_ = 0;
    uint64_t total_ = 0, central_ = 0, sent_ = 0;
    std::string text_, failed_;  // headers on their way
    size_t textAt_ = 0, index_ = 0;
    bool files_ = true, open_ = false;  // first all files, then the list of them
    FILE* file_ = nullptr;
    uint64_t left_ = 0;
    int percent_ = -1;
};

}  // namespace ltnx
