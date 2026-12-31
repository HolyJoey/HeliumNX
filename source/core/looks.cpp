// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/looks.hpp"


#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>

#include "core/config.hpp"
#include "core/fs.hpp"
#include "core/json.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {
constexpr const char* kLooksPath = "/config/HeliumNX/apps.json";
}

bool isPlainFileName(std::string_view name) {
    return !name.empty() && name.size() < 200 && name.find_first_of("/\\:") == std::string_view::npos && name != "." && name != "..";
}

bool isPictureFile(std::string_view file) {
    const std::string_view folder = folderOf(file);
    return isPlainFileName(file.substr(folder.size())) &&
           (folder.empty() || std::find(std::begin(kPictureFolders), std::end(kPictureFolders), folder) != std::end(kPictureFolders));
}

const AppLook& LookStore::get(const std::string& key) const {
    static const AppLook none;
    const auto it = items.find(key);
    return it == items.end() ? none : it->second;
}

std::map<std::string, std::string> LookStore::names() const {
    std::map<std::string, std::string> out;
    for (const auto& [key, l] : items)
        if (!l.name.empty()) out.emplace(key, l.name);
    return out;
}

std::string cutName(std::string base, const PictureCut& cut) {
    if (base.size() > 150) {
        size_t from = base.size() - 150;
        while (from < base.size() && (uint8_t(base[from]) & 0xC0) == 0x80) ++from;  // not through a character
        base.erase(0, from);
    }
    char head[40];
    std::snprintf(head, sizeof head, "cut-%03d-%04d-%04d-", std::clamp(cut.zoom, 100, 300), std::clamp(cut.x, 0, 1000), std::clamp(cut.y, 0, 1000));
    return head + base + ".jpg";
}

bool parseCutName(std::string_view name, std::string& base, PictureCut& cut) {
    constexpr size_t kHead = 18, kEnd = 4;  // "cut-120-0500-0500-", ".jpg"
    if (name.size() <= kHead + kEnd || !name.starts_with("cut-") || !name.ends_with(".jpg")) return false;
    int numbers[3] {};
    size_t at = 4;
    for (int i = 0; i < 3; ++i) {
        const size_t end = at + (i ? 4 : 3);
        for (; at < end; ++at) {
            if (name[at] < '0' || name[at] > '9') return false;
            numbers[i] = numbers[i] * 10 + (name[at] - '0');
        }
        if (name[at++] != '-') return false;
    }
    if (numbers[0] < 100 || numbers[0] > 300 || numbers[1] > 1000 || numbers[2] > 1000) return false;
    cut = {numbers[0], numbers[1], numbers[2]};
    base = name.substr(kHead, name.size() - kHead - kEnd);
    return true;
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
    const json::Doc doc(json);
    if (!doc) return false;
    yyjson_val* apps = yyjson_obj_get(doc.root(), "apps");
    const bool ok = yyjson_is_obj(apps);
    if (ok) {
        LookStore s;
        s.fresh = false;
        size_t i, max;
        yyjson_val *k, *v;
        yyjson_obj_foreach(apps, i, max, k, v) {
            AppLook l;
            auto file = [&](const char* name, std::string& to) {
                if (const char* p = yyjson_get_str(yyjson_obj_get(v, name)); p && isPictureFile(p)) to = p;
            };
            file("picture", l.picture), file("background", l.hero), file("cover", l.cover), file("logo", l.logo), file("stageCard", l.card);
            if (const char* own = yyjson_get_str(yyjson_obj_get(v, "name"))) l.name = own;
            if (yyjson_val* g = yyjson_obj_get(v, "steamGridGame")) {
                l.game = std::max<int64_t>(0, yyjson_get_sint(yyjson_obj_get(g, "id")));
                if (const char* name = yyjson_get_str(yyjson_obj_get(g, "name")); name && l.game) l.gameName = name;
            }
            l.hidden = yyjson_get_bool(yyjson_obj_get(v, "hidden"));
            l.opened = yyjson_get_bool(yyjson_obj_get(v, "opened"));
            l.firstSeen = uint64_t(std::max<int64_t>(0, yyjson_get_sint(yyjson_obj_get(v, "firstSeen"))));
            s.items[yyjson_get_str(k)] = l;
        }
        out = std::move(s);
    }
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
        if (!l.card.empty()) yyjson_mut_obj_add_str(doc, v, "stageCard", l.card.c_str());
        if (!l.name.empty()) yyjson_mut_obj_add_str(doc, v, "name", l.name.c_str());
        if (l.game) {
            yyjson_mut_val* g = yyjson_mut_obj_add_obj(doc, v, "steamGridGame");
            yyjson_mut_obj_add_sint(doc, g, "id", l.game);
            yyjson_mut_obj_add_str(doc, g, "name", l.gameName.c_str());
        }
        if (l.hidden) yyjson_mut_obj_add_bool(doc, v, "hidden", true);
        if (l.opened) yyjson_mut_obj_add_bool(doc, v, "opened", true);
        if (l.firstSeen) yyjson_mut_obj_add_sint(doc, v, "firstSeen", int64_t(l.firstSeen));
    }
    return json::finish(doc, YYJSON_WRITE_PRETTY_TWO_SPACES);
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
    return !text.empty() && fs::makeDirs("/config/HeliumNX") && fs::writeFileAtomic(kLooksPath, text);
}

}  // namespace ltnx
