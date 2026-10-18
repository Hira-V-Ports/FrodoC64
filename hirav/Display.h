// Display.h -- Frodo's display, as the core sees it (Hira-V: replaces Frodo's
// SDL Display.h). The VIC draws a frame of colour numbers into BitmapBase(),
// BitmapXMod() bytes a line; the frontend (FrodoC64/frodo.cpp) shows it and
// gives the keyboard's state to PollKeyboard.
#ifndef DISPLAY_H
#define DISPLAY_H

#include "Prefs.h"
#include <string>

// Display dimensions
constexpr unsigned DISPLAY_X = 0x180;
constexpr unsigned DISPLAY_Y = 0x110;

class C64;

class Display {
public:
	Display(C64 * c64);

	void NewPrefs(const Prefs *) { }
	void Update() { }
	void SetLEDs(int l0, int l1, int l2, int l3);
	void ShowNotification(std::string s);
	uint8_t * BitmapBase() { return bitmap; }
	int BitmapXMod() { return DISPLAY_X; }
	void PollKeyboard(uint8_t * key_matrix, uint8_t * rev_matrix, uint8_t * joystick);

	// Hira-V: the frontend's side. Key(code, down): a Set-2 code (hid_input.hpp
	// KeyEvent, the extended page in bit 8) pressed or let go, mapped by
	// position to the C64's keyboard as Frodo maps SDL's scancodes.
	void Key(unsigned set2, bool down);
	void ReleaseAll();
	int led[4] = {};						// The drive LEDs as last set

	alignas(4) uint8_t bitmap[DISPLAY_X * DISPLAY_Y];	// What the VIC draws into

private:
	C64 * the_c64;
	uint8_t key_matrix_[8];					// The C64's keyboard matrix, active low
	uint8_t rev_matrix_[8];
	uint8_t joystick_;						// The numeric keypad's joystick
};

#endif // ndef DISPLAY_H
