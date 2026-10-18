// Prefs.h -- Frodo's preferences, as the core reads them (Hira-V: replaces
// Frodo's Prefs.h, which also loads, saves and edits them with std::filesystem,
// std::map and a GTK editor). The fields are upstream's, less the ones only
// its frontend used; FrodoC64/hirav/glue.cpp sets them.
#ifndef PREFS_H
#define PREFS_H

#include <string>

// SID types
enum {
	SIDTYPE_NONE,			// SID emulation off
	SIDTYPE_DIGITAL_6581,	// Digital SID emulation (6581)
	SIDTYPE_DIGITAL_8580,	// Digital SID emulation (8580)
	SIDTYPE_SIDCARD			// SID card
};

// RAM expansion types
enum {
	REU_NONE,		// No REU
	REU_128K,		// 128K REU
	REU_256K,		// 256K REU
	REU_512K,		// 512K REU
	REU_GEORAM		// 512K GeoRAM
};

// Color palettes
enum {
	PALETTE_PEPTO,
	PALETTE_COLODORE
};

class ROMPaths;

class Prefs {
public:
	Prefs();

	int NormalCycles;			// Available CPU cycles in normal raster lines
	int BadLineCycles;			// Available CPU cycles in Bad Lines
	int CIACycles;				// CIA timer ticks per raster line
	int FloppyCycles;			// Available 1541 CPU cycles per line

	std::string DrivePath[4];	// Path for drive 8..11
	std::string TapePath;		// Path for drive 1

	int SIDType;				// SID emulation type
	int REUType;				// Type of RAM expansion
	int Palette;				// Color palette to use
	int TestMaxFrames;			// Maximum number of frames to run in test-bench mode

	bool SpriteCollisions;		// Sprite collision detection is on
	bool LimitSpeed;			// Limit speed to 100%
	bool FastReset;				// Skip RAM test on reset
	bool CIAIRQHack;			// Write to CIA ICR clears IRQ
	bool MapSlash;				// Map '/' in C64 filenames
	bool Emul1541Proc;			// Enable processor-level 1541 emulation
	bool ShowLEDs;				// Show status bar
	bool AutoStart;				// Auto-start from drive 8 after reset
	bool TestBench;				// Enable features for automatic regression tests

	std::string LoadProgram;	// BASIC program file to load in conjunction with AutoStart
	std::string CartridgePath;	// Path for cartridge image file
};

// These are the active preferences. Hira-V: a reference to a heap object
// (hirav/glue.cpp), where upstream has an object: a global with a destructor
// needs .fini_array, which a Hira-V program has no use for (user/dyn.ld
// places only .init_array; a program ends by exit) and hvlink refuses.
extern Prefs & ThePrefs;

#endif // ndef PREFS_H
