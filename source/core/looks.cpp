// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/looks.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cstdlib>

#include "core/config.hpp"
#include "core/fs.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {
constexpr const char* kLooksPath = "/config/HolyLauncher/apps.json";
}

bool isPlainFileName(std::string_view name) {
    return !name.empty() && name.size() < 200 && name.find_first_of("/\\:") == std::string_view::npos && name != "." && name != "..";
}

const AppLook& LookStore::get(const std::string& key) const {
    static const AppLook none;
    const auto it = items.find(key);
    return it == items.end() ? none : it->second;
}

bool LookStore::note(const std::vector<AppEntry>& catalog, uint64_t now) {
    bool added = false;
    for (const auto& e : catalog) {
        const auto [it, isFirst] = items.try_emplace(entryKey(e));
        if (!isFirst) continue;
        it->second.firstSeen = fresh ? 0 : now;
        added = true;
    }
    if (added) fresh = false;
    return added;
}

bool LookStore::isNew(const std::string& key, uint64_t now) const {
    const AppLook& l = get(key);
    return l.firstSeen && !l.opened && now >= l.firstSeen && now - l.firstSeen < kNewSeconds;
}

bool parseLooks(std::string_view json, LookStore& out) {
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) return false;
    yyjson_val* apps = yyjson_obj_get(yyjson_doc_get_root(doc), "apps");
    const bool ok = yyjson_is_obj(apps);
    if (ok) {
        LookStore s;
        s.fresh = false;
        size_t i, max;
        yyjson_val *k, *v;
        yyjson_obj_foreach(apps, i, max, k, v) {
            AppLook l;
            auto file = [&](const char* name, std::string& to) {
                if (const char* p = yyjson_get_str(yyjson_obj_get(v, name)); p && isPlainFileName(p)) to = p;
            };
            file("picture", l.picture), file("background", l.hero), file("cover", l.cover), file("logo", l.logo);
            l.hidden = yyjson_get_bool(yyjson_obj_get(v, "hidden"));
            l.opened = yyjson_get_bool(yyjson_obj_get(v, "opened"));
            l.firstSeen = uint64_t(std::max<int64_t>(0, yyjson_get_sint(yyjson_obj_get(v, "firstSeen"))));
            s.items[yyjson_get_str(k)] = l;
        }
        out = std::move(s);
    }
    yyjson_doc_free(doc);
    return ok;
}

std::string serializeLooks(const LookStore& s) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "version", 1);
    yyjson_mut_val* apps = yyjson_mut_obj_add_obj(doc, root, "apps");
    for (const auto& [key, l] : s.items) {
        yyjson_mut_val* v = yyjson_mut_obj_add_obj(doc, apps, key.c_str());  // s outlives the write
        if (!l.picture.empty()) yyjson_mut_obj_add_str(doc, v, "picture", l.picture.c_str());
        if (!l.hero.empty()) yyjson_mut_obj_add_str(doc, v, "background", l.hero.c_str());
        if (!l.cover.empty()) yyjson_mut_obj_add_str(doc, v, "cover", l.cover.c_str());
        if (!l.logo.empty()) yyjson_mut_obj_add_str(doc, v, "logo", l.logo.c_str());
        if (l.hidden) yyjson_mut_obj_add_bool(doc, v, "hidden", true);
        if (l.opened) yyjson_mut_obj_add_bool(doc, v, "opened", true);
        if (l.firstSeen) yyjson_mut_obj_add_sint(doc, v, "firstSeen", int64_t(l.firstSeen));
    }
    size_t len = 0;
    char* text = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, &len);
    std::string out = text ? std::string(text, len) : std::string();
    std::free(text);
    yyjson_mut_doc_free(doc);
    return out;
}

LookStore loadLooks() {
    LookStore s;
    std::string text;
    if (!fs::readFile(kLooksPath, text) && !fs::readFile(std::string(kLooksPath) + ".tmp", text)) return s;
    if (!parseLooks(text, s)) {
        LOG("config: apps.json is broken, kept as apps.json.bak");
        fs::renameFile(kLooksPath, std::string(kLooksPath) + ".bak");
    }
    return s;
}

bool saveLooks(const LookStore& s) {
    const std::string text = serializeLooks(s);
    return !text.empty() && fs::makeDirs("/config/HolyLauncher") && fs::writeFileAtomic(kLooksPath, text);
}

}  // namespace ltnx
