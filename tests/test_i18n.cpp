// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "core/clock.hpp"
#include "core/i18n.hpp"

#define CHECK(cond)                                                                          \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
            std::exit(1);                                                                    \
        }                                                                                    \
    } while (0)

using namespace ltnx;

namespace {

std::vector<std::string> printfSpecifiers(const std::string& s) {
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%' || i + 1 >= s.size()) continue;
        const size_t start = i++;
        if (s[i] == '%') {
            out.push_back("%%");
            continue;
        }
        while (i < s.size() && std::strchr("-+0#.0123456789hlLzjt$", s[i])) ++i;
        // Only treat real printf conversion specifiers (not prose like "% of ").
        if (i < s.size() && std::strchr("diuoxXfFeEgGaAcspn", s[i])) out.push_back(s.substr(start, i - start + 1));
    }
    return out;
}

void checkTsvIntegrity(const std::string& path) {
    std::ifstream f(path);
    CHECK(f.is_open());
    std::set<std::string> seen;
    std::string line;
    size_t count = 0;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        const size_t tab = line.find('\t');
        CHECK(tab != std::string::npos);
        const std::string key = line.substr(0, tab);
        const std::string val = line.substr(tab + 1);
        CHECK(!key.empty());
        CHECK(!val.empty());
        CHECK(seen.insert(key).second);
        CHECK(printfSpecifiers(key) == printfSpecifiers(val));
        for (const char* ph : {"{0}", "{1}", "{2}"}) {
            CHECK((key.find(ph) != std::string::npos) == (val.find(ph) != std::string::npos));
        }
        ++count;
    }
    CHECK(count > 500);
}

}  // namespace

int main() {
    // Default state: English.
    CHECK(!i18n::isRussian());
    CHECK(std::strcmp(tr("Games"), "Games") == 0);

    std::tm tm {};
    tm.tm_year = 126;
    tm.tm_mon = 11;   // December
    tm.tm_mday = 3;
    tm.tm_wday = 4;   // Thursday
    AppSettings s;
    CHECK(dateText(tm, s) == "3 December");
    CHECK(dayText(tm) == "Thursday");

    // Load and validate the bundled Russian dictionary.
    const std::string tsvPath = std::string(LTNX_ROMFS) + "/lang/ru.tsv";
    checkTsvIntegrity(tsvPath);

    i18n::init(std::string(LTNX_ROMFS) + "/lang", "en-GB");
    CHECK(!i18n::isRussian());
    CHECK(i18n::entryCount() > 500);
    CHECK(std::strcmp(tr("Games"), "Games") == 0);

    // Switch to Russian.
    i18n::setLanguage("ru");
    CHECK(i18n::isRussian());
    CHECK(std::string(tr("Games")) == "\xD0\x98\xD0\xB3\xD1\x80\xD1\x8B");
    CHECK(std::string(tr("New")) == "\xD0\x9D\xD0\xBE\xD0\xB2\xD0\xBE\xD0\xB5");
    CHECK(std::string(tr("Nothing matches \xE2\x80\x9C")) == "\xD0\x9D\xD0\xB5 \xD0\xBD\xD0\xB0\xD0\xB9\xD0\xB4\xD0\xB5\xD0\xBD\xD0\xBE: \xC2\xAB");
    CHECK(trf("Close {0} first.", "Demo") == "\xD0\xA1\xD0\xBD\xD0\xB0\xD1\x87\xD0\xB0\xD0\xBB\xD0\xB0 \xD0\xB7\xD0\xB0\xD0\xBA\xD1\x80\xD0\xBE\xD0\xB9\xD1\x82\xD0\xB5 Demo.");
    CHECK(trf("{0} is in {1} now.", "Game", "Fav") == "Game \xD1\x82\xD0\xB5\xD0\xBF\xD0\xB5\xD1\x80\xD1\x8C \xD0\xB2 \xD0\xB3\xD1\x80\xD1\x83\xD0\xBF\xD0\xBF\xD0\xB5 \xC2\xAB" "Fav\xC2\xBB.");
    CHECK(std::strcmp(tr("UnknownStringThatIsNotInTable"), "UnknownStringThatIsNotInTable") == 0);
    CHECK(dateText(tm, s) == "3 \xD0\xB4\xD0\xB5\xD0\xBA\xD0\xB0\xD0\xB1\xD1\x80\xD1\x8F");
    CHECK(dayText(tm) == "\xD0\xA7\xD0\xB5\xD1\x82\xD0\xB2\xD0\xB5\xD1\x80\xD0\xB3");

    // Regional Russian code works too.
    i18n::setLanguage("ru-RU");
    CHECK(i18n::isRussian());

    // Switching back to English restores original output immediately.
    i18n::setLanguage("en-US");
    CHECK(!i18n::isRussian());
    CHECK(std::strcmp(tr("Games"), "Games") == 0);
    CHECK(dateText(tm, s) == "3 December");
    CHECK(dayText(tm) == "Thursday");

    std::printf("ok (%zu entries)\n", i18n::entryCount());
    return 0;
}
