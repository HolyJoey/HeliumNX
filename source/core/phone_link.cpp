// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/phone_link.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#else
#include <random>
#endif

#include "core/file_share.hpp"
#include "core/http.hpp"
#include "core/log.hpp"
#include "core/music_upload.hpp"
#include "core/nsp_page.hpp"
#include "core/steamgrid_key.hpp"
#include "gfx/pixels.hpp"

namespace ltnx {
namespace {

constexpr int kFirstPort = 8090, kPorts = 5;
constexpr size_t kMaxHead = 8192, kMaxBody = 512, kMaxNames = 256 * size_t(1024), kMaxClients = 12, kChunk = 32 * size_t(1024), kSendChunk = 128 * size_t(1024);
constexpr int kClientSeconds = 15;  // without any progress
constexpr int kMaxGuesses = 40;      // wrong addresses before the page closes
constexpr int kOnePage = 24;        // screenshots at a time: they are sent as they are

constexpr const char* kPageTop =
    "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>HeliumNX</title><link rel=\"icon\" href=\"data:,\"><style>"
    "body{margin:0;background:#0c0e13;color:#fff;font:17px/1.5 system-ui,sans-serif}main{max-width:26rem;margin:0 auto;padding:2.5rem 1.25rem}"
    "h1{font-size:1.6rem;line-height:1.25;margin:0 0 1.25rem}ol{padding-left:1.25rem;margin:0 0 1.5rem}li{margin:.4rem 0}a{color:#9cc4ff}"
    "label{display:block;font-weight:600;margin-bottom:.4rem}"
    "input,button{box-sizing:border-box;width:100%;font:inherit;padding:.85rem 1rem;border-radius:12px;border:1px solid #4a5060}"
    "input{background:#171a22;color:#fff}button{margin-top:.75rem;background:#fff;color:#14161c;font-weight:600;border:0}"
    ".bad{color:#ffb4a8}.muted{color:#b4b8c2}h2{font-size:1.15rem;margin:2rem 0 .75rem}"
    ".pics{display:grid;grid-template-columns:repeat(auto-fill,minmax(9.5rem,1fr));gap:.9rem}.pics p,.one p{margin:.3rem 0 0;font-size:.85rem}"
    "img{display:block;width:100%;aspect-ratio:16/9;object-fit:contain;background:#171a22;border-radius:10px}"
    ".film{display:flex;align-items:center;justify-content:center;aspect-ratio:16/9;background:#171a22;border-radius:10px;text-decoration:none}"
    ".wide{max-width:60rem}.go{display:block;cursor:pointer;box-sizing:border-box;text-align:center;padding:.85rem 1rem;border-radius:12px;background:#fff;color:#14161c;font-weight:600;text-decoration:none;margin:.75rem 0}"
    ".go.soft{background:#232733;color:#fff}.drop{display:block;text-align:center;padding:2.5rem 1rem;border:2px dashed #4a5060;border-radius:16px;cursor:pointer}"
    ".drop.over,.drop:focus-within{border-color:#fff;background:#171a22}.pick:focus-within{outline:3px solid #9cc4ff;outline-offset:3px}[hidden]{display:none!important}.drop input,.pick input{position:absolute;opacity:0;width:1px;height:1px;padding:0}"
    ".file{background:#171a22;border-radius:12px;padding:.8rem 1rem;margin:.6rem 0;overflow-wrap:anywhere}.file p{margin:.2rem 0 0;font-size:.9rem}"
    "progress{display:block;width:100%;height:.5rem;margin-top:.5rem;accent-color:#fff}</style></head><body>";
constexpr const char* kPageEnd = "</main></body></html>";
// Makes the picture small enough on the phone, which also turns a HEIC photo into a JPEG.
// What was sent stays on the page, so that nobody thinks it is gone.
constexpr const char* kSendScript =
    "const [f,m,p,t]=['f','m','p','t'].map(i=>document.getElementById(i));f.onchange=()=>{const file=f.files[0];if(!file)return;"
    "m.className='muted';m.textContent='Sending\xE2\x80\xA6';const bad=()=>{m.className='bad';m.textContent='That did not work. Try another picture.';p.hidden=true;f.value=''};"
    "const i=new Image();i.onerror=bad;i.onload=()=>{const k=Math.min(1,1920/Math.max(i.naturalWidth,i.naturalHeight)),c=document.createElement('canvas');"
    "c.width=Math.max(1,Math.round(i.naturalWidth*k));c.height=Math.max(1,Math.round(i.naturalHeight*k));c.getContext('2d').drawImage(i,0,0,c.width,c.height);"
    "URL.revokeObjectURL(i.src);c.toBlob(b=>{if(!b)return bad();URL.revokeObjectURL(p.src);p.src=URL.createObjectURL(b);p.hidden=false;"
    "fetch(f.dataset.to,{method:'POST',body:b}).then(r=>{if(!r.ok)return bad();"
    "m.textContent='Sent. Look at your Switch.';t.textContent='Send another picture';f.value=''}).catch(bad)},f.dataset.as,.9)};i.src=URL.createObjectURL(file)};";

std::string escaped(std::string_view s) {
    std::string out;
    for (const char c : s) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else out += c;
    }
    return out;
}
std::string top(bool wide) { return std::string(kPageTop) + (wide ? "<main class=\"wide\">" : "<main>"); }

std::string keyPage(const std::string& token, bool wrong) {
    std::string s = top(false);
    s += "<h1>Your SteamGridDB key</h1><ol>"
         "<li>Open <a href=\"https://www.steamgriddb.com/profile/preferences/api\" target=\"_blank\" rel=\"noopener noreferrer\">your API page on SteamGridDB</a> and sign in. It is free.</li>"
         "<li>Copy the key there.</li><li>Come back here and paste it.</li></ol>";
    if (wrong) s += "<p class=\"bad\">That is not a key. A key is 32 letters and digits.</p>";
    s += "<form method=\"post\" action=\"/" + token + "\"><label for=\"key\">Key</label>"
         "<input id=\"key\" name=\"key\" autocomplete=\"off\" autocapitalize=\"off\" autocorrect=\"off\" spellcheck=\"false\" maxlength=\"100\" required>"
         "<button>Send to the Switch</button></form>";
    return s + kPageEnd;
}

std::string headers(const char* status, const std::string& type, uint64_t size, const std::string& more) {
    return std::string("HTTP/1.1 ") + status + "\r\nContent-Type: " + type + "\r\nContent-Length: " + std::to_string(size) +
           "\r\nConnection: close\r\nReferrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\n" + more + "\r\n";
}
PhoneReply reply(const char* status, const std::string& body, const std::string& scriptToken = {}) {
    // The random part of the address also marks the one script that may run.
    const std::string script = scriptToken.empty() ? "" : " script-src 'nonce-" + scriptToken + "'; connect-src 'self';";
    PhoneReply r;
    r.text = headers(status, "text/html; charset=utf-8", body.size(),
                     "Cache-Control: no-store\r\nContent-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; img-src 'self' blob: data:;" + script +
                         " form-action 'self'; frame-ancestors 'none'; base-uri 'none'\r\n") + body;
    return r;
}

std::string message(const char* title, const char* text) { return top(false) + "<h1>" + title + "</h1><p>" + text + "</p>" + kPageEnd; }

std::string onePicture(const std::string& token, const PhoneJob& job, int i) {
    const PhoneFile& f = job.files[size_t(i)];
    const std::string at = "/" + token + "/" + std::to_string(i);
    std::string s = "<div>";
    if (f.video) s += "<a class=\"film\" href=\"" + at + "\">Watch the video</a>";
    else s += "<a href=\"" + at + "\"><img loading=\"lazy\" alt=\"Screenshot of " + escaped(f.title) + "\" src=\"" + at + "\"></a>";
    return s + "<p>" + escaped(f.title) + "<br><a href=\"" + at + "/save\">Save</a></p></div>";
}

std::string picturesPage(const std::string& token, const PhoneJob& job, int page) {
    std::string s = top(true) + "<h1>HeliumNX</h1>";
    if (!job.sendAs.empty() && page == 0) {
        s += "<h2>Send a picture to the Switch</h2><p class=\"muted\">It becomes " + escaped(job.sendAs) + ".</p>"
             "<img id=\"p\" alt=\"The picture you sent\" hidden><p id=\"m\" role=\"status\"></p>"
             "<label class=\"go pick\"><span id=\"t\">Choose a picture</span><input id=\"f\" type=\"file\" accept=\"image/*\" data-to=\"/" + token + "/send\" data-as=\"" + (job.clear ? "image/png" : "image/jpeg") + "\"></label>"
             "<script nonce=\"" + token + "\">" + kSendScript + "</script>";
    }
    const int n = int(job.files.size());
    if (!n) return s + kPageEnd;
    if (job.chosen >= 0 && job.chosen < n && page == 0) s += "<h2>On your Switch now</h2><div class=\"one\">" + onePicture(token, job, job.chosen) + "</div>";
    s += "<h2>" + std::string(page ? "More of your album" : "Your album") + "</h2><p class=\"muted\">On an iPhone, hold a picture to add it to your photos.</p><div class=\"pics\">";
    for (int i = page * kOnePage; i < std::min(n, (page + 1) * kOnePage); ++i) s += onePicture(token, job, i);
    s += "</div>";
    if ((page + 1) * kOnePage < n) s += "<a class=\"go\" href=\"/" + token + "?page=" + std::to_string(page + 1) + "\">Older ones</a>";
    if (page) s += "<a class=\"go soft\" href=\"/" + token + (page > 1 ? "?page=" + std::to_string(page - 1) : "") + "\">Newer ones</a>";
    return s + kPageEnd;
}

std::string reportPage(const std::string& token, const PhoneJob& job) {
    std::string s = top(false) + "<h1>Report a problem</h1>";
    if (!job.files.empty()) {
        s += "<p>1. Save the log. It names apps on your console, and everyone can read it once you post it, so have a look first.</p>";
        for (size_t i = 0; i < job.files.size(); ++i) {
            const std::string at = "/" + token + "/" + std::to_string(i);
            s += "<a class=\"go soft\" href=\"" + at + "/save\">Save " + escaped(job.files[i].title) + "</a>";
            if (!job.files[i].data.empty()) s += "<p><a href=\"" + at + "\">Read it first</a></p>";
        }
        s += "<p>2. Open the form, say what went wrong and add what you saved. You need a free GitHub account.</p>";
    }
    return s + "<a class=\"go\" target=\"_blank\" rel=\"noopener noreferrer\" href=\"" + escaped(job.form) + "\">Open the form on GitHub</a>" + kPageEnd;
}

// "bytes=100-199", "bytes=100-", "bytes=-50". False: not one part we can give.
bool parseRange(const std::string& text, uint64_t total, uint64_t& from, uint64_t& size) {
    const size_t dash = text.find('-');
    if (!text.starts_with("bytes=") || dash == std::string::npos || text.find(',') != std::string::npos || !total) return false;
    const std::string a = text.substr(6, dash - 6), b = text.substr(dash + 1);
    for (const std::string& t : {a, b})
        if (t.size() > 15 || t.find_first_not_of("0123456789") != std::string::npos) return false;
    if (a.empty() && b.empty()) return false;
    uint64_t start = 0, to = total - 1;
    if (a.empty()) {
        const uint64_t last = std::strtoull(b.c_str(), nullptr, 10);
        if (!last) return false;
        start = total - std::min(last, total);
    } else {
        start = std::strtoull(a.c_str(), nullptr, 10);
        if (!b.empty()) to = std::min<uint64_t>(to, std::strtoull(b.c_str(), nullptr, 10));
    }
    if (start > to) return false;
    from = start, size = to - start + 1;
    return true;
}

// The value of a header, by its name in small letters. False if it is not there.
bool header(std::string_view head, std::string_view name, std::string& value) {
    size_t at = head.find("\r\n");
    while (at != std::string_view::npos) {
        at += 2;
        const size_t end = head.find("\r\n", at);
        const std::string_view line = head.substr(at, end == std::string_view::npos ? end : end - at);
        const size_t colon = line.find(':');
        if (colon == name.size() && std::equal(name.begin(), name.end(), line.begin(), [](char a, char b) { return a == (b >= 'A' && b <= 'Z' ? char(b + 32) : b); })) {
            value = line.substr(colon + 1);
            value.erase(0, value.find_first_not_of(" \t"));
            value.erase(value.find_last_not_of(" \t") + 1);
            return true;
        }
        at = end;
    }
    return false;
}

// "key=ab+c%31" to "ab c1".
std::string formValue(std::string_view body, std::string_view name) {
    while (!body.empty()) {
        const size_t end = std::min(body.find('&'), body.size());
        const std::string_view part = body.substr(0, end);
        if (part.size() > name.size() && part.starts_with(name) && part[name.size()] == '=') {
            std::string out;
            for (size_t i = name.size() + 1; i < part.size(); ++i) {
                if (part[i] == '%' && i + 2 < part.size()) {
                    const char hex[3] {part[i + 1], part[i + 2], 0};
                    out += char(std::strtol(hex, nullptr, 16));
                    i += 2;
                } else out += part[i] == '+' ? ' ' : part[i];
            }
            return out;
        }
        body.remove_prefix(std::min(end + 1, body.size()));
    }
    return {};
}

// For a header: letters of any language, and nothing that ends it early.
std::string headerName(std::string_view name) {
    std::string out;
    for (const char c : name) {
        char hex[4];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_') out += c;
        else std::snprintf(hex, sizeof hex, "%%%02X", unsigned(uint8_t(c))), out += hex;
    }
    return out;
}

PhoneReply filePart(const PhoneFile& f, std::string_view head, bool save) {
    uint64_t total = f.data.size();
    if (f.data.empty()) {
        struct stat st {};
        if (stat(f.path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return reply("410 Gone", message("It is gone", "This file is not on the Switch any more."));
        total = uint64_t(st.st_size);
    }
    PhoneReply r;
    std::string range, more = "Accept-Ranges: bytes\r\nCache-Control: " + std::string(f.any ? "no-store" : "private, max-age=3600") + "\r\nContent-Security-Policy: default-src 'none'; img-src 'self'; media-src 'self'; style-src 'unsafe-inline'\r\n";
    if (save) more += "Content-Disposition: attachment; filename*=UTF-8''" + headerName(f.name) + "\r\n";
    const std::string type = f.any ? "application/octet-stream" : !f.data.empty() || !(f.video || f.name.ends_with(".jpg")) ? "text/plain; charset=utf-8" : f.video ? "video/mp4" : "image/jpeg";
    r.size = total;
    const char* status = "200 OK";
    if (header(head, "range", range) && parseRange(range, total, r.from, r.size)) {
        status = "206 Partial Content";
        more += "Content-Range: bytes " + std::to_string(r.from) + "-" + std::to_string(r.from + r.size - 1) + "/" + std::to_string(total) + "\r\n";
    }
    r.text = headers(status, type, r.size, more);
    if (f.data.empty()) r.file = f.path;
    else r.text += f.data.substr(size_t(r.from), size_t(r.size)), r.size = 0;
    return r;
}

std::string randomToken() {
    constexpr std::string_view letters = "abcdefghijkmnpqrstuvwxyz23456789";  // 32: none that look alike
    uint8_t bytes[6];  // short enough to type; whoever guesses is stopped
#ifdef __SWITCH__
    randomGet(bytes, sizeof bytes);
#else
    std::random_device source;
    for (uint8_t& b : bytes) b = uint8_t(source());
#endif
    std::string s;
    for (const uint8_t b : bytes) s += letters[b % letters.size()];
    return s;
}

int listenOn(int port) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    const int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(port));
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0 && listen(fd, int(kMaxClients)) == 0 && fcntl(fd, F_SETFL, O_NONBLOCK) == 0) return fd;
    close(fd);
    return -1;
}

struct Client {
    int fd;
    std::chrono::steady_clock::time_point until;
    std::string in, out;
    size_t sent = 0;
    FILE* file = nullptr;  // what comes after out
    uint64_t left = 0;     // of the file
    std::shared_ptr<ZipStream> zip {};  // or this
};

void drop(Client& c) {
    if (c.file) std::fclose(c.file);
    close(c.fd);
}

}  // namespace

int phoneRequestSize(std::string_view request, const std::string& token, const PhoneJob& job) {
    const size_t end = request.substr(0, kMaxHead).find("\r\n\r\n");
    if (end == std::string_view::npos) return request.size() >= kMaxHead ? -1 : 0;
    std::string length;
    size_t body = 0;
    if (header(request.substr(0, end), "content-length", length)) {
        if (length.empty() || length.size() > 8 || length.find_first_not_of("0123456789") != std::string::npos) return -1;
        body = size_t(std::atoi(length.c_str()));
    }
    const bool picture = !job.sendAs.empty() && !token.empty() && request.starts_with("POST /" + token + "/send ");
    const bool part = job.nsp && !token.empty() && request.starts_with("POST /" + token + "/part?");
    const bool song = job.music && !token.empty() && request.starts_with("POST /" + token + "/song?");
    const bool file = job.share && !token.empty() && request.starts_with("POST /" + token + "/put?");
    const bool names = job.share && !token.empty() && request.starts_with("POST /" + token + "/pack?");
    static_assert(kNspPart <= kMaxPhonePicture && kSongPart <= kMaxPhonePicture && kSharePart <= kMaxPhonePicture);
    if (body > (picture || part || song || file ? kMaxPhonePicture : names ? kMaxNames : kMaxBody)) return -1;
    return request.size() >= end + 4 + body ? int(end + 4 + body) : 0;
}

PhoneReply phoneAnswer(std::string_view request, const std::string& token, const PhoneJob& job) {
    const auto wrong = [] { return message("That did not work", "Scan the code on the Switch again."); };
    const auto gone = [] { return reply("404 Not Found", message("This page is gone", "Scan the code that is on the Switch now.")); };
    const std::string_view line = request.substr(0, request.find("\r\n"));
    const size_t a = line.find(' '), b = a == std::string_view::npos ? a : line.find(' ', a + 1);
    if (b == std::string_view::npos) return reply("400 Bad Request", wrong());
    const std::string_view method = line.substr(0, a);
    std::string_view path = line.substr(a + 1, b - a - 1), query;
    if (const size_t q = path.find('?'); q != std::string_view::npos) query = path.substr(q + 1), path = path.substr(0, q);
    if (token.empty() || !path.starts_with("/" + token)) return gone();
    path.remove_prefix(token.size() + 1);
    if (!path.empty() && path[0] != '/') return gone();
    if (path == "/") path = {};
    const size_t head = request.find("\r\n\r\n");
    const std::string_view body = head == std::string_view::npos ? std::string_view() : request.substr(head + 4);
    if (method != "GET" && method != "POST") return reply("405 Method Not Allowed", wrong());

    using K = PhoneJob::Kind;
    if (method == "POST") {
        PhoneReply r;
        if (job.kind == K::Key && path.empty()) {
            const std::string key = cleanSteamGridKey(formValue(body, "key"));
            r = reply("200 OK", key.empty() ? keyPage(token, true) : message("Sent", "Your Switch has the key now. You can close this page."));
            r.key = key;
            return r;
        }
        if (job.kind == K::Install && job.nsp) {
            std::string answer;
            if (path == "/start") answer = job.nsp->start(formValue(query, "name"), std::strtoull(formValue(query, "size").c_str(), nullptr, 10));
            else if (path == "/part") answer = job.nsp->part(std::atoi(formValue(query, "id").c_str()), std::strtoull(formValue(query, "at").c_str(), nullptr, 10), body);
            else if (path == "/stop") answer = job.nsp->cancel(std::atoi(formValue(query, "id").c_str()));
            else return gone();
            r.text = headers("200 OK", "text/plain; charset=utf-8", answer.size(), "Cache-Control: no-store\r\n") + answer;
            return r;
        }
        if (job.kind == K::Music && job.music && path == "/song") {
            const auto number = [&](const char* name) { return std::strtoull(formValue(query, name).c_str(), nullptr, 10); };
            const std::string answer = job.music->part(formValue(query, "name"), number("size"), number("at"), body);
            r.text = headers("200 OK", "text/plain; charset=utf-8", answer.size(), "Cache-Control: no-store\r\n") + answer;
            return r;
        }
        if (job.kind == K::Files && job.share) {
            const auto value = [&](const char* name) { return formValue(query, name); };
            const auto number = [&](const char* name) { return std::strtoull(value(name).c_str(), nullptr, 10); };
            std::string answer;
            if (path == "/ls") answer = job.share->list(value("path"));
            else if (path == "/put") answer = job.share->part({value("id"), value("path"), number("size"), number("at"), number("replace") == 1}, body);
            else if (path == "/stop") answer = job.share->stop(value("id"));
            else if (path == "/mkdir") answer = job.share->makeFolder(value("path"));
            else if (path == "/ren") answer = job.share->rename(value("path"), value("name"));
            else if (path == "/pack") answer = job.share->pack(body);
            else if (path == "/del") answer = job.share->remove(value("path"));
            else return gone();
            r.text = headers("200 OK", "text/plain; charset=utf-8", answer.size(), "Cache-Control: no-store\r\n") + answer;
            return r;
        }
        if (job.sendAs.empty() || path != "/send") return gone();
        const bool known = body.starts_with("\xFF\xD8\xFF") || body.starts_with("\x89PNG");
        if (!known || decodePicture(reinterpret_cast<const uint8_t*>(body.data()), body.size()).empty()) return reply("415 Unsupported Media Type", wrong());
        r = reply("200 OK", message("Sent", "Look at your Switch."));
        r.picture = body;
        return r;
    }
    if (path.empty()) {
        if (job.kind == K::Key) return reply("200 OK", keyPage(token, false));
        if (job.kind == K::Report) return reply("200 OK", reportPage(token, job));
        if (job.kind == K::Install) return reply("200 OK", top(false) + nspPage(token) + kPageEnd, token);
        if (job.kind == K::Music) return reply("200 OK", top(false) + musicPage(token) + kPageEnd, token);
        if (job.kind == K::Files) return reply("200 OK", top(true) + sharePage(token) + kPageEnd, token);
        const int last = int(job.files.empty() ? 0 : (job.files.size() - 1) / size_t(kOnePage));
        return reply("200 OK", picturesPage(token, job, std::clamp(std::atoi(formValue(query, "page").substr(0, 6).c_str()), 0, last)), job.sendAs.empty() ? "" : token);
    }
    if (job.kind == K::Files && job.share && path == "/get") {
        PhoneFile f;
        f.any = true;
        if (!FileShare::give(formValue(query, "path"), f.path, f.data, f.name)) return reply("410 Gone", message("It is gone", "This file is not on the Switch any more."));
        return filePart(f, request.substr(0, head), true);
    }
    if (job.kind == K::Files && job.share && path == "/zip") {
        const std::string name = formValue(query, "name");
        PhoneReply r;
        r.zip = job.share->zip(uint32_t(std::strtoul(formValue(query, "id").c_str(), nullptr, 10)), name);
        if (!r.zip) return reply("410 Gone", message("It is gone", "Go back and download it again."));
        r.size = r.zip->size();
        r.text = headers("200 OK", "application/zip", r.size, "Cache-Control: no-store\r\nContent-Security-Policy: default-src 'none'\r\nContent-Disposition: attachment; filename*=UTF-8''" + headerName(name) + "\r\n");
        return r;
    }
    // "/12" or "/12/save"
    path.remove_prefix(1);
    const bool save = path.ends_with("/save");
    if (save) path.remove_suffix(5);
    if (path.empty() || path.size() > 6 || path.find_first_not_of("0123456789") != std::string_view::npos) return gone();
    const size_t index = size_t(std::atoi(std::string(path).c_str()));
    if (index >= job.files.size()) return gone();
    return filePart(job.files[index], request.substr(0, head), save);
}

void PhoneLink::start(PhoneJob job, std::function<void()> threadSetup) {
    stop();
    job_ = std::move(job);
    token_ = randomToken();
    setup_ = std::move(threadSetup);
    closed_ = false;
    begin();
}

void PhoneLink::begin() {
    stop_ = false;
    worker_ = std::thread([this] {
        if (setup_) setup_();
        work();
    });
}

void PhoneLink::rest() {
    if (!worker_.joinable() || closed_) return;
    stop_ = true;
    worker_.join();
    resting_ = true;
}

void PhoneLink::wake() {
    if (std::exchange(resting_, false)) begin();
}

void PhoneLink::stop() {
    resting_ = false;
    stop_ = true;
    if (worker_.joinable()) worker_.join();
    port_ = 0;
    const std::lock_guard lock(mutex_);
    key_.clear(), picture_.clear();
}

std::string PhoneLink::url(const std::string& ip) const {
    const int port = port_;
    if (!port || ip.empty()) return {};
    return "http://" + ip + ":" + std::to_string(port) + "/" + token_;
}

bool PhoneLink::takeKey(std::string& key) {
    const std::lock_guard lock(mutex_);
    if (key_.empty()) return false;
    key = std::exchange(key_, {});
    return true;
}

bool PhoneLink::takePicture(std::string& picture) {
    const std::lock_guard lock(mutex_);
    if (picture_.empty()) return false;
    picture = std::exchange(picture_, {});
    return true;
}

void PhoneLink::work() {
    using Clock = std::chrono::steady_clock;
    const http::Session network;  // the sockets are open for as long as this lives
    int server = -1;
    std::vector<Client> clients;
    int guesses = 0;
    auto dropAll = [&] {
        for (Client& c : clients) drop(c);
        clients.clear();
        if (server >= 0) close(server);
        server = -1;
        port_ = 0;
    };
    while (!stop_ && !closed_) {
        if (server < 0) {  // the first time, and after sleep
            for (int i = 0; i < kPorts && server < 0; ++i) {
                server = listenOn(kFirstPort + i);
                if (server >= 0) port_ = kFirstPort + i;
            }
            if (server < 0) {
                for (int i = 0; i < 10 && !stop_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
            LOG("phone: the page is open");  // never its address
        }
        std::vector<pollfd> fds {{server, POLLIN, 0}};
        for (const Client& c : clients) fds.push_back({c.fd, short(c.out.empty() ? POLLIN : POLLOUT), 0});
        if (job_.nsp) job_.nsp->tick();
        if (poll(fds.data(), nfds_t(fds.size()), 200) < 0) {
            if (errno == EINTR) continue;
            dropAll();
            continue;
        }
        if (fds[0].revents & (POLLERR | POLLNVAL | POLLHUP)) {
            dropAll();
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            continue;
        }
        for (size_t i = clients.size(); i-- > 0;) {
            Client& c = clients[i];
            const int events = fds[i + 1].revents;
            bool done = Clock::now() > c.until || (events & (POLLERR | POLLNVAL));
            const auto progress = [&] { c.until = Clock::now() + std::chrono::seconds(kClientSeconds); };
            if (!done && c.out.empty() && (events & (POLLIN | POLLHUP))) {
                const size_t before = c.in.size();
                c.in.resize(before + kChunk);
                const auto n = recv(c.fd, c.in.data() + before, kChunk, 0);
                c.in.resize(before + (n > 0 ? size_t(n) : 0));
                if (n > 0) {
                    progress();
                    const int size = phoneRequestSize(c.in, token_, job_);
                    if (size < 0) done = true;
                    else if (size > 0) {
                        PhoneReply r = phoneAnswer(std::string_view(c.in).substr(0, size_t(size)), token_, job_);
                        c.in = {};
                        c.out = std::move(r.text);
                        progress();  // installing may have taken a while
                        if (c.out.starts_with("HTTP/1.1 404") && ++guesses >= kMaxGuesses) {
                            LOG("phone: too many wrong addresses, the page is closed");
                            closed_ = true;
                        }
                        if (r.zip) c.zip = std::move(r.zip), c.left = r.size;
                        if (!r.file.empty()) {
                            c.file = std::fopen(r.file.c_str(), "rb");
                            c.left = r.size;
                            if (!c.file || fseeko(c.file, off_t(r.from), SEEK_SET) != 0) done = true;
                        }
                        if (!r.key.empty() || !r.picture.empty()) {
                            const std::lock_guard lock(mutex_);
                            if (!r.key.empty()) key_ = std::move(r.key);
                            if (!r.picture.empty()) picture_ = std::move(r.picture);
                        }
                    }
                } else done = n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK);
            } else if (!done && !c.out.empty() && (events & (POLLOUT | POLLHUP))) {
                const auto n = send(c.fd, c.out.data() + c.sent, c.out.size() - c.sent, MSG_NOSIGNAL);
                if (n > 0) c.sent += size_t(n), progress();
                else done = errno != EAGAIN && errno != EWOULDBLOCK;
                if (c.sent == c.out.size() && c.left) {  // the next piece of the file
                    c.out.resize(size_t(std::min<uint64_t>(c.left, kSendChunk)));
                    c.sent = 0;
                    if (c.zip ? !c.zip->read(c.out.data(), c.out.size()) : std::fread(c.out.data(), 1, c.out.size(), c.file) != c.out.size()) done = true;
                    if (done && c.zip) LOG("wifi files: could not read %s", c.zip->failed().c_str());
                    c.left -= c.out.size();
                } else if (c.sent == c.out.size()) {
                    shutdown(c.fd, SHUT_WR);
                    done = true;
                }
            }
            if (done) {
                drop(c);
                clients.erase(clients.begin() + std::ptrdiff_t(i));
            }
        }
        if (fds[0].revents & POLLIN) {
            const int fd = accept(server, nullptr, nullptr);
            if (fd < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR && errno != ECONNABORTED) dropAll();
            } else if (clients.size() >= kMaxClients || fcntl(fd, F_SETFL, O_NONBLOCK) != 0) close(fd);
            else clients.push_back({fd, Clock::now() + std::chrono::seconds(kClientSeconds), {}, {}});
        }
    }
    if (job_.nsp) job_.nsp->drop();
    if (job_.music) job_.music->drop();
    if (job_.share) job_.share->drop();
    dropAll();
}

}  // namespace ltnx
