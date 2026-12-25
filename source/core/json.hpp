// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Reading and writing JSON with yyjson, without having to free anything.
#pragma once

#include <yyjson.h>

#include <cstdlib>
#include <string>
#include <string_view>

namespace ltnx::json {

class Doc {
public:
    explicit Doc(std::string_view text) : doc_(yyjson_read(text.data(), text.size(), 0)) {}
    ~Doc() { yyjson_doc_free(doc_); }
    Doc(const Doc&) = delete;
    Doc& operator=(const Doc&) = delete;
    explicit operator bool() const { return doc_ != nullptr; }
    yyjson_val* root() const { return yyjson_doc_get_root(doc_); }

private:
    yyjson_doc* doc_;
};

// Empty if it is not there, or no text.
inline std::string str(yyjson_val* v) {
    const char* s = yyjson_get_str(v);
    return s ? s : "";
}
inline std::string str(yyjson_val* object, const char* key) { return str(yyjson_obj_get(object, key)); }

// The text of a document that was made, which is freed. Empty if that fails.
inline std::string finish(yyjson_mut_doc* doc, yyjson_write_flag flags) {
    size_t size = 0;
    char* text = yyjson_mut_write(doc, flags, &size);
    std::string out = text ? std::string(text, size) : std::string();
    std::free(text);  // NOLINT: yyjson allocates with malloc
    yyjson_mut_doc_free(doc);
    return out;
}

}  // namespace ltnx::json
