// Copyright (C) the sphaira authors, 2026 HolyJoey (this interface, December 2026)
// SPDX-License-Identifier: GPL-3.0-only
// Public interface of the program NCA builder adapted from sphaira (GPL-3.0).
#pragma once

#include <switch.h>

#include <span>
#include <string>
#include <utility>
#include <vector>

namespace sphaira::owo {

enum class AddressSpace : u8 { Bit32 = 0, Bit36 = 1, Bit32NoAlias = 2, Bit39 = 3 };
enum class Cores : u8 { Three = 3, Four = 4 };

// The console's NCA header key, derived through spl (no keys file needed).
Result DeriveHeaderKey(u8 out[0x20]);

// A program NCA for program_id: hbl (main + main.npdm, patched for cores and
// address space) and a romfs with the given files ("/nextNroPath", ...).
// npdm_ok is false if the NPDM could not be patched or the key not derived.
std::vector<u8> BuildProgramNca(u64 program_id, std::span<const u8> hbl_main, std::span<const u8> hbl_npdm,
                                const std::vector<std::pair<std::string, std::string>>& romfs_files,
                                Cores cores, AddressSpace address_space, bool& npdm_ok);

// The same patched hbl as an exefs.nsp, for a one-start override of program_id.
std::vector<u8> BuildExefsNsp(u64 program_id, std::span<const u8> hbl_main, std::span<const u8> hbl_npdm, Cores cores,
                              AddressSpace address_space, bool& npdm_ok);

}  // namespace sphaira::owo
