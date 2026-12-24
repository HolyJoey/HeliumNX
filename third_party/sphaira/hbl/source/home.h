// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Part of main.c, on its own so tests/test_home_loader.cpp can run it on PC.
#pragma once

// HolyLauncher as the HOME menu (Settings > Launcher). The names are those of
// installHomeMenu() in HolyLauncher's source/core/fs.cpp.
#define HOME_PROGRAM_ID 0x0100000000001000ULL
#define HOME_NRO "/switch/HolyLauncher/HolyLauncher.nro"
#define HOME_DIR "/atmosphere/contents/0100000000001000"
#define HOME_KEPT "/config/HolyLauncher/home/"
#define HOME_MAX_TRIES 2
#define HOME_HEAP 0xE000000 // 224 MiB: the rest is for the keyboard, user picker and other applets
static bool g_home = false;
static int g_homeExits = 0; // used in main.c

static bool isHomeProgram(void) {
    u64 id = 0;
    return R_SUCCEEDED(svcGetInfo(&id, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0)) && id == HOME_PROGRAM_ID;
}

// HolyLauncher does not start: put the old HOME menu back and restart the console.
static void NX_NORETURN rescueHome(FsFileSystem* sd) {
    const Result rc = fsFsDeleteFile(sd, HOME_DIR "/exefs.nsp");
    if (R_SUCCEEDED(rc) || rc == 0x202) {
        fsFsRenameFile(sd, HOME_KEPT "previous.nsp", HOME_DIR "/exefs.nsp");
        fsFsRenameDirectory(sd, HOME_KEPT "previous-exefs", HOME_DIR "/exefs");
        fsFsDeleteDirectory(sd, HOME_DIR); // only if empty
        fsFsDeleteFile(sd, HOME_KEPT "installed.txt");
        fsFsDeleteFile(sd, HOME_KEPT "tries");
        fsFsCreateFile(sd, HOME_KEPT "rescued", 0, 0); // HolyLauncher tells the user
        fsFsCommit(sd);
    }
    fsFsClose(sd);
    if (R_SUCCEEDED(smInitialize())) {
        if (R_SUCCEEDED(spsmInitialize()))
            spsmShutdown(true);
        svcSleepThread(5000000000ULL);
        if (R_SUCCEEDED(bpcInitialize()))
            bpcRebootSystem();
    }
    svcSleepThread(5000000000ULL);
    diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 45));
}

static void startHome(void) {
    FsFileSystem sd;
    const Result rc = fsOpenSdCardFileSystem(&sd);
    if (R_FAILED(rc))
        diagAbortWithResult(rc);

    // Counted here, removed by HolyLauncher once it runs: still there means it did not.
    char tries = '0';
    u64 br = 0;
    if (!readSdFile(&sd, HOME_KEPT "tries", &tries, 1, &br) || br != 1 || tries < '0' || tries > '9')
        tries = '0';
    FsDirEntryType type;
    const bool nro = R_SUCCEEDED(fsFsGetEntryType(&sd, HOME_NRO, &type)) && type == FsDirEntryType_File;
    if (!nro || tries >= '0' + HOME_MAX_TRIES)
        rescueHome(&sd);
    tries++;
    FsFile f;
    fsFsDeleteFile(&sd, HOME_KEPT "tries");
    if (R_SUCCEEDED(fsFsCreateFile(&sd, HOME_KEPT "tries", 1, 0)) && R_SUCCEEDED(fsFsOpenFile(&sd, HOME_KEPT "tries", FsOpenMode_Write, &f))) {
        fsFileWrite(&f, 0, &tries, 1, FsWriteOption_Flush);
        fsFileClose(&f);
    }
    fsFsCommit(&sd);
    fsFsClose(&sd);

    g_home = true;
    strcpy(g_nextNroPath, "sdmc:" HOME_NRO);
    strcpy(g_nextArgv, "sdmc:" HOME_NRO);
    strcpy(g_defaultNroPath, g_nextNroPath);
    strcpy(g_defaultArgv, g_nextArgv);
}
