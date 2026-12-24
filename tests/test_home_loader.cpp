// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The loader's rescue (third_party/sphaira/hbl/source/home.h) with HolyLauncher's own
// install code, on a fake SD card: does the old HOME menu come back by itself?
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/fs.hpp"

// Just enough of libnx, on top of a folder.
namespace {
using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;
using s64 = int64_t;
using Result = u32;
struct FsFileSystem {};
struct FsFile { FILE* f = nullptr; };
enum FsDirEntryType { FsDirEntryType_Dir, FsDirEntryType_File };
struct Rebooted {};
struct Aborted {};
#define NX_NORETURN
#define R_SUCCEEDED(rc) ((rc) == 0)
#define R_FAILED(rc) ((rc) != 0)
#define FS_MAX_PATH 0x301
#define MAKERESULT(module, description) ((((module) & 0x1FF)) | ((description) & 0x1FFF) << 9)
constexpr int Module_HomebrewLoader = 347, InfoType_ProgramId = 18, FsOpenMode_Write = 2, FsWriteOption_Flush = 1;
constexpr u32 CUR_PROCESS_HANDLE = 0xFFFF8001;

std::string g_sd;
std::string sd(const char* p) { return g_sd + p; }
Result res(int r) { return r == 0 ? 0 : 0x202; }
Result svcGetInfo(u64* out, int, u32, u64) { *out = 0x0100000000001000ULL; return 0; }
void svcSleepThread(s64) {}
Result fsOpenSdCardFileSystem(FsFileSystem*) { return 0; }
void fsFsClose(FsFileSystem*) {}
Result fsFsCommit(FsFileSystem*) { return 0; }
Result fsFsDeleteFile(FsFileSystem*, const char* p) { return res(unlink(sd(p).c_str())); }
Result fsFsDeleteDirectory(FsFileSystem*, const char* p) { return res(rmdir(sd(p).c_str())); }
// Like the console: never over something that exists.
Result move(const char* a, const char* b) { return access(sd(b).c_str(), F_OK) == 0 ? 0x402 : res(rename(sd(a).c_str(), sd(b).c_str())); }
Result fsFsRenameFile(FsFileSystem*, const char* a, const char* b) { return move(a, b); }
Result fsFsRenameDirectory(FsFileSystem*, const char* a, const char* b) { return move(a, b); }
Result fsFsCreateFile(FsFileSystem*, const char* p, s64, u32) {
    FILE* f = access(sd(p).c_str(), F_OK) == 0 ? nullptr : std::fopen(sd(p).c_str(), "wb");
    return f ? res(std::fclose(f)) : 0x402;
}
Result fsFsOpenFile(FsFileSystem*, const char* p, u32, FsFile* out) { return (out->f = std::fopen(sd(p).c_str(), "r+b")) ? 0 : 0x202; }
Result fsFileWrite(FsFile* f, s64, const void* b, u64 n, u32) { return std::fwrite(b, 1, n, f->f) == n ? 0 : 1; }
void fsFileClose(FsFile* f) { std::fclose(f->f); }
Result fsFsGetEntryType(FsFileSystem*, const char* p, FsDirEntryType* t) {
    struct stat st {};
    if (stat(sd(p).c_str(), &st) != 0) return 0x202;
    *t = S_ISDIR(st.st_mode) ? FsDirEntryType_Dir : FsDirEntryType_File;
    return 0;
}
Result smInitialize() { return 0; }
Result spsmInitialize() { return 0; }
Result spsmShutdown(bool) { throw Rebooted {}; }
Result bpcInitialize() { return 0; }
Result bpcRebootSystem() { throw Rebooted {}; }
[[noreturn]] void diagAbortWithResult(Result) { throw Aborted {}; }

char g_nextArgv[2048], g_nextNroPath[FS_MAX_PATH], g_defaultArgv[2048], g_defaultNroPath[FS_MAX_PATH];
bool readSdFile(FsFileSystem*, const char* path, char* buf, size_t size, u64* out) {
    FILE* f = std::fopen(sd(path).c_str(), "rb");
    if (!f) return false;
    *out = std::fread(buf, 1, size, f);
    std::fclose(f);
    return true;
}

#include "../third_party/sphaira/hbl/source/home.h"

int g_failed = 0;
#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond);     \
            ++g_failed;                                                               \
        }                                                                             \
    } while (0)

std::string slurp(const std::string& p) {
    std::string s;
    if (FILE* f = std::fopen(p.c_str(), "rb")) {
        char b[256];
        size_t n;
        do s.append(b, n = std::fread(b, 1, sizeof b, f)); while (n == sizeof b);
        std::fclose(f);
    }
    return s;
}
void spit(const std::string& p, const char* s) {
    if (FILE* f = std::fopen(p.c_str(), "wb")) {
        std::fputs(s, f);
        std::fclose(f);
    }
}
enum class Boot { Started, Rebooted, Aborted };
Boot boot() {
    g_home = false;
    try {
        startHome();
    } catch (const Rebooted&) {
        return Boot::Rebooted;
    } catch (const Aborted&) {
        return Boot::Aborted;
    }
    return Boot::Started;
}
}  // namespace

int main() {
    char tmpl[] = "/tmp/ltnx-rescue-XXXXXX";
    if (!mkdtemp(tmpl)) return 1;
    g_sd = tmpl;
    ltnx::fs::setRoot(g_sd);
    for (const char* d : {"/atmosphere", "/atmosphere/contents", HOME_DIR, HOME_DIR "/exefs", "/switch", "/switch/HolyLauncher"}) mkdir(sd(d).c_str(), 0777);
    const std::string nsp = sd(HOME_DIR "/exefs.nsp"), tries = sd(HOME_KEPT "tries"), nro = sd(HOME_NRO);
    std::string err;
    CHECK(isHomeProgram() && g_homeExits == 0);

    // It works: HolyLauncher removes the count each time, so any number of starts is fine.
    spit(nsp, "cards");
    spit(sd(HOME_DIR "/exefs/main.npdm"), "loose");
    spit(nro, "nro");
    CHECK(ltnx::fs::installHomeMenu("ours", err));
    for (int i = 0; i < 6; ++i) {
        CHECK(boot() == Boot::Started && g_home && std::strcmp(g_nextNroPath, "sdmc:/switch/HolyLauncher/HolyLauncher.nro") == 0);
        CHECK(slurp(tries) == "1");
        CHECK(ltnx::fs::removeFile("/config/HolyLauncher/home/tries"));
    }
    // It crashes: two tries, then the old one comes back.
    CHECK(boot() == Boot::Started);
    CHECK(boot() == Boot::Started && slurp(tries) == "2");
    CHECK(boot() == Boot::Rebooted);
    CHECK(slurp(nsp) == "cards" && slurp(sd(HOME_DIR "/exefs/main.npdm")) == "loose");
    CHECK(access(tries.c_str(), F_OK) != 0 && access(sd(HOME_KEPT "rescued").c_str(), F_OK) == 0);
    CHECK(!ltnx::fs::isHomeMenuOn() && !ltnx::fs::repairHomeMenu() && slurp(nsp) == "cards");

    // HolyLauncher was deleted: back at once.
    CHECK(ltnx::fs::installHomeMenu("ours", err));
    CHECK(unlink(nro.c_str()) == 0);
    CHECK(boot() == Boot::Rebooted && slurp(nsp) == "cards");

    // Nothing was there before: the console's own HOME menu returns.
    unlink(nsp.c_str());
    unlink(sd(HOME_DIR "/exefs/main.npdm").c_str());
    rmdir(sd(HOME_DIR "/exefs").c_str());
    CHECK(ltnx::fs::installHomeMenu("ours", err));
    CHECK(boot() == Boot::Rebooted && access(sd(HOME_DIR).c_str(), F_OK) != 0);

    const std::string cmd = "rm -rf '" + g_sd + "'";
    CHECK(std::system(cmd.c_str()) == 0);
    if (!g_failed) std::puts("home loader: all passed");
    return g_failed ? 1 : 0;
}
