// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Background music: the songs, how they follow each other, and songs from a phone.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <thread>

#include "core/fs.hpp"
#include "core/music.hpp"
#include "core/music_upload.hpp"
#include "core/phone_link.hpp"

using namespace ltnx;
namespace {
int g_failed = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x), ++g_failed; \
    } while (0)

double loud(const std::vector<int16_t>& v) {
    double sum = 0;
    for (const int16_t s : v) sum += double(s) * s;
    return v.empty() ? 0 : std::sqrt(sum / double(v.size()));
}
bool waitFor(const std::function<bool()>& what) {
    for (int i = 0; i < 2000; ++i) {
        if (what()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}
// What is heard, faster than it would play.
std::vector<int16_t> hear(MusicPlayer& p, double seconds) {
    std::vector<int16_t> all;
    std::vector<int16_t> piece(2 * 480);
    for (int i = 0; i < int(seconds * 100); ++i) {
        std::fill(piece.begin(), piece.end(), int16_t(0));
        p.add(piece.data(), 480);
        all.insert(all.end(), piece.begin(), piece.end());
        for (int k = 0; k < 400 && p.audible() && !p.ready(); ++k) std::this_thread::sleep_for(std::chrono::microseconds(50));  // the reader keeps up
    }
    return all;
}
}  // namespace

int main() {
    namespace stdfs = std::filesystem;
    const stdfs::path root = stdfs::temp_directory_path() / ("ltnx-music-" + std::to_string(std::rand()) + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    stdfs::create_directories(root / "config/HeliumNX/music/folder.mp3");
    fs::setRoot(root.string());
    const std::string folder = root.string() + kMusicFolder, romfs = std::string(LTNX_ROMFS) + "/music";
    const auto put = [&](const std::string& name, const std::string& data) { std::ofstream(folder + "/" + name, std::ios::binary) << data; };
    std::string float3;
    CHECK(fs::exists(kMusicFolder));
    {
        std::ifstream in(romfs + "/float.mp3", std::ios::binary);
        float3.assign((std::istreambuf_iterator<char>(in)), {});
    }
    const std::string small = float3.substr(0, 60000);  // 7.5 s

    const std::vector<Song> ours = ownSongs(romfs);
    CHECK(ours.size() == 3);
    for (const Song& s : ours) {
        Mp3Reader r;
        CHECK(r.open(s.path));
        std::vector<int16_t> all, piece;
        while (r.read(piece)) all.insert(all.end(), piece.begin(), piece.end());
        const double seconds = double(all.size()) / 2 / Mp3Reader::kRate;
        CHECK(seconds >= s.to && seconds < s.to + 1);
        CHECK(loud(all) > 500);
        // What comes after the end is what comes after the start: no seam.
        const size_t a = size_t(std::llround(s.from * 48000)) * 2, b = size_t(std::llround(s.to * 48000)) * 2;
        double off = 0, level = 0;
        for (size_t i = 0; i < 9600; ++i) off += std::pow(double(all[a + i]) - all[b + i], 2), level += std::pow(double(all[a + i]), 2);
        CHECK(level > 0 && off / level < 0.06);
    }

    // The list
    put("b song.mp3", small), put("A song.MP3", small), put(".part", small), put(".hidden.mp3", small), put("notes.txt", "x");
    std::vector<Song> mine = songsIn(folder);
    CHECK(mine.size() == 2 && mine[0].name == "A song" && mine[1].name == "b song");
    CHECK(songsIn(folder + "/nowhere").empty());
    CHECK(pickSongs(ours, mine, kMusicOff, "").empty() && pickSongs(ours, mine, kMusicOurs, "") == ours && pickSongs(ours, mine, kMusicMine, "") == mine);
    CHECK(pickSongs(ours, mine, kMusicAll, "").size() == 5);
    CHECK(pickSongs(ours, mine, kMusicOne, "b song")[0].name == "b song" && pickSongs(ours, mine, kMusicOne, "gone")[0].name == "Float");
    CHECK(pickSongs({}, {}, kMusicOne, "x").empty());

    // Files that are no music, or only at first sight
    put("bad.mp3", std::string(300000, 'x'));
    put("empty.mp3", "");
    put("tag.mp3", std::string("ID3\x04\x00\x00\x00\x02\x00\x00", 10) + std::string(256, '\xFF') + small);
    CHECK(!isMusic(folder + "/bad.mp3") && !isMusic(folder + "/empty.mp3") && !isMusic(folder + "/none.mp3") && !isMusic(folder + "/folder.mp3") && isMusic(folder + "/tag.mp3"));
    {
        std::string noise = small;
        for (size_t i = 3000; i < noise.size(); i += 97) noise[i] = char(i * 31);  // broken in the middle
        put("noise.mp3", noise);
        Mp3Reader r;
        std::vector<int16_t> piece;
        if (r.open(folder + "/noise.mp3"))
            for (int i = 0; i < 100000 && r.read(piece); ++i) {}
    }
    {  // letting go of the file changes nothing
        Mp3Reader a, b;
        std::vector<int16_t> x, y;
        CHECK(a.open(folder + "/b song.mp3") && b.open(folder + "/b song.mp3"));
        for (bool more = true; more;) {
            more = a.read(x);
            b.rest();
            CHECK(b.read(y) == more && x == y);
        }
    }

    // One after the other, without the broken ones
    {
        MusicPlayer p;
        std::vector<Song> list {{"bad", folder + "/bad.mp3"}, mine[0], {"gone", folder + "/gone.mp3"}, mine[1]};
        p.set(list, false);
        CHECK(!p.audible());
        p.play(true, 0.5f);
        CHECK(p.audible() && waitFor([&] { return p.current() == "A song"; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        const auto first = hear(p, 3);
        CHECK(loud(first) > 50 && std::abs(first[0]) < 20);  // it comes in softly
        hear(p, 5.5);
        CHECK(waitFor([&] { return p.current() == "b song"; }));
        // Quiet at once for a game, and back in the same song.
        p.cut();
        CHECK(!p.audible() && loud(hear(p, 0.2)) == 0);
        p.play(true, 0.5f);
        CHECK(p.audible() && loud(hear(p, 1)) > 20 && p.current() == "b song");
        // Off softly
        p.play(false, 0.5f);
        CHECK(p.audible());
        const auto out = hear(p, 0.5);
        CHECK(loud(out) > 0 && !p.audible() && out.back() == 0);
        // Another list without it: the new song; with it: goes on
        p.play(true, 0.5f);
        p.set({mine[1], ours[0]}, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        CHECK(p.current() == "b song");
        p.set({ours[2]}, false);
        CHECK(waitFor([&] { return p.current() == "Night Drive"; }));
        // The next one, also when it is asked while it is paused
        p.set({ours[0], ours[1], ours[2]}, false);
        const std::string at = p.current();
        CHECK(at == "Night Drive");
        p.skip();
        CHECK(waitFor([&] { return p.current() != at; }));
        const std::string then = p.current();
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        CHECK(loud(hear(p, 1)) > 20);
        p.play(false, 0.5f);
        hear(p, 0.5);
        p.skip();
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        CHECK(p.current() == then && !p.audible());
        p.play(true, 0.5f);
        CHECK(waitFor([&] { return p.current() != then; }));
        p.set({ours[2]}, false);
        // Nothing that can be played: not audible, so the sound of the console can rest
        p.set({list[0], list[2]}, true);
        CHECK(waitFor([&] { return !p.audible() || (hear(p, 0.4), false); }));
        p.set({}, false);
        CHECK(!p.audible());
    }
    // One song goes round, also one of ours. And two of ours take turns after two rounds.
    {
        MusicPlayer p;
        p.set({mine[0]}, false);
        p.play(true, 1);
        CHECK(waitFor([&] { return p.current() == "A song"; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        hear(p, 14);
        CHECK(loud(hear(p, 2)) > 100);
        p.set({ours[1]}, false);
        CHECK(waitFor([&] { return p.current() == "8-bit"; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        hear(p, 170);
        CHECK(loud(hear(p, 2)) > 100 && p.current() == "8-bit");
        p.set({ours[1], ours[2]}, false);
        for (int i = 0; i < 200 && p.current() == "8-bit"; ++i) hear(p, 1);
        CHECK(p.current() == "Night Drive");
    }
    // Shuffled: all of them each round, never one twice in a row
    {
        std::vector<Song> list;
        const std::string tiny = float3.substr(0, 6000);
        for (int i = 0; i < 6; ++i) put("s" + std::to_string(i) + ".mp3", tiny), list.push_back({"s" + std::to_string(i), folder + "/s" + std::to_string(i) + ".mp3"});
        MusicPlayer p;
        p.set(list, true);
        p.play(true, 1);
        std::vector<std::string> heard;
        for (int i = 0; i < 6000 && heard.size() < 30; ++i) {
            const std::string now = p.current();
            if (!now.empty() && (heard.empty() || heard.back() != now)) heard.push_back(now);
            hear(p, 0.05);
            std::this_thread::sleep_for(std::chrono::microseconds(300));
        }
        CHECK(heard.size() == 30 && std::set<std::string>(heard.begin(), heard.end()).size() == 6);
    }

    // From a phone
    CHECK(songFileName("My song.mp3") == "My song.mp3" && songFileName("C:\\x\\..\\a:b?.MP3") == "a_b_.mp3" && songFileName("../../x/../.mp3") == "Song.mp3");
    CHECK(songFileName("song.ogg").empty() && songFileName("mp3").empty() && songFileName("").empty() && songFileName("...x . .mp3") == "x.mp3");
    CHECK(songFileName(std::string(300, 'a') + ".mp3").size() == 124 && songFileName(std::string(119, 'a') + "\xC3\xA9\xC3\xA9.mp3") == std::string(119, 'a') + ".mp3");
    {
        MusicUpload up;
        std::string name;
        CHECK(up.part("x.txt", 5, 0, "hello").starts_with("error Only") && up.part("x.mp3", 0, 0, "").starts_with("error") && up.part("x.mp3", kMostSong + 1, 0, "a").starts_with("error This file is too"));
        CHECK(up.part("x.mp3", 100, 50, "a").starts_with("error"));
        const std::string_view all = small;
        CHECK(up.part("New.mp3", all.size(), 0, all.substr(0, 30000)) == "ok 30000");
        CHECK(up.part("New.mp3", all.size(), 0, all.substr(0, 30000)) == "ok 30000");  // sent again
        CHECK(up.part("New.mp3", all.size(), 9, all.substr(9, 100)) == "ok 30000" && up.part("New.mp3", all.size(), 30000, std::string(40000, 'x')) == "ok 30000");
        CHECK(!up.takeNew(name) && up.part("New.mp3", all.size(), 30000, all.substr(30000)) == "done" && up.takeNew(name) && name == "New" && !up.takeNew(name));
        CHECK(up.part("New.mp3", all.size(), 30000, all.substr(30000)) == "done");  // it did not hear that
        CHECK(up.part("New.mp3", all.size(), 0, all) == "done" && up.takeNew(name) && name == "New (2)");
        CHECK(up.part("Fake.mp3", 9000, 0, std::string(9000, 'y')) == "error There is no music in this file.");
        CHECK(up.part("Half.mp3", all.size(), 0, all.substr(0, 100)) == "ok 100");
        up.drop();
        CHECK(!fs::exists(std::string(kMusicFolder) + "/.part") && !fs::exists(std::string(kMusicFolder) + "/Fake.mp3") && !fs::exists(std::string(kMusicFolder) + "/Half.mp3") && fs::exists(std::string(kMusicFolder) + "/New (2).mp3"));

        PhoneJob job;
        job.kind = PhoneJob::Kind::Music, job.music = &up;
        const auto ask = [&](const std::string& what, const std::string& body) { return phoneAnswer(what + " HTTP/1.1\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body, "abc234", job); };
        CHECK(ask("GET /abc234", "").text.find("Tap to choose MP3 files") != std::string::npos);
        CHECK(ask("POST /abc234/song?size=60000&at=0&name=On%20tour%20%26%20more.mp3", small).text.ends_with("done") && fs::exists(std::string(kMusicFolder) + "/On tour & more.mp3"));
        CHECK(ask("POST /wrong1/song?size=60000&at=0&name=b.mp3", small).text.starts_with("HTTP/1.1 404") && ask("POST /abc234/send", small).text.starts_with("HTTP/1.1 404"));
        const std::string big = "POST /abc234/song?x HTTP/1.1\r\nContent-Length: 1048576\r\n\r\n";
        CHECK(phoneRequestSize(big, "abc234", job) == 0 && phoneRequestSize(big, "abc234", PhoneJob {}) == -1);
    }
    stdfs::remove_all(root);
    if (g_failed) std::printf("%d checks failed\n", g_failed);
    else std::printf("music: all checks passed\n");
    return g_failed ? 1 : 0;
}
