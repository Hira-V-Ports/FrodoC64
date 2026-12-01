// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
#pragma once
// frodo_api.h -- the machine (hirav/glue.cpp, hosted C++ with Frodo's core) as
// the frontend (FrodoC64/frodo.cpp, freestanding) sees it (Hira-V; not part
// of Frodo). Plain C: the two halves are built against different headers.
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The machine, from its ROMs (BASIC and KERNAL 8 KiB, characters 4 KiB; the
// 1541's 16 KiB, or null: the drive is then emulated at the DOS level, which
// needs Commodore's KERNAL), a disk or archive in drive 8 (a path, or null), a
// cartridge in the expansion port (a .crt path, or null: Frodo's Cartridge::
// FromFile, the types it knows), and where its messages go. Nonzero if the
// cartridge was given and could not be fitted (the reason went to `log`).
int frodo_init(const uint8_t * basic, const uint8_t * kernal, const uint8_t * chars, const uint8_t * drive,
               const char * drive8, const char * cart, void (*log)(const char *));

// One raster line (63 cycles, PAL); 1 if it began a new frame (VBlank).
int frodo_line(void);
// The VBlank's work: the keyboard and joysticks into CIA 1, the TOD clocks.
void frodo_vblank(void);

// The picture: FRODO_W x FRODO_H colour numbers (0..15), FRODO_W a line.
#define FRODO_W 384
#define FRODO_H 272
const uint8_t * frodo_bitmap(void);
// The 16 colours, 0xAABBGGRR (Frodo's Pepto palette).
const uint32_t * frodo_palette(void);

// n samples of the SID, 48 kHz mono, made now.
void frodo_audio(int16_t * buf, int n);

// A key of the C64's matrix: row * 8 + column (apps/common/c64keyboard.hpp), down or up.
void frodo_matrix(unsigned m, int down);
void frodo_release_keys(void);
// Joystick port 1 or 2 (port & 1: 0 is port 1), FRODO_JOY_* held.
#define FRODO_JOY_UP 0x01
#define FRODO_JOY_DOWN 0x02
#define FRODO_JOY_LEFT 0x04
#define FRODO_JOY_RIGHT 0x08
#define FRODO_JOY_FIRE 0x10
void frodo_joystick(int port, uint8_t bits);

void frodo_reset(void);
void frodo_restore(void);	// the RESTORE key: an NMI

// BASIC is up and waiting for a line (READY. at a line's start, the keyboard
// buffer empty, the cursor blinking): the moment to load a program.
int frodo_ready(void);
// A .prg into memory, BASIC's pointers set; RUN typed if it loads at $0801.
// Its load address, or -1 if too short.
int frodo_load_prg(const uint8_t * data, uint32_t size);
// LOAD"*",8,1 and RUN typed, for the disk in drive 8.
void frodo_load_drive8(void);

#ifdef __cplusplus
}
#endif
