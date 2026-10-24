// glue.cpp -- Frodo's machine for Hira-V (Hira-V; not part of Frodo).
//
// Upstream's C64.cpp is the machine and its SDL frontend in one: the main loop,
// timing, joysticks, snapshots, rewind, the prefs editor. This file is the
// machine's half, for Frodo Lite (the line-based core): the chips built and
// wired as C64::C64 does, the ROMs from the frontend's files, the ROM patches,
// reset, one raster line as main_loop runs it, and the VBlank's work. Plus the
// Display and Prefs the core expects (hirav/Display.h, hirav/Prefs.h). The
// frontend (FrodoC64/frodo.cpp, freestanding like every Hira-V app) reaches it
// through the C functions at the end, hirav/frodo_api.h.
#include "sysdeps.h"
#include "usys_abi.hpp"              // the keys' USB usages (usys::HID_KEY_*)

#include "C64.h"
#include "CPUC64.h"
#include "CPU1541.h"
#include "1541gcr.h"
#include "VIC.h"
#include "SID.h"
#include "CIA.h"
#include "IEC.h"
#include "Cartridge.h"
#include "Tape.h"
#include "Display.h"
#include "Prefs.h"
#include "main.h"
#include "frodo_api.h"

bool IsFrodoSC = false;
C64 * TheC64 = nullptr;
Prefs & ThePrefs = *new Prefs;		// hirav/Prefs.h: no destructor to register

static void (*s_log)(const char *) = nullptr;		// frodo_init's: the frontend's console
static void say(const std::string & s) { if (s_log) s_log(s.c_str()); }
static bool s_cart_fitted = false;					// C64::C64's: Prefs' cartridge is in the port


/*
 *  Prefs: upstream's defaults (Prefs.cpp), less the frontend's, and with the
 *  1541 emulated at the DOS level -- the processor-level 1541 needs its ROM,
 *  which the frontend may not have (frodo_init turns it on if it does).
 */

Prefs::Prefs()
{
	NormalCycles = CYCLES_PER_LINE;
	BadLineCycles = CYCLES_PER_LINE - 40;
	CIACycles = CYCLES_PER_LINE;
	FloppyCycles = 64;
	TestMaxFrames = 0;

	SIDType = SIDTYPE_DIGITAL_6581;
	REUType = REU_NONE;
	Palette = PALETTE_PEPTO;

	SpriteCollisions = true;
	LimitSpeed = true;
	FastReset = true;
	CIAIRQHack = false;
	MapSlash = true;
	Emul1541Proc = false;
	ShowLEDs = true;
	AutoStart = false;
	TestBench = false;
}


/*
 *  Display: the VIC's frame buffer, and the keyboard by position -- upstream's
 *  translate_key (Display.cpp), from USB usages instead of SDL scancodes.
 */

#define MATRIX(a,b) (((a) << 3) | (b))

// A key by position (its USB usage, usys::HID_KEY_*) as upstream's c64_key: MATRIX(row,
// column), | 0x80 for a key the C64 shifts (cursor up/left, F2/4/6/8, INST),
// | 0x40 for the keypad's joystick (its bits). -1: not a C64 key.
static int c64_key_of(unsigned usage)
{
	switch (usage) {
		case usys::HID_KEY_A: return MATRIX(1,2);	// A
		case usys::HID_KEY_B: return MATRIX(3,4);	// B
		case usys::HID_KEY_C: return MATRIX(2,4);	// C
		case usys::HID_KEY_D: return MATRIX(2,2);	// D
		case usys::HID_KEY_E: return MATRIX(1,6);	// E
		case usys::HID_KEY_F: return MATRIX(2,5);	// F
		case usys::HID_KEY_G: return MATRIX(3,2);	// G
		case usys::HID_KEY_H: return MATRIX(3,5);	// H
		case usys::HID_KEY_I: return MATRIX(4,1);	// I
		case usys::HID_KEY_J: return MATRIX(4,2);	// J
		case usys::HID_KEY_K: return MATRIX(4,5);	// K
		case usys::HID_KEY_L: return MATRIX(5,2);	// L
		case usys::HID_KEY_M: return MATRIX(4,4);	// M
		case usys::HID_KEY_N: return MATRIX(4,7);	// N
		case usys::HID_KEY_O: return MATRIX(4,6);	// O
		case usys::HID_KEY_P: return MATRIX(5,1);	// P
		case usys::HID_KEY_Q: return MATRIX(7,6);	// Q
		case usys::HID_KEY_R: return MATRIX(2,1);	// R
		case usys::HID_KEY_S: return MATRIX(1,5);	// S
		case usys::HID_KEY_T: return MATRIX(2,6);	// T
		case usys::HID_KEY_U: return MATRIX(3,6);	// U
		case usys::HID_KEY_V: return MATRIX(3,7);	// V
		case usys::HID_KEY_W: return MATRIX(1,1);	// W
		case usys::HID_KEY_X: return MATRIX(2,7);	// X
		case usys::HID_KEY_Y: return MATRIX(3,1);	// Y
		case usys::HID_KEY_Z: return MATRIX(1,4);	// Z

		case usys::HID_KEY_0: return MATRIX(4,3);	// 0
		case usys::HID_KEY_1: return MATRIX(7,0);	// 1
		case usys::HID_KEY_2: return MATRIX(7,3);	// 2
		case usys::HID_KEY_3: return MATRIX(1,0);	// 3
		case usys::HID_KEY_4: return MATRIX(1,3);	// 4
		case usys::HID_KEY_5: return MATRIX(2,0);	// 5
		case usys::HID_KEY_6: return MATRIX(2,3);	// 6
		case usys::HID_KEY_7: return MATRIX(3,0);	// 7
		case usys::HID_KEY_8: return MATRIX(3,3);	// 8
		case usys::HID_KEY_9: return MATRIX(4,0);	// 9

		case usys::HID_KEY_SPACE: return MATRIX(7,4);	// Space
		case usys::HID_KEY_GRAVE: return MATRIX(7,1);	// ` : left arrow
		case usys::HID_KEY_BACKSLASH: return MATRIX(6,6);	// \ : up arrow
		case usys::HID_KEY_COMMA: return MATRIX(5,7);	// ,
		case usys::HID_KEY_PERIOD: return MATRIX(5,4);	// .
		case usys::HID_KEY_MINUS: return MATRIX(5,0);	// - : +
		case usys::HID_KEY_EQUALS: return MATRIX(5,3);	// = : -
		case usys::HID_KEY_LBRACKET: return MATRIX(5,6);	// [ : @
		case usys::HID_KEY_RBRACKET: return MATRIX(6,1);	// ] : *
		case usys::HID_KEY_SEMICOLON: return MATRIX(5,5);	// ; : :
		case usys::HID_KEY_APOSTROPHE: return MATRIX(6,2);	// ' : ;
		case usys::HID_KEY_SLASH: return MATRIX(6,7);	// /

		case usys::HID_KEY_ESCAPE: return MATRIX(7,7);			// Esc: RUN/STOP
		case usys::HID_KEY_ENTER: return MATRIX(0,1);			// Enter: RETURN
		case usys::HID_KEY_BACKSPACE:								// Backspace
		case usys::HID_KEY_DELETE: return MATRIX(0,0);			// Delete: INST/DEL
		case usys::HID_KEY_INSERT: return MATRIX(0,0) | 0x80;	// Insert: INST
		case usys::HID_KEY_HOME: return MATRIX(6,3);			// Home: CLR/HOME
		case usys::HID_KEY_END: return MATRIX(6,0);			// End: pound
		case usys::HID_KEY_PAGEUP: return MATRIX(6,6);			// Page Up: up arrow
		case usys::HID_KEY_PAGEDOWN: return MATRIX(6,5);			// Page Down: =

		case usys::HID_KEY_LCTRL:								// left Ctrl
		case usys::HID_KEY_TAB:								// Tab
		case usys::HID_KEY_RCTRL: return MATRIX(7,2);			// right Ctrl: CTRL
		case usys::HID_KEY_LSHIFT: return MATRIX(1,7);			// left Shift
		case usys::HID_KEY_RSHIFT: return MATRIX(6,4);			// right Shift
		case usys::HID_KEY_LALT:								// left Alt
		case usys::HID_KEY_RALT: return MATRIX(7,5);			// right Alt: C=

		case usys::HID_KEY_UP: return MATRIX(0,7) | 0x80;	// cursor up
		case usys::HID_KEY_DOWN: return MATRIX(0,7);			// cursor down
		case usys::HID_KEY_LEFT: return MATRIX(0,2) | 0x80;	// cursor left
		case usys::HID_KEY_RIGHT: return MATRIX(0,2);			// cursor right

		case usys::HID_KEY_F1: return MATRIX(0,4);			// F1
		case usys::HID_KEY_F2: return MATRIX(0,4) | 0x80;	// F2
		case usys::HID_KEY_F3: return MATRIX(0,5);			// F3
		case usys::HID_KEY_F4: return MATRIX(0,5) | 0x80;	// F4
		case usys::HID_KEY_F5: return MATRIX(0,6);			// F5
		case usys::HID_KEY_F6: return MATRIX(0,6) | 0x80;	// F6
		case usys::HID_KEY_F7: return MATRIX(0,3);			// F7
		case usys::HID_KEY_F8: return MATRIX(0,3) | 0x80;	// F8

		case usys::HID_KEY_KP_0:								// keypad 0
		case usys::HID_KEY_KP_5: return 0x10 | 0x40;			// keypad 5: fire
		case usys::HID_KEY_KP_1: return 0x06 | 0x40;			// keypad 1: down left
		case usys::HID_KEY_KP_2: return 0x02 | 0x40;			// keypad 2: down
		case usys::HID_KEY_KP_3: return 0x0a | 0x40;			// keypad 3: down right
		case usys::HID_KEY_KP_4: return 0x04 | 0x40;			// keypad 4: left
		case usys::HID_KEY_KP_6: return 0x08 | 0x40;			// keypad 6: right
		case usys::HID_KEY_KP_7: return 0x05 | 0x40;			// keypad 7: up left
		case usys::HID_KEY_KP_8: return 0x01 | 0x40;			// keypad 8: up
		case usys::HID_KEY_KP_9: return 0x09 | 0x40;			// keypad 9: up right
	}
	return -1;
}

Display::Display(C64 * c64) : the_c64(c64)
{
	memset(bitmap, 0, sizeof(bitmap));
	ReleaseAll();
}

void Display::ReleaseAll()
{
	memset(key_matrix_, 0xff, sizeof(key_matrix_));
	memset(rev_matrix_, 0xff, sizeof(rev_matrix_));
	joystick_ = 0xff;
}

void Display::Key(unsigned usage, bool down)
{
	int c64_key = c64_key_of(usage & 0xff);
	if (c64_key < 0) {
		return;
	}

	// The keypad's joystick
	if (c64_key & 0x40) {
		c64_key &= 0x1f;
		if (down) {
			joystick_ &= ~c64_key;
		} else {
			joystick_ |= c64_key;
		}
		return;
	}

	// Other keys, as translate_key (a shifted key holds the right Shift too)
	bool shifted = c64_key & 0x80;
	int c64_byte = (c64_key >> 3) & 7;
	int c64_bit = c64_key & 7;
	if (!down) {
		if (shifted) {
			key_matrix_[6] |= 0x10;
			rev_matrix_[4] |= 0x40;
		}
		key_matrix_[c64_byte] |= (1 << c64_bit);
		rev_matrix_[c64_bit] |= (1 << c64_byte);
	} else {
		if (shifted) {
			key_matrix_[6] &= 0xef;
			rev_matrix_[4] &= 0xbf;
		}
		key_matrix_[c64_byte] &= ~(1 << c64_bit);
		rev_matrix_[c64_bit] &= ~(1 << c64_byte);
	}
}

void Display::PollKeyboard(uint8_t * key_matrix, uint8_t * rev_matrix, uint8_t * joystick)
{
	memcpy(key_matrix, key_matrix_, sizeof(key_matrix_));
	memcpy(rev_matrix, rev_matrix_, sizeof(rev_matrix_));
	*joystick = joystick_;
}

void Display::SetLEDs(int l0, int l1, int l2, int l3)
{
	led[0] = l0; led[1] = l1; led[2] = l2; led[3] = l3;
}

void Display::ShowNotification(std::string s)
{
	say(s);
}


/*
 *  The machine
 */

C64::C64() : quit_requested(false), prefs_editor_requested(false), load_snapshot_requested(false)
{
	// Allocate RAM/ROM memory
	RAM = new uint8_t[C64_RAM_SIZE];
	Basic = new uint8_t[BASIC_ROM_SIZE];
	Kernal = new uint8_t[KERNAL_ROM_SIZE];
	Char = new uint8_t[CHAR_ROM_SIZE];
	Color = new uint8_t[COLOR_RAM_SIZE];
	RAM1541 = new uint8_t[DRIVE_RAM_SIZE];
	ROM1541 = new uint8_t[DRIVE_ROM_SIZE];
	memset(Basic, 0, BASIC_ROM_SIZE);
	memset(Kernal, 0, KERNAL_ROM_SIZE);
	memset(Char, 0, CHAR_ROM_SIZE);
	memset(ROM1541, 0, DRIVE_ROM_SIZE);

	TheDisplay = new Display(this);
	init_memory();

	// Create the chips (the ROMs are given later, HiravLoadROMs)
	TheCPU = new MOS6510(this, RAM, Basic, Kernal, Char, Color);

	TheGCRDisk = new GCRDisk(RAM1541);
	TheCPU1541 = new MOS6502_1541(this, TheGCRDisk, RAM1541, ROM1541);
	TheGCRDisk->SetCPU(TheCPU1541);

	TheVIC = new MOS6569(this, TheDisplay, TheCPU, RAM, Char, Color);
	TheSID = new MOS6581;
	TheCIA1 = new MOS6526_1(TheCPU, TheVIC);
	TheCIA2 = TheCPU1541->TheCIA2 = new MOS6526_2(TheCPU, TheVIC, TheCPU1541);
	TheIEC = new IEC(this);
	TheTape = new Tape(TheCIA1);
	// The expansion port: the cartridge Prefs names (frodo_init), else none
	TheCart = nullptr;
	if (!ThePrefs.CartridgePath.empty()) {
		std::string error;
		TheCart = Cartridge::FromFile(ThePrefs.CartridgePath, error);
		s_cart_fitted = TheCart != nullptr;
		if (TheCart == nullptr) {
			say("frodo: cartridge " + ThePrefs.CartridgePath + ": " + error);
		}
	}
	if (TheCart == nullptr) {
		TheCart = new NoCartridge;
	}

	TheCPU->SetChips(TheVIC, TheSID, TheCIA1, TheCIA2, TheCart, TheIEC, TheTape);

	cycle_counter = 0;
	joykey = 0xff;
}

void C64::init_memory()
{
	// Initialize RAM with powerup pattern (upstream's, from a PAL C64)
	uint8_t *p = RAM;
	for (unsigned i = 0; i < 512; ++i) {
		for (unsigned j = 0; j < 64; ++j) {
			if (j == 4 || j == 5) {
				*p++ = (i & 1) ? 0x03 : 0x01;
			} else if (j == 7) {
				*p++ = 0x07;
			} else if (j == 32 || j == 57 || j == 58) {
				*p++ = 0xff;
			} else if (j == 55) {
				*p++ = (i & 1) ? 0x07 : 0x05;
			} else if (j == 56) {
				*p++ = (i & 1) ? 0x2f : 0x27;
			} else if (j == 59) {
				*p++ = 0x10;
			} else if (j == 60) {
				*p++ = 0x05;
			} else {
				*p++ = 0x00;
			}
		}
		for (unsigned j = 0; j < 64; ++j) {
			if (j == 36) {
				*p++ = 0xfb;
			} else if (j == 63) {
				*p++ = (i & 1) ? 0xff : 0x7c;
			} else {
				*p++ = 0xff;
			}
		}
	}
	p = Color;
	for (unsigned i = 0; i < COLOR_RAM_SIZE; ++i) {
		*p++ = rand() & 0x0f;
	}
	memset(RAM1541, 0, DRIVE_RAM_SIZE);
}


/*
 *  ROM patches: upstream's patch_roms, against the original bytes at each
 *  patch site instead of the built-in ROMs (Commodore's, which are not taken).
 *  A patch goes in only where the loaded ROM holds those bytes, as upstream's
 *  apply_patch checks -- so a different ROM (Open ROMs) is left as it is.
 *  The auto-start patch is not made: the frontend starts programs itself, from
 *  any ROM (frodo_ready).
 */

struct Patch {
	uint8_t * C64::* rom;
	uint16_t offset;
	uint8_t size;
	uint8_t original[5];
	uint8_t patched[5];
};

static void apply_patch(bool apply, uint8_t * rom, const Patch & p)
{
	if (apply) {
		if (memcmp(rom + p.offset, p.original, p.size) == 0) {
			memcpy(rom + p.offset, p.patched, p.size);
		}
	} else {
		if (memcmp(rom + p.offset, p.patched, p.size) == 0) {
			memcpy(rom + p.offset, p.original, p.size);
		}
	}
}

void C64::patch_roms(bool fast_reset, bool emul_1541_proc, bool)
{
	static const Patch fast_reset_patches[] = {
		{ &C64::Kernal,  0x1d84, 2, { 0xd0, 0xe8 },             { 0xa0, 0x00 } },
		{ &C64::ROM1541, 0x2ab1, 4, { 0xfa, 0x8a, 0xd5, 0x00 }, { 0xfb, 0x4c, 0xc9, 0xea } },	// Skip zero page test, just clear
		{ &C64::ROM1541, 0x2ad1, 3, { 0xa8, 0xa2, 0x20 },       { 0x4c, 0xea, 0xea } },		// Skip ROM test
		{ &C64::ROM1541, 0x2b00, 3, { 0xa2, 0x07, 0xc6 },       { 0x4c, 0x22, 0xeb } },		// Skip RAM test...
		{ &C64::ROM1541, 0x2af2, 4, { 0x98, 0x18, 0x65, 0x76 }, { 0xea, 0xea, 0xa9, 0x00 } },	// ...just clear
	};
	static const Patch iec_patches[] = {
		{ &C64::Kernal, 0x0d40, 2, { 0x78, 0x20 }, { 0xf2, 0x00 } },	// IECOut
		{ &C64::Kernal, 0x0d23, 2, { 0x78, 0x20 }, { 0xf2, 0x01 } },	// IECOutATN
		{ &C64::Kernal, 0x0d36, 2, { 0x78, 0x20 }, { 0xf2, 0x02 } },	// IECOutSec
		{ &C64::Kernal, 0x0e13, 2, { 0x78, 0xa9 }, { 0xf2, 0x03 } },	// IECIn
		{ &C64::Kernal, 0x0def, 2, { 0x78, 0x20 }, { 0xf2, 0x04 } },	// IECSetATN
		{ &C64::Kernal, 0x0dbe, 2, { 0xad, 0x00 }, { 0xf2, 0x05 } },	// IECRelATN
		{ &C64::Kernal, 0x0dcc, 2, { 0x78, 0x20 }, { 0xf2, 0x06 } },	// IECTurnaround
		{ &C64::Kernal, 0x0e03, 2, { 0x20, 0xbe }, { 0xf2, 0x07 } },	// IECRelease
	};
	static const Patch drive_patches[] = {
		{ &C64::ROM1541, 0x2ae4, 2, { 0xd0, 0x39 }, { 0xea, 0xea } },							// Don't check ROM checksum
		{ &C64::ROM1541, 0x2ae8, 2, { 0xd0, 0xdf }, { 0xea, 0xea } },
		{ &C64::ROM1541, 0x2c9b, 2, { 0x4c, 0xff }, { 0xf2, 0x00 } },							// DOS idle loop
		{ &C64::ROM1541, 0x3594, 5, { 0xa9, 0xff, 0x8d, 0x03, 0x1c }, { 0x20, 0xf2, 0xf5, 0xf2, 0x01 } },	// Write sector
		{ &C64::ROM1541, 0x3b0c, 2, { 0x20, 0xa3 }, { 0xf2, 0x02 } },							// Format track
	};
	for (const Patch & p : fast_reset_patches) apply_patch(fast_reset, this->*p.rom, p);
	for (const Patch & p : iec_patches) apply_patch(!emul_1541_proc, this->*p.rom, p);
	for (const Patch & p : drive_patches) apply_patch(true, this->*p.rom, p);
}

void C64::HiravLoadROMs(const uint8_t * basic, const uint8_t * kernal, const uint8_t * chars, const uint8_t * drive)
{
	memcpy(Basic, basic, BASIC_ROM_SIZE);
	memcpy(Kernal, kernal, KERNAL_ROM_SIZE);
	memcpy(Char, chars, CHAR_ROM_SIZE);
	if (drive) {
		memcpy(ROM1541, drive, DRIVE_ROM_SIZE);
	}
	patch_roms(ThePrefs.FastReset, ThePrefs.Emul1541Proc, false);
}

void C64::Reset(bool clear_memory)
{
	TheCPU->AsyncReset();
	TheCPU1541->AsyncReset();
	TheGCRDisk->Reset();
	TheTape->Reset();
	TheSID->Reset();
	TheCIA1->Reset();
	TheCIA2->Reset();
	TheIEC->Reset();
	TheCart->Reset();
	if (clear_memory) {
		init_memory();
	}
}

void C64::NMI()
{
	TheCPU->AsyncNMI();
}

void C64::RequestQuit(int exit_code)
{
	quit_requested = true;
	main_loop_exit_code = exit_code;
}

void C64::AutoStartOp() { }		// The auto-start patch is never made (patch_roms)

void C64::SetDriveLEDs(int l0, int l1, int l2, int l3)
{
	TheDisplay->SetLEDs(l0, l1, l2, l3);
}

void C64::ShowNotification(std::string s)
{
	TheDisplay->ShowNotification(s);
}

// One raster line, as main_loop (Frodo Lite) runs it.
bool C64::HiravLine()
{
	int cycles = 0;
	unsigned flags = TheVIC->EmulateLine(cycles);

	TheSID->EmulateLine();

	if (ThePrefs.Emul1541Proc) {
		int cycles_1541 = ThePrefs.FloppyCycles;
		TheCPU1541->CountVIATimers(cycles_1541);

		if (!TheCPU1541->Idle) {
			// 1541 processor active, alternately execute 6502 and 6510
			// instructions until both have used up their cycles. What each
			// ran past the line's end the next line owes, as when EmulateLine
			// runs a whole line (borrowed_cycles); upstream drops it, and the
			// C64 ran about an instruction a line fast while the drive was
			// awake -- Double Dragon's sprite multiplexer, timed to the line,
			// then switched a band's pointers a line early now and then.
			cycles -= TheCPU->HiravBorrowed();
			cycles_1541 -= TheCPU1541->HiravBorrowed();
			while (cycles >= 0 || cycles_1541 >= 0) {
				if (cycles > cycles_1541) {
					cycles -= TheCPU->EmulateLine(1);
				} else {
					int used = TheCPU1541->EmulateLine(1);
					cycles_1541 -= used;
					cycle_counter += used;	// Needed for GCR timing
				}
			}
			TheCPU->HiravBorrowed() = -cycles;
			TheCPU1541->HiravBorrowed() = -cycles_1541;
		} else {
			TheCPU->EmulateLine(cycles);
			TheCPU1541->HiravBorrowed() = 0;	// asleep, it owes nothing
			cycle_counter += CYCLES_PER_LINE;
		}
	} else {
		TheCPU->EmulateLine(cycles);
		cycle_counter += CYCLES_PER_LINE;
	}
	return (flags & VIC_VBLANK) != 0;
}

// The VBlank's work that is the machine's: the keyboard and joysticks into
// CIA 1 (poll_input), and the TOD clocks.
void C64::HiravVBlank()
{
	TheCIA1->Joystick1 = hirav_joystick[0];
	TheCIA1->Joystick2 = hirav_joystick[1];
	TheDisplay->PollKeyboard(TheCIA1->KeyMatrix, TheCIA1->RevMatrix, &joykey);
	TheCIA1->Joystick2 &= joykey;		// the keypad's joystick is port 2's (upstream: unless Num Lock)
	TheCIA1->CountTOD();
	TheCIA2->CountTOD();
}

// A .prg straight into memory, BASIC's pointers set as LOAD would (upstream's
// DMALoad, from the frontend's bytes rather than a file).
static uint16_t dma_load(uint8_t * RAM, const uint8_t * data, uint32_t size)
{
	uint16_t load_addr = data[0] | (data[1] << 8);
	uint32_t n = size - 2;
	if (n > C64_RAM_SIZE - load_addr) {
		n = C64_RAM_SIZE - load_addr;
	}
	memcpy(RAM + load_addr, data + 2, n);
	uint16_t end_addr = load_addr + n;

	RAM[0x90] = 0x40;						// STATUS = end of file
	RAM[0xba] = 8;							// FA, current device number
	RAM[0xae] = end_addr & 0xff;			// EAL/EAH, end address of LOAD
	RAM[0xaf] = end_addr >> 8;
	if (load_addr == 0x0801) {
		RAM[0x2d] = end_addr & 0xff;		// VARTAB
		RAM[0x2e] = end_addr >> 8;
		RAM[0x2f] = RAM[0x31] = RAM[0x2d];	// ARYTAB/STREND
		RAM[0x30] = RAM[0x32] = RAM[0x2e];
		RAM[0x33] = RAM[0x37];				// FRETOP = MEMSIZ
		RAM[0x34] = RAM[0x38];
		RAM[0x7a] = (load_addr - 1) & 0xff;	// TXTPTR
		RAM[0x7b] = (load_addr - 1) >> 8;
		RAM[0x41] = RAM[0x7a];				// DATPTR
		RAM[0x42] = RAM[0x7b];
	}
	return load_addr;
}

// Upstream's set_keyboard_buffer and write_to_screen.
static void set_keyboard_buffer(uint8_t * RAM, const char * str)
{
	uint16_t keyd = 0x277;
	size_t i = 0;
	while (str[i]) {
		RAM[keyd++] = uint8_t(str[i]);
		++i;
	}
	RAM[0xc6] = uint8_t(i);
}

static void write_to_screen(uint8_t * RAM, const char * str)
{
	uint16_t pnt = RAM[0xd1] | (RAM[0xd2] << 8);
	while (uint8_t c = uint8_t(*str++)) {
		if (c == '@') {
			c = 0x00;
		} else if ((c >= 'a') && (c <= 'z')) {
			c ^= 0x60;
		}
		RAM[pnt++] = c;
	}
}


/*
 *  The frontend's interface (frodo_api.h)
 */

extern "C" {

int frodo_init(const uint8_t * basic, const uint8_t * kernal, const uint8_t * chars, const uint8_t * drive,
               const char * drive8, const char * cart, void (*log)(const char *))
{
	s_log = log;
	if (drive) {
		ThePrefs.Emul1541Proc = true;
	}
	if (drive8) {
		ThePrefs.DrivePath[0] = drive8;
	}
	if (cart) {
		ThePrefs.CartridgePath = cart;
	}
	TheC64 = new C64;
	TheC64->HiravLoadROMs(basic, kernal, chars, drive);
	TheC64->Reset(false);
	return (cart && !s_cart_fitted) ? 1 : 0;
}

int frodo_line(void)
{
	return TheC64->HiravLine() ? 1 : 0;
}

void frodo_vblank(void)
{
	TheC64->HiravVBlank();
}

const uint8_t * frodo_bitmap(void)
{
	return TheC64->TheDisplay->BitmapBase();
}

void frodo_audio(int16_t * buf, int n)
{
	TheC64->TheSID->HiravRender(buf, n);
}

void frodo_key(unsigned usage, int down)
{
	TheC64->TheDisplay->Key(usage, down != 0);
}

void frodo_release_keys(void)
{
	TheC64->TheDisplay->ReleaseAll();
}

void frodo_joystick(int port, uint8_t bits)
{
	TheC64->hirav_joystick[port & 1] = ~bits;		// bits: FRODO_JOY_*, active high
}

void frodo_reset(void)
{
	TheC64->Reset(true);
}

void frodo_restore(void)
{
	TheC64->NMI();
}

int frodo_ready(void)
{
	static const uint8_t ready[6] = { 0x12, 0x05, 0x01, 0x04, 0x19, 0x2e };	// READY. in screen codes
	const uint8_t * RAM = TheC64->RAM;
	if (RAM[0xc6] != 0 || RAM[0xcc] != 0) {
		return 0;
	}
	for (unsigned a = 0x0400; a + sizeof(ready) <= 0x07e8; a += 40) {
		if (memcmp(RAM + a, ready, sizeof(ready)) == 0) {
			return 1;
		}
	}
	return 0;
}

int frodo_load_prg(const uint8_t * data, uint32_t size)
{
	if (size < 3) {
		return -1;
	}
	const uint16_t at = dma_load(TheC64->RAM, data, size);
	if (at != 0x0801) {
		return at;
	}
	set_keyboard_buffer(TheC64->RAM, "RUN\x0d");
	return 0x0801;
}

void frodo_load_drive8(void)
{
	write_to_screen(TheC64->RAM, "load\"*\",8,1");
	set_keyboard_buffer(TheC64->RAM, "\x0dRUN\x0d");
}

const uint32_t * frodo_palette(void)
{
	// Upstream's Pepto palette (Display.cpp, palette_pepto_*), as 0xAABBGGRR.
	static const uint8_t r[16] = {
		0x00, 0xff, 0x86, 0x4c, 0x88, 0x35, 0x20, 0xcf, 0x88, 0x40, 0xcb, 0x34, 0x68, 0x8b, 0x68, 0xa1
	};
	static const uint8_t g[16] = {
		0x00, 0xff, 0x19, 0xc1, 0x17, 0xac, 0x07, 0xf2, 0x3e, 0x2a, 0x55, 0x34, 0x68, 0xff, 0x4a, 0xa1
	};
	static const uint8_t b[16] = {
		0x00, 0xff, 0x01, 0xe3, 0xbd, 0x0a, 0xc0, 0x2d, 0x00, 0x00, 0x37, 0x34, 0x68, 0x59, 0xff, 0xa1
	};
	static uint32_t pal[16];
	for (unsigned i = 0; i < 16; ++i) {
		pal[i] = 0xff000000u | (uint32_t(b[i]) << 16) | (uint32_t(g[i]) << 8) | r[i];
	}
	return pal;
}

}  // extern "C"
