// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// frodohost.cpp -- Frodo's core and Hira-V glue (FrodoC64/frodo/, hirav/glue.cpp)
// on the host, run as the app runs it (Hira-V; not part of Frodo). The
// reference the app is held to.
//
//   frodohost ROMDIR FRAMES [PROG.prg|-] [OUT] [TYPE]
//
// ROMDIR holds basic, kernal and chargen (the names ChipsC64/hirav/roms.h
// knows), and 1541 (or dos1541.bin, 1541.rom) if it is to be emulated at the
// processor level. FRODODRIVE8=PATH mounts a disk image in drive 8, and
// FRODOCART=PATH a .crt in the expansion port (nothing is loaded then). FRAMES
// display frames (60 Hz) are run: 985248 cycles a second, a raster line (63
// cycles) at a time, 800 samples a display frame. A PROG is loaded (and RUN, if
// it loads at $0801) once BASIC is up; with FRODODRIVE8 and no PROG,
// LOAD"*",8,1 and RUN are typed. TYPE is typed after that, a key down 2
// display frames and up 2, by C64 key position ('|' is RETURN, '"' Shift+2).
// Written: OUT.ppm (the last picture), OUT.raw (every sample, 48 kHz mono s16),
// and on stdout a line a picture (each VBlank) with its hash. FRODOSNAP=N also
// writes OUT-FRAME.ppm every N display frames (what an attract mode shows).
// Each .ppm is the last whole picture, copied at its VBlank, as the app shows
// it: the VIC's buffer itself is part-drawn at the end of most display frames.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include "frodo_api.h"
#include "hirav_fs.h"
#include "roms.h"
#include "c64keyboard.hpp"		// apps/common: a PC key's place as the C64's matrix key

namespace hirav_fs {
bool is_directory(const std::string & p) { struct stat st; return !p.empty() && stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
bool is_regular_file(const std::string & p) { struct stat st; return !p.empty() && stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }
bool remove(const std::string & p) { return unlink(p.c_str()) == 0; }
}

static uint8_t * slurp(const char * path, size_t * size)
{
	FILE * f = fopen(path, "rb");
	if (!f) return nullptr;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t * d = static_cast<uint8_t *>(malloc(n > 0 ? size_t(n) : 1));
	if (d && fread(d, 1, size_t(n), f) != size_t(n)) { free(d); d = nullptr; }
	fclose(f);
	*size = d ? size_t(n) : 0;
	return d;
}

static uint8_t * rom(const char * dir, const char * const * names, size_t want, bool needed)
{
	for (; *names; ++names) {
		std::string p = std::string(dir) + "/" + *names;
		size_t n = 0;
		uint8_t * d = slurp(p.c_str(), &n);
		if (d && n == want) return d;
		free(d);
	}
	if (needed) { fprintf(stderr, "frodohost: no ROM of %zu bytes in %s\n", want, dir); exit(1); }
	return nullptr;
}

// A character typed by C64 key position: its USB usage (usys::HID_KEY_*), and whether Shift is held.
static bool key_for(char c, unsigned * usage, bool * shift)
{
	static const char * letters = "abcdefghijklmnopqrstuvwxyz";
	static const unsigned lcode[26] = { 0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0x0c,0x0d,0x0e,0x0f,0x10,
	                                    0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19,0x1a,0x1b,0x1c,0x1d };
	static const unsigned dcode[10] = { 0x27,0x1e,0x1f,0x20,0x21,0x22,0x23,0x24,0x25,0x26 };
	*shift = false;
	if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
	if (const char * p = strchr(letters, c); p && c) { *usage = lcode[p - letters]; return true; }
	if (c >= '0' && c <= '9') { *usage = dcode[c - '0']; return true; }
	switch (c) {
		case ' ': *usage = 0x2c; return true;
		case '|': *usage = 0x28; return true;			// RETURN
		case '"': *usage = 0x1f; *shift = true; return true;	// Shift+2
		case '$': *usage = 0x21; *shift = true; return true;	// Shift+4
		case ',': *usage = 0x36; return true;
		case '.': *usage = 0x37; return true;
		case '/': *usage = 0x38; return true;
		case '+': *usage = 0x2d; return true;
		case '-': *usage = 0x2e; return true;
		case '*': *usage = 0x30; return true;
		case ':': *usage = 0x33; return true;
		case ';': *usage = 0x34; return true;
		case '=': *usage = 0x4e; return true;
	}
	return false;
}

static void log_line(const char * s) { printf("frodo: %s\n", s); }

// The picture now, as a PPM.
static uint8_t g_picture[FRODO_W * FRODO_H];	// the last whole picture (VBlank)

static void write_ppm(const char * path)
{
	FILE * p = fopen(path, "wb");
	fprintf(p, "P6\n%d %d\n255\n", FRODO_W, FRODO_H);
	const uint32_t * pal = frodo_palette();
	const uint8_t * b = g_picture;
	for (unsigned i = 0; i < FRODO_W * FRODO_H; ++i) {
		const uint32_t c = pal[b[i] & 15];
		const uint8_t rgb[3] = { uint8_t(c), uint8_t(c >> 8), uint8_t(c >> 16) };
		fwrite(rgb, 1, 3, p);
	}
	fclose(p);
}

int main(int argc, char ** argv)
{
	if (argc < 3) { fprintf(stderr, "usage: frodohost ROMDIR FRAMES [PROG.prg|-] [OUT] [TYPE]\n"); return 2; }
	const char * dir = argv[1];
	const unsigned frames = unsigned(atoi(argv[2]));
	const char * prog = argc > 3 && strcmp(argv[3], "-") ? argv[3] : nullptr;
	const char * out = argc > 4 ? argv[4] : "frodohost";
	const char * type = argc > 5 ? argv[5] : nullptr;
	const char * drive8 = getenv("FRODODRIVE8");
	const char * cart = getenv("FRODOCART");
	const unsigned snap = getenv("FRODOSNAP") ? unsigned(atoi(getenv("FRODOSNAP"))) : 0;
	static const char * const drive_names[] = { "1541", "1541.rom", "1541.bin", "dos1541", "dos1541.bin", nullptr };

	uint8_t * basic = rom(dir, c64h_basic_names, 0x2000, true);
	uint8_t * kernal = rom(dir, c64h_kernal_names, 0x2000, true);
	uint8_t * chars = rom(dir, c64h_chargen_names, 0x1000, true);
	uint8_t * drive = rom(dir, drive_names, 0x4000, false);
	size_t prog_n = 0;
	uint8_t * prog_d = prog ? slurp(prog, &prog_n) : nullptr;
	if (prog && !prog_d) { fprintf(stderr, "frodohost: no %s\n", prog); return 1; }

	if (frodo_init(basic, kernal, chars, drive, drive8, cart, log_line)) return 1;

	static int16_t audio[800];
	FILE * raw = fopen((std::string(out) + ".raw").c_str(), "wb");
	unsigned pictures = 0, typed_from = 0;
	bool loaded = (!prog_d && !drive8) || cart;
	uint64_t acc = 0;
	for (unsigned f = 0; f < frames; ++f) {
		if (!loaded && frodo_ready()) {
			if (prog_d) {
				const int at = frodo_load_prg(prog_d, uint32_t(prog_n));
				printf("load: %s at $%04x, display frame %u\n", prog, unsigned(at), f);
			} else {
				frodo_load_drive8();
				printf("load: LOAD\"*\",8,1 typed, display frame %u\n", f);
			}
			loaded = true;
		}
		if (type && loaded && !typed_from && frodo_ready()) typed_from = f + 30;
		if (type && typed_from && f >= typed_from) {
			const unsigned k = (f - typed_from) / 4, phase = (f - typed_from) % 4;
			if (k < strlen(type)) {
				unsigned code; bool shift;
				if (key_for(type[k], &code, &shift)) {
					const int m = c64kbd::of_position(uint8_t(code));	// by position, Shift the C64's
					if (m >= 0 && phase == 0) { if (shift) frodo_matrix(c64kbd::LSHIFT, 1); frodo_matrix(unsigned(m), 1); }
					if (m >= 0 && phase == 2) { frodo_matrix(unsigned(m), 0); if (shift) frodo_matrix(c64kbd::LSHIFT, 0); }
				}
			}
		}
		// A display frame's cycles, a line at a time
		for (acc += 985248; acc >= 60 * 63; acc -= 60 * 63) {
			if (frodo_line()) {
				frodo_vblank();
				const uint8_t * b = frodo_bitmap();
				memcpy(g_picture, b, sizeof g_picture);
				uint32_t h = 2166136261u;
				for (unsigned i = 0; i < FRODO_W * FRODO_H; ++i) h = (h ^ b[i]) * 16777619u;
				printf("pic %u frame %u %08x\n", pictures++, f, h);
			}
		}
		frodo_audio(audio, 800);
		fwrite(audio, 2, 800, raw);
		if (snap && (f + 1) % snap == 0) write_ppm((std::string(out) + "-" + std::to_string(f + 1) + ".ppm").c_str());
	}
	fclose(raw);

	write_ppm((std::string(out) + ".ppm").c_str());
	printf("pictures %u in %u display frames\n", pictures, frames);
	return 0;
}
