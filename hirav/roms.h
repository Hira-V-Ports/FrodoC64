// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
#pragma once
// roms.h -- the file names the C64's three ROMs are looked for under, in a
// `roms` folder of the settings (Hira-V; not part of Frodo; ChipsC64 keeps the same list). The plain names
// first, then the names they have in VICE's data folders and in the usual
// dumps, then the MEGA65 project's free Open ROMs (open-roms, bin/): a C64 that
// boots to its own BASIC with no Commodore code at all.
static const char* const c64h_basic_names[] = {
    "basic", "basic.bin", "basic.rom", "basic-901226-01.bin", "basic_generic.rom", 0 };
static const char* const c64h_kernal_names[] = {
    "kernal", "kernal.bin", "kernal.rom", "kernal-901227-03.bin", "kernal_generic.rom", 0 };
static const char* const c64h_chargen_names[] = {
    "chargen", "chargen.bin", "chargen.rom", "characters-901225-01.bin", "chargen_openroms.rom", 0 };
