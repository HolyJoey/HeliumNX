// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/i18n.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <utility>
#include <vector>

namespace ltnx {

namespace {

struct Entry {
    size_t keyOffset = 0;
    size_t keyLen = 0;
    size_t valOffset = 0;
    size_t valLen = 0;
};

std::string g_blob;
std::vector<Entry> g_entries;
std::atomic<bool> g_russian {false};

std::string_view keyOf(const Entry& e) {
    return std::string_view(g_blob.data() + e.keyOffset, e.keyLen);
}

bool appendUnescaped(std::string_view raw, std::string& out, size_t& offset, size_t& len) {
    offset = out.size();
    for (size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        if (c == '\\' && i + 1 < raw.size()) {
            const char next = raw[i + 1];
            if (next == 'n') {
                out.push_back('\n');
                ++i;
                continue;
            }
            if (next == 't') {
                out.push_back('\t');
                ++i;
                continue;
            }
            if (next == '\\') {
                out.push_back('\\');
                ++i;
                continue;
            }
        }
        out.push_back(c);
    }
    len = out.size() - offset;
    out.push_back('\0');
    return len > 0;
}

bool isRussianCode(std::string_view language) {
    return language == "ru" || language.starts_with("ru-") || language.starts_with("ru_");
}

std::string replacePlaceholder(std::string_view tmpl, std::string_view a, bool hasB, std::string_view b, bool hasC = false, std::string_view c = {}) {
    std::string out;
    out.reserve(tmpl.size() + a.size() + (hasB ? b.size() : 0) + (hasC ? c.size() : 0));
    for (size_t i = 0; i < tmpl.size(); ++i) {
        if (tmpl[i] == '{' && i + 2 < tmpl.size() && tmpl[i + 2] == '}') {
            if (tmpl[i + 1] == '0') {
                out.append(a);
                i += 2;
                continue;
            }
            if (hasB && tmpl[i + 1] == '1') {
                out.append(b);
                i += 2;
                continue;
            }
            if (hasC && tmpl[i + 1] == '2') {
                out.append(c);
                i += 2;
                continue;
            }
        }
        out.push_back(tmpl[i]);
    }
    return out;
}

}  // namespace

namespace i18n {

void clear() {
    g_entries.clear();
    g_blob.clear();
    g_russian.store(false, std::memory_order_release);
}

bool loadFromMemory(std::string_view data) {
    g_entries.clear();
    g_blob.clear();
    g_blob.reserve(data.size() + 64);

    size_t pos = 0;
    while (pos < data.size()) {
        size_t end = data.find('\n', pos);
        if (end == std::string_view::npos) end = data.size();
        std::string_view line = data.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty() || line.front() == '#') continue;
        const size_t tab = line.find('\t');
        if (tab == std::string_view::npos) continue;
        const std::string_view rawKey = line.substr(0, tab);
        const std::string_view rawVal = line.substr(tab + 1);
        Entry e;
        if (!appendUnescaped(rawKey, g_blob, e.keyOffset, e.keyLen)) continue;
        if (!appendUnescaped(rawVal, g_blob, e.valOffset, e.valLen)) {
            g_blob.resize(e.keyOffset);
            continue;
        }
        g_entries.push_back(e);
    }

    std::sort(g_entries.begin(), g_entries.end(), [](const Entry& a, const Entry& b) {
        return keyOf(a) < keyOf(b);
    });
    // Keep the last entry if a duplicate key ever slips in.
    std::vector<Entry> dedup;
    dedup.reserve(g_entries.size());
    for (const Entry& e : g_entries) {
        if (!dedup.empty() && keyOf(dedup.back()) == keyOf(e)) dedup.back() = e;
        else dedup.push_back(e);
    }
    g_entries.swap(dedup);
    return !g_entries.empty();
}

bool loadFromFile(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string data;
    char buf[4096];
    while (const size_t n = std::fread(buf, 1, sizeof buf, f)) {
        data.append(buf, n);
        if (data.size() > 4 * size_t(1024) * 1024) {
            std::fclose(f);
            return false;
        }
    }
    std::fclose(f);
    return loadFromMemory(data);
}

void init(const std::string& langDir, std::string_view language) {
    const std::string sep = (!langDir.empty() && langDir.back() == '/') ? "" : "/";
    loadFromFile(langDir + sep + "ru.tsv");
    setLanguage(language);
}

void setLanguage(std::string_view language) {
    g_russian.store(isRussianCode(language), std::memory_order_release);
}

bool isRussian() {
    return g_russian.load(std::memory_order_acquire);
}

size_t entryCount() {
    return g_entries.size();
}

}  // namespace i18n

const char* tr(const char* text) {
    if (!text || !*text || !i18n::isRussian() || g_entries.empty()) return text;
    const std::string_view key(text);
    const auto it = std::lower_bound(g_entries.begin(), g_entries.end(), key,
                                     [](const Entry& e, std::string_view k) { return keyOf(e) < k; });
    if (it != g_entries.end() && keyOf(*it) == key) return g_blob.c_str() + it->valOffset;
    return text;
}

std::string tr(const std::string& text) {
    return std::string(tr(text.c_str()));
}

std::string trf(const char* text, std::string_view a) {
    return replacePlaceholder(tr(text), a, false, {});
}

std::string trf(const char* text, std::string_view a, std::string_view b) {
    return replacePlaceholder(tr(text), a, true, b);
}

std::string trf(const char* text, std::string_view a, std::string_view b, std::string_view c) {
    return replacePlaceholder(tr(text), a, true, b, true, c);
}

}  // namespace ltnx
