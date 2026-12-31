// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// File transfer over Wi-Fi: what a browser may do with the SD card, and what never.
//   test_share serve <folder> <port file>: only the page, for a try with a real browser
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

#include "core/file_share.hpp"
#include "core/fs.hpp"
#include "core/log.hpp"
#include "core/phone_link.hpp"

using namespace ltnx;
namespace stdfs = std::filesystem;
namespace {
int g_failed = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x), ++g_failed; \
    } while (0)

std::string read(const stdfs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
void put(const stdfs::path& p, const std::string& data) {
    stdfs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << data;
}

int serve(const char* folder, const char* out) {
    fs::setRoot(folder);
    FileShare share;
    PhoneJob job;
    job.kind = PhoneJob::Kind::Files;
    job.share = &share;
    PhoneLink link;
    link.start(std::move(job), {});
    for (int i = 0; i < 50 && link.url("127.0.0.1").empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    std::ofstream(out) << link.url("127.0.0.1");
    std::this_thread::sleep_for(std::chrono::seconds(50));
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::string(argv[1]) == "serve") return serve(argv[2], argv[3]);
    const stdfs::path root = stdfs::temp_directory_path() / ("ltnx-share-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const std::string own = "switch/HeliumNX/HeliumNX.nro", key = "config/HeliumNX/steamgriddb.txt";
    put(root / own, "running"), put(root / "switch/HeliumNX/log.txt", "log"), put(root / "bootloader/hekate_ipl.ini", "x"), put(root / key, "0123456789abcdef0123456789abcdef");
    put(root / "Nintendo/Contents/registered/a.nca", "game"), put(root / "emuMMC/SD00/Nintendo/b.nca", "game"), put(root / "emuMMC/emummc.ini", "x");
    put(root / "atmosphere/config/a.ini", "1"), put(root / "switch/b \"q\".txt", "quote");
    fs::setRoot(root.string());
    FileShare share;
    const auto send = [&](const std::string& id, const std::string& path, const std::string& data, bool replace = false) { return share.part({id, path, data.size(), 0, replace}, data); };
    const auto isError = [](const std::string& s) { return s.starts_with("error "); };

    // Looking
    std::string all = share.list("/");
    CHECK(all.find("[\"switch\",1,0,0]") != std::string::npos);   // HeliumNX runs from in there
    CHECK(all.find("[\"Nintendo\",1,0,0]") != std::string::npos);
    CHECK(share.list("/switch").find("b \\\"q\\\".txt\",0,5,") != std::string::npos);
    CHECK(share.list("/config/HeliumNX").find("steamgriddb") == std::string::npos);
    for (const char* bad : {"/nope", "/../etc", "", "etc", "/switch/../.."}) CHECK(share.list(bad).find("\"error\"") != std::string::npos);

    // Sending: in parts, one that comes twice, an empty one, and never half a file
    const std::string big(kSharePart + 1000, 'x');
    const auto piece = [&](uint64_t at, size_t n) { return share.part({"one", "/switch/new.bin", big.size(), at, false}, std::string_view(big).substr(size_t(at), n)); };
    CHECK(piece(0, kSharePart) == "ok " + std::to_string(kSharePart) && share.busy());
    CHECK(piece(0, kSharePart) == "ok " + std::to_string(kSharePart));
    CHECK(!stdfs::exists(root / "switch/new.bin"));
    CHECK(send("two", "/switch/other.bin", "abc") == "error Another file is being sent.");
    CHECK(piece(kSharePart, 1000) == "done" && read(root / "switch/new.bin") == big && !share.busy());
    CHECK(piece(kSharePart, 1000) == "done");  // the page did not hear it
    CHECK(send("3", "/atmosphere/contents/boot2.flag", "") == "error That folder is not there any more.");
    CHECK(share.makeFolder("/atmosphere/contents") == "done" && send("4", "/atmosphere/contents/boot2.flag", "") == "done" && stdfs::exists(root / "atmosphere/contents/boot2.flag"));
    CHECK(send("5", "/switch/new.bin", "short") == "exists" && read(root / "switch/new.bin") == big);
    CHECK(send("5", "/switch/NEW.bin", "short", true) == "done");
    CHECK(read(root / "switch/new.bin") == "short" && !stdfs::exists(root / "switch/NEW.bin"));  // the same file on FAT
    CHECK(share.part({"5b", "/switch/half.bin", 100, 0, false}, "half") == "ok 4" && share.stop("other") == "done" && stdfs::exists(root / std::string(FileShare::kPart).substr(1)));
    CHECK(share.stop("5b") == "done" && !stdfs::exists(root / std::string(FileShare::kPart).substr(1)) && !stdfs::exists(root / "switch/half.bin") && !share.busy());
    CHECK(isError(share.part({"5b", "/switch/half.bin", 100, 4, false}, "late")));  // was still on its way
    CHECK(share.part({"6", "/switch/half.bin", 100, 0, false}, "half") == "ok 4");
    share.drop();
    CHECK(!stdfs::exists(root / "switch/half.bin") && !stdfs::exists(root.string() + FileShare::kPart));
    CHECK(isError(share.part({"6", "/switch/half.bin", 100, 4, false}, "more")));

    // What stays as it is
    for (const char* path : {"/Nintendo", "/nintendo/Contents", "/Nintendo/Contents/registered/a.nca", "/emuMMC", "/EMUMMC/SD00/Nintendo/b.nca", "/emuMMC/emummc.ini", "/switch", "/switch/HeliumNX",
                             "/switch/heliumnx/heliumnx.nro", "/switch/HeliumNX/log.txt", "/config", "/config/HeliumNX", "/config/HeliumNX/steamgriddb.txt", "/atmosphere", "/bootloader", "/", "", "/a/../b", "//switch//"}) {
        CHECK(isError(share.remove(path)));
        CHECK(isError(share.rename(path, "gone")));
        CHECK(isError(send(std::string("x") + path, path, "bad", true)));
    }
    for (const char* path : {"/Nintendo/new.txt", "/emuMMC/new", "/config/HeliumNX/usb/x"}) CHECK(isError(send(std::string("y") + path, path, "bad")) && isError(share.makeFolder(path)));
    for (const char* name : {"", ".", "..", "a/b", "a\\b", "a:b", "x.", "x ", "../../x"}) CHECK(isError(share.rename("/switch/new.bin", name)));
    CHECK(read(root / own) == "running" && read(root / "Nintendo/Contents/registered/a.nca") == "game" && read(root / "emuMMC/SD00/Nintendo/b.nca") == "game" && stdfs::exists(root / key));

    // Renaming and deleting
    CHECK(share.rename("/switch/new.bin", "b \"q\".txt").starts_with("error"));  // " is no name on FAT
    CHECK(share.rename("/switch/new.bin", "New.bin") == "done" && stdfs::exists(root / "switch/New.bin"));
    put(root / "switch/app/deep/x.txt", "1"), put(root / "switch/taken.txt", "keep");
    CHECK(share.rename("/switch/New.bin", "taken.txt") == "error There is something with this name already." && read(root / "switch/taken.txt") == "keep");
    CHECK(share.remove("/switch/app") == "done" && !stdfs::exists(root / "switch/app") && stdfs::exists(root / "switch/taken.txt"));
    CHECK(isError(share.remove("/switch/app")));

    // The main thread hears of it once it is quiet
    CHECK(!share.takeChanged());
    share.poll(1000), share.poll(2000);
    CHECK(!share.takeChanged());
    share.poll(4000);
    CHECK(share.takeChanged() && !share.takeChanged());

    // Through the page
    PhoneJob job;
    job.kind = PhoneJob::Kind::Files;
    job.share = &share;
    const auto ask = [&](const std::string& what, const std::string& body = {}) { return phoneAnswer(what + " HTTP/1.1\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body, "abc234", job); };
    CHECK(ask("GET /abc234").text.find("script-src 'nonce-abc234'") != std::string::npos);
    CHECK(ask("GET /wrong1").text.starts_with("HTTP/1.1 404") && ask("POST /wrong1/del?path=%2Fswitch%2Ftaken.txt").text.starts_with("HTTP/1.1 404") && stdfs::exists(root / "switch/taken.txt"));
    CHECK(ask("GET /abc234/del?path=%2Fswitch%2Ftaken.txt").text.starts_with("HTTP/1.1 404") && stdfs::exists(root / "switch/taken.txt"));  // a link changes nothing
    CHECK(ask("POST /abc234/put?id=q&path=%2Fswitch%2Fa+b%2Bc.txt&size=2&at=0&replace=0", "hi").text.ends_with("done") && read(root / "switch/a b+c.txt") == "hi");
    PhoneReply r = ask("GET /abc234/get?path=%2Fswitch%2Fa+b%2Bc.txt");
    CHECK(r.size == 2 && r.file == root.string() + "/switch/a b+c.txt" && r.text.find("filename*=UTF-8''a%20b%2Bc.txt\r\n") != std::string::npos && r.text.find("octet-stream") != std::string::npos);
    for (const char* path : {"%2Fconfig%2FHeliumNX%2Fsteamgriddb.txt", "%2FCONFIG%2Fheliumnx%2FSteamGridDB.txt", "%2F..%2F..%2Fetc%2Fpasswd", "%2Fswitch", "%2Fnope", ""})
        CHECK(ask(std::string("GET /abc234/get?path=") + path).text.starts_with("HTTP/1.1 410"));
    const auto takes = [&](const std::string& what, size_t size) { return phoneRequestSize("POST " + what + " HTTP/1.1\r\nContent-Length: " + std::to_string(size) + "\r\n\r\n", "abc234", job) == 0; };
    CHECK(takes("/abc234/put?id=1", kSharePart) && !takes("/abc234/put?id=1", kSharePart + 1) && !takes("/abc234/del?path=x", kSharePart) && !takes("/other1/put?id=1", kSharePart));

    // Folders as a zip: what python and unzip make of it, and never the key
    put(root / "switch/port/data/empty.bin", ""), put(root / "switch/port/data/\xC3\xA9.txt", "utf"), put(root / "switch/port/port.nro", big);
    const auto pack = [&](const std::string& paths) { return ask("POST /abc234/pack?", paths).text; };
    const auto unzip = [&](const std::string& names, size_t step) {
        const std::string made = pack(names), id = made.substr(made.rfind("ok ") + 3, made.rfind("ok ") == std::string::npos ? 0 : made.find(' ', made.rfind("ok ") + 3) - made.rfind("ok ") - 3);
        const PhoneReply z = ask("GET /abc234/zip?id=" + id + "&name=a.zip");
        CHECK(z.zip && z.text.find("Content-Length: " + std::to_string(z.size) + "\r\n") != std::string::npos && share.busy());
        std::string out;
        for (uint64_t left = z.zip ? z.size : 0; left;) {
            std::string some(size_t(std::min<uint64_t>(left, step)), 0);
            if (!z.zip->read(some.data(), some.size())) return false;
            out += some, left -= some.size();
        }
        char more = 0;
        CHECK(!share.busy() && z.zip && !z.zip->read(&more, 1));
        put(root / "out.zip", out);
        stdfs::remove_all(root / "out");
        return std::system(("cd '" + root.string() + "' && python3 -I -c \"import zipfile; z=zipfile.ZipFile('out.zip'); assert z.testzip() is None; z.extractall('out')\" && unzip -tq out.zip > /dev/null").c_str()) == 0;
    };
    CHECK(unzip("/switch/port\n/switch/taken.txt", 7000));
    CHECK(read(root / "out/port/port.nro") == big && read(root / "out/port/data/\xC3\xA9.txt") == "utf" && stdfs::is_regular_file(root / "out/port/data/empty.bin") && read(root / "out/taken.txt") == "keep");
    CHECK(unzip("/config", 131072) && stdfs::is_directory(root / "out/config/HeliumNX") && !stdfs::exists(root / "out/config/HeliumNX/steamgriddb.txt"));
    CHECK(unzip("/switch/HeliumNX", 1) && read(root / "out/HeliumNX/HeliumNX.nro") == "running" && !stdfs::exists(root / "out/HeliumNX/log.txt"));
    for (const char* path : {"/", "", "/nope", "/../etc", "/config/heliumnx/STEAMGRIDDB.txt", "/switch/port\n/nope", "/config/HeliumNX/usb"}) CHECK(pack(path).find("\r\n\r\nerror ") != std::string::npos);
    CHECK(ask("GET /abc234/zip?id=1&name=a.zip").text.starts_with("HTTP/1.1 410") && ask("GET /abc234/zip?name=a.zip").text.starts_with("HTTP/1.1 410"));
    CHECK(pack("/switch/port").find("ok 4 " + std::to_string(big.size() + 3) + " 3") != std::string::npos);
    {
        const PhoneReply z = ask("GET /abc234/zip?id=4&name=a.zip");  // one goes while it is sent: no half zip that looks whole
        stdfs::remove(root / "switch/port/port.nro");
        std::string some(size_t(z.size), 0);
        CHECK(z.zip && !z.zip->read(some.data(), some.size()) && z.zip->failed().ends_with("port.nro") && share.busy());
    }
    CHECK(!share.busy() && share.text() == "Stopped sending a.zip");
    // More than 4 GB, with holes: the far end of the list, too
    if (std::system(("truncate -s 4300000000 '" + root.string() + "/switch/port/big.bin'").c_str()) == 0 && std::getenv("BIG_ZIP")) CHECK(unzip("/switch/port", 1 << 20));

    stdfs::remove_all(root);
    if (g_failed) return std::printf("%d failed\n", g_failed), 1;
    std::puts("share: all good");
    return 0;
}
