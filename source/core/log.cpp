// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/log.hpp"

#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>

#include "core/fs.hpp"

namespace ltnx::log {
namespace {

constexpr const char* kDir = "/config/HeliumNX";
constexpr const char* kPath = "/config/HeliumNX/log.txt";
constexpr const char* kOldPath = "/config/HeliumNX/log.old.txt";
constexpr long kMaxSize = 256 * 1024L;

FILE* g_file = nullptr;
std::recursive_mutex g_mutex;  // the scan and icon workers log too

}  // namespace

void open() {
    std::lock_guard<std::recursive_mutex> lock(g_mutex);
    if (g_file || !fs::makeDirs(kDir)) return;
    if (fs::fileSize(kPath) > kMaxSize) fs::renameFile(kPath, kOldPath);
    g_file = fs::openAppend(kPath);
}

void close() {
    std::lock_guard<std::recursive_mutex> lock(g_mutex);
    if (!g_file) return;
    std::fclose(g_file);
    g_file = nullptr;
}

void keep() {
    std::lock_guard<std::recursive_mutex> lock(g_mutex);
    if (g_file) fsync(fileno(g_file));
}

std::string text() {
    std::lock_guard<std::recursive_mutex> lock(g_mutex);
    const bool was = g_file != nullptr;
    close();
    std::string s;
    fs::readFile(kPath, s, 1024 * size_t(1024));
    if (was) g_file = fs::openAppend(kPath);
    return s;
}

void write(const char* fmt, ...) {
    char line[512];
    std::time_t t = std::time(nullptr);
    std::tm tm {};
    localtime_r(&t, &tm);
    int n = int(std::strftime(line, sizeof line, "%Y-%m-%d %H:%M:%S ", &tm));

    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line + n, sizeof line - size_t(n), fmt, ap);
    va_end(ap);

    std::lock_guard<std::recursive_mutex> lock(g_mutex);
    if (g_file) {
        std::fputs(line, g_file);
        std::fputc('\n', g_file);
        std::fflush(g_file);
    }
#ifndef __SWITCH__
    std::fprintf(stderr, "%s\n", line);
#endif
}

}  // namespace ltnx::log
