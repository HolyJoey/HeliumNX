// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The console's storage of games on a PC, for trying and testing the NSP Installer: a folder. The parts in a
// real package are encrypted, so this only understands ones made for it, with the description in the open.
#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/nsp.hpp"

namespace ltnx {

class FolderSink : public nsp::Sink {
public:
    explicit FolderSink(std::string dir) : dir_(std::move(dir)) {
        std::error_code e;
        std::filesystem::create_directories(dir_, e);
    }
    ~FolderSink() override {
        if (file_) std::fclose(file_);
        std::error_code e;
        for (const std::string& p : parts_) std::filesystem::remove(p, e);
    }
    uint64_t freeSpace() override { return 100'000'000'000ULL; }
    bool begin(const nsp::ContentId& id, uint64_t, std::string&) override {
        parts_.push_back(dir_ + "/" + nsp::toHex(id) + ".part");
        file_ = std::fopen(parts_.back().c_str(), "wb");
        return file_ != nullptr;
    }
    bool write(const uint8_t* data, size_t size, std::string&) override { return std::fwrite(data, 1, size, file_) == size; }
    bool end(std::string&) override { return std::fclose(std::exchange(file_, nullptr)) == 0; }
    bool readMeta(const nsp::ContentId& id, std::vector<uint8_t>& cnmt, std::string&) override {
        std::ifstream f(dir_ + "/" + nsp::toHex(id) + ".part", std::ios::binary);
        cnmt.assign(std::istreambuf_iterator<char>(f), {});
        return !cnmt.empty();
    }
    bool ticket(const std::string&, const std::string&, std::string&) override { return ++tickets, true; }
    bool commit(const nsp::Meta& m, std::string&) override {
        std::error_code e;
        auto keep = [&](const nsp::ContentId& id) {
            const std::string to = dir_ + "/" + nsp::toHex(id);
            std::filesystem::rename(to + ".part", to, e);
        };
        keep(m.own);
        for (const auto& p : m.parts) keep(p.id);
        return !e;
    }
    uint32_t systemNow() override { return 20u << 26 | 1u << 20; }
    int tickets = 0;

private:
    std::string dir_;
    std::vector<std::string> parts_;
    FILE* file_ = nullptr;
};

}  // namespace ltnx
