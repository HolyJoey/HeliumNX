// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Reads an NSP or NSZ (a package with a game, update or DLC) while it comes in, checks it and hands its parts
// to the console. Nothing is changed in a package: what the console does not accept is not installed.
// How the console wants its parts was learned from sphaira (yati), see CREDITS.md.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/digest.hpp"
#include "core/ncz.hpp"
#include "core/text.hpp"

namespace ltnx::nsp {

using ContentId = std::array<uint8_t, 16>;
inline std::string toHex(const ContentId& id) { return ltnx::toHex(id.data(), id.size()); }
inline bool fromHex(std::string_view text, ContentId& id) { return ltnx::fromHex(text, id.data(), id.size()); }

enum MetaType : uint8_t { kApplication = 0x80, kPatch = 0x81, kAddOn = 0x82, kDataPatch = 0x84 };

// What a package says about one game, update or DLC in it (its .cnmt file).
struct Meta {
    struct Part {
        ContentId id {};
        uint64_t size = 0;
        std::array<uint8_t, 32> hash {};
    };
    uint64_t id = 0;
    uint32_t version = 0;
    uint8_t type = 0;
    uint32_t needsSystem = 0;        // the lowest system version, as the console counts them; 0 = any
    ContentId own {};                // the part this came from
    std::vector<Part> parts;         // the others. Without the ones only the eShop uses (pieces of updates)
    std::vector<uint8_t> record {};  // for the console's list of content
    uint64_t appId() const;          // the game it belongs to
};
bool parseMeta(const std::vector<uint8_t>& cnmt, const ContentId& own, uint64_t ownSize, Meta& out);
std::string systemVersion(uint32_t v);  // "20.1.0"

// Where the parts go. One is made for each package; what was not committed when it ends is removed again.
// Errors are texts for the user.
class Sink {
public:
    virtual ~Sink() = default;
    virtual uint64_t freeSpace() = 0;
    // One part: begin, all of its data in order, end.
    virtual bool begin(const ContentId& id, uint64_t size, std::string& error) = 0;
    virtual bool write(const uint8_t* data, size_t size, std::string& error) = 0;
    virtual bool end(std::string& error) = 0;
    // The .cnmt file inside a part that is complete.
    virtual bool readMeta(const ContentId& id, std::vector<uint8_t>& cnmt, std::string& error) = 0;
    virtual bool ticket(const std::string& tik, const std::string& cert, std::string& error) = 0;
    // Everything is there and right: make it part of the console, then remove the version it replaces.
    virtual bool commit(const Meta& meta, std::string& error) = 0;
    virtual uint32_t systemNow() = 0;  // the system version; 0 = unknown
};

class Package {
public:
    explicit Package(Sink& sink) : sink_(sink) {}
    // The next piece of the file. False: it cannot be installed, see error().
    bool add(const uint8_t* data, size_t size);
    bool finish();
    const std::string& error() const { return error_; }
    const std::string& note() const { return note_; }  // it worked, but
    uint64_t total() const { return total_; }          // how long the file has to be; 0 = not known yet

private:
    enum class Kind { Skip, Content, Ticket, Cert };
    struct File {
        std::string stem;
        Kind kind = Kind::Skip;
        bool meta = false, packed = false;
        ContentId id {};
        uint64_t from = 0, size = 0;
        uint64_t real = 0;  // its size when it is unpacked
        std::array<uint8_t, 32> hash {};
        std::string text;  // of a ticket or certificate
    };
    bool fail(std::string why);
    bool readHeader();
    bool startFile();
    bool endFile();
    bool take(const uint8_t* data, size_t size);
    bool checkParts(const Meta& m);

    Sink& sink_;
    std::string error_, note_;
    std::vector<uint8_t> head_;
    std::vector<File> files_;
    std::unique_ptr<Sha256> hash_;
    std::unique_ptr<Ncz> ncz_;
    bool ready_ = false, open_ = false;
    size_t now_ = 0;  // the file that comes next, or is coming in
    uint64_t at_ = 0, total_ = 0;
};

}  // namespace ltnx::nsp
