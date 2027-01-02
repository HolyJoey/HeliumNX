// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace ltnx {

namespace i18n {

// Loads translation tables from langDir (currently ru.tsv) and activates the
// language reported by the system. Must be called once on the main thread
// before worker threads start.
void init(const std::string& langDir, std::string_view language);

// Switches the active language at runtime (thread-safe).
void setLanguage(std::string_view language);

// True when Russian localization is active.
bool isRussian();

// Loads a single TSV table (key<TAB>value, UTF-8). Only intended for init() and
// unit tests (not thread-safe with concurrent tr() calls).
bool loadFromFile(const std::string& path);
bool loadFromMemory(std::string_view data);
void clear();
size_t entryCount();

}  // namespace i18n

// Looks up text in the active translation table. Returns text unchanged when
// English is active or no translation is present. Returned pointer stays valid
// until the next loadFrom*/clear() call.
const char* tr(const char* text);
std::string tr(const std::string& text);

// Translates a template string and replaces {0} (and {1}, {2}) placeholders.
std::string trf(const char* text, std::string_view a);
std::string trf(const char* text, std::string_view a, std::string_view b);
std::string trf(const char* text, std::string_view a, std::string_view b, std::string_view c);

}  // namespace ltnx
