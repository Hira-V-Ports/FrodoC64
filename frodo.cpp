// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// frodo -- FrodoC64.app: Christian Bauer's Frodo (Frodo Lite, the line-based core),
// a PAL Commodore 64 with a 1541, in a window.
//
//   FrodoC64                  BASIC's READY prompt
//   FrodoC64 GAME.prg         the program loaded once BASIC is up, and RUN if it is BASIC
//   FrodoC64 GAME.d64         the disk in drive 8: LOAD"*",8,1 and RUN typed
//   FrodoC64 GAME.crt         the cartridge in the expansion port, from power-on
//   launch FrodoC64 GAME.d64  (the terminal: a word that is a program runs it)
//   ... --1x .. --4x           the picture 1 to 4 times as big (2x if not given),
//                                cut to what the screen holds
//   ... --no-border            the VIC's 320 x 200 screen alone, its border cropped
//
// THE CORE is Frodo 4's (FrodoC64/frodo/, FrodoC64/README.hira-v.md), the
// machine around it hirav/glue.cpp, and the C library it calls hirav/compat.cpp;
// this file is the frontend, reaching the machine through hirav/frodo_api.h. A
// program or disk is the path given (the shell makes a relative one absolute),
// or a bare name in each `prg` folder of the settings in turn. Disk images and
// archives (.d64 .g64 .x64 .t64 .lnx) go in drive 8, a .crt in the expansion
// port (the C64 then starts from it, as a real one does: nothing is typed);
// anything else is a .prg.
//
// THE ROMS. A C64 needs its BASIC, KERNAL and character ROMs, and Commodore's
// are not free to give away: put them in a `roms` folder (C64.app's, shared;
// hirav/roms.h lists the names, as ChipsC64's does). With the 1541's ROM there too
// (1541, 1541.rom, dos1541.bin), the drive is emulated down to its processor;
// without it, at the DOS level -- which patches Commodore's KERNAL to reach it,
// so a disk wants Commodore's KERNAL. The MEGA65 project's free Open ROMs boot
// BASIC, and run programs, but not disks.
//
// THE SETTINGS, /local/disks/sys/config/FrodoC64/app.cfg over app.base.cfg (ucfg):
//
//   roms = /local/disks/sys/data/roms/c64/   where the ROMs are; one line a folder, in order
//                                            unset: roms/c64/ in each data folder (SYS_DIR)
//   prg = /local/disks/sys/data/assets/c64/  where a bare program or disk name is looked for; likewise
//                                            unset: assets/c64/ in each data folder (SYS_DIR)
//   keyboard = characters                    how the PC's keys type: characters (what a key types is what
//                                            the C64 gets) or positions (the C64's key where the PC's is)
//
// THE CLOCK. Frodo Lite runs a raster line (63 cycles, PAL) at a time. Each
// display frame (60 Hz) runs its share of the PAL C64's 985248 cycles a second
// (an accumulator: 260 or 261 lines), so the machine keeps its own speed; and
// takes 800 samples of the SID, what the Audio Service plays in a display frame
// -- Frodo's SID renders against time, not cycles, so the two cannot drift. The
// window asks for WM_EV_FRAME, one a display frame: the display is the clock,
// as in QuickNES.app and C64.app.
//
// THE PICTURE. The VIC draws a frame of colour numbers, 384 x 272, borders and
// all, 50 times a second; at each VBlank it is copied into a window buffer the
// window manager has given back, and presented -- about one display frame in
// six shows a picture twice, as a 50 Hz machine on a 60 Hz screen must. The
// window is WM_INDEXED8, its palette Frodo's 16 (Pepto's) colours, fixed.
//
// THE KEYBOARD is the C64s' own (apps/common/c64keyboard.hpp, Chips C64's too): by characters
// (the setting's default: Shift+' types ", the C64's Shift+2) or by positions (Frodo's own way:
// Shift+2 types "). Return, Space, Backspace (DEL; Shift: INST), Insert, Delete and the arrows
// (the cursor keys) either way: the C64's matrix keys, into Frodo's (frodo_matrix).
//
// THE C64'S OWN KEYS AND ITS JOYSTICKS are game controls (lib/libu/upadmap.hpp; docs/Gamepads.md
// "The C64s"): RUN/STOP, RESTORE, C=, CTRL, F1..F8, CLR/HOME, the pound, the arrows <- and ^, and
// both joysticks, each bound to keys and/or a game controller's controls, in
// /local/disks/sys/config/FrodoC64/controls.cfg over controls.base.cfg (Esc, Page Up, the Alts, Tab and Left Ctrl, F1..F8,
// Home, End, `, Page Down; joystick 2 on the keypad). Ctrl+F2 opens the system's dialog for them.
// A key bound to one is the function's, not typed. And the app's own:
//
//   F12            reset                    Pause          pause
//
// Every 10 s it says what a display frame's emulation took; on closing, what
// it measured.
#include "libu.hpp"
#include "audiostream.hpp"         // the sound: a planar stream (u::audio::Stream, docs/Audio-Graph.md §9)
#include "picture.hpp"
#include "ucfg.hpp"
#include "hirav/frodo_api.h"
#include "hirav/roms.h"
#include "ui/fit.hpp"
#include "c64keyboard.hpp"                 // apps/common: the C64s' keyboard and controls
#include "upadmap.hpp"                     // the game controls (lib/libu)

using namespace u;

HIRAV_STACK(65536);
// The machine (its memories, the 1541's, a disk image held whole: 350 KiB at
// most), the core's objects, a program and the ROM files while they are read.
HIRAV_HEAP(8388608);

extern "C" char __image_start[];          // user/dyn.ld: where the loader put this image
extern void (*hirav_compat_log)(const char*);   // hirav/compat.cpp: the core's messages
namespace {

using i16 = int16_t;

constexpr u32 kW = FRODO_W, kH = FRODO_H;
constexpr u32 kBuffers = 4;                // on screen, taken, waiting, and one drawn: one always free
constexpr u32 kLead = 3;                  // frames of sound ahead of the mixer, put there at open
constexpr u32 kLow = 1, kHigh = 5;        // the guard: past these, a frame more or less
constexpr u32 kCatchUpMax = 4;            // display frames run at one wake, at most
constexpr u32 kRing = 4096;               // samples (mono): over 5 frames
constexpr u32 kPath = 256;
constexpr u8  kBlack = 0;
constexpr u32 kCyclesPerSecond = 985248;  // PAL
constexpr u32 kCyclesPerLine = 63;
constexpr u32 kBootFrames = 600;          // display frames to wait for READY, at most
constexpr u32 kReportFrames = 600;        // the periodic line: every 10 s

constinit u::audio::Stream g_snd;   // the sound: mono, 16-bit, a planar stream
u32       g_per = 0;
i16       g_samples[2048];

// The window.
i32  g_win = -1;
u8*  g_canvas = nullptr;
u32  g_stride = 0;
u32  g_px = 0, g_py = 0, g_pw = kW, g_ph = kH;  // the part of the picture shown (--no-border: the screen)
u32  g_cw = kW, g_ch = kH;
usys::uaddr_t g_canvas_id = 0;             // the canvas view's texture: what a present names
picture::Window g_pic;                      // the window: the picture's view and its size
i32  g_ox = 0, g_oy = 0;
u32  g_clear = 0;
i32  g_shown = -1;
u32  g_queue[kBuffers] = {};
u32  g_queued = 0;

// State.
bool g_paused = false;
bool g_quit = false;
c64kbd::Keyboard g_kbd;                     // the PC's keys as the C64's
upadmap::Input*  g_controls = nullptr;      // the C64's own keys and its joysticks (game controls)
upadmap::Edges   g_edges;
u64  g_cycles = 0;                         // the accumulator: cycles owed to the machine
u8*  g_prg = nullptr;                      // a program to load once BASIC is up
u32  g_prg_size = 0;
bool g_disk = false;                       // ...or the disk in drive 8 to load
u32  g_boot = 0;

// Measured.
u32 g_frames = 0, g_pictures = 0, g_drops = 0, g_extra = 0, g_skipped = 0, g_late = 0;
u64 g_emu_us = 0, g_span_us = 0;
u32 g_emu_max = 0, g_span_late = 0;

void say(const char* s) { Line().s("frodo: ").s(s).out(); }

// ---------------------------------------------------------------------------
//  The picture
// ---------------------------------------------------------------------------
void layout() {
    g_ox = (i32(g_cw) - i32(g_pw)) / 2;
    g_oy = (i32(g_ch) - i32(g_ph)) / 2;
    if (g_ox > 0) g_ox &= ~3;
    g_clear = (1u << kBuffers) - 1u;
}

bool busy(u32 b) {
    if (i32(b) == g_shown) return true;
    for (u32 i = 0; i < g_queued; ++i) if (g_queue[i] == b) return true;
    return false;
}

u32 free_buffer() {
    u32 b = 0;
    while (b < kBuffers && busy(b)) ++b;
    return b;
}

void on_shown(u32 b) {
    u32 k = 0;
    while (k < g_queued && g_queue[k] != b) ++k;
    if (k == g_queued) return;
    for (u32 j = k + 1; j < g_queued; ++j) g_queue[j - k - 1] = g_queue[j];
    g_queued -= k + 1;
    g_shown = i32(b);
}

// Presented as the LATEST: it replaces a picture still waiting (never seen: that buffer is
// ours again, the picture counted dropped), so a frame late or a burst of them shows the
// newest picture, not one older -- the least latency.
i32 present_latest(u32 b) {
    const i32 dropped = wm_present(g_win, b | usys::WM_PRESENT_LATEST, g_canvas_id);
    if (dropped <= 0) return dropped;
    u32 k = 0;
    for (u32 j = 0; j < g_queued; ++j)
        if (!(u32(dropped) & (1u << g_queue[j]))) g_queue[k++] = g_queue[j];
    g_drops += g_queued - k;
    g_queued = k;
    return 0;
}

void present(u32 b) {
    if (present_latest(b) < 0) { ++g_drops; return; }
    g_queue[g_queued++] = b;
}

// The VIC's frame, whole (VBlank), into a free buffer and presented.
void picture() {
    ++g_pictures;
    const u32 b = free_buffer();
    if (b == kBuffers) { ++g_drops; return; }
    u8* base = g_canvas + b * g_stride * g_ch;
    if (g_clear >> b & 1u) { memset(base, kBlack, g_stride * g_ch); g_clear &= ~(1u << b); }
    const u32 sx = g_ox < 0 ? u32(-g_ox) : 0u, sy = g_oy < 0 ? u32(-g_oy) : 0u;
    const u32 dx = g_ox > 0 ? u32(g_ox) : 0u, dy = g_oy > 0 ? u32(g_oy) : 0u;
    const u32 w = g_pw - sx < g_cw - dx ? g_pw - sx : g_cw - dx;
    const u32 h = g_ph - sy < g_ch - dy ? g_ph - sy : g_ch - dy;
    const u8* src = frodo_bitmap() + (g_py + sy) * kW + g_px + sx;
    u8* dst = base + dy * g_stride + dx;
    for (u32 y = 0; y < h; ++y, src += kW, dst += g_stride) memcpy(dst, src, w);
    present(b);
}

// ---------------------------------------------------------------------------
//  The sound
// ---------------------------------------------------------------------------
void sound_out(u32 n, const i16* from) {
    usys::AudioRing& h = g_snd.header();
    const u32 room = audio_space(&h, kRing);
    if (n > room) n = room;
    const u32 w = h.write;
    int16_t* const plane = g_snd.s16(0);
    for (u32 i = 0; i < n; ++i) plane[(w + i) % kRing] = from ? from[i] : i16(0);
    __atomic_store_n(&h.write, w + n, __ATOMIC_RELEASE);
}

// ---------------------------------------------------------------------------
//  One display frame
// ---------------------------------------------------------------------------
void controls_frame();                     // (Keys, below)

void run_frame() {
    const Clock t0 = clock();
    // The program, or the disk's LOAD, once BASIC is up.
    if ((g_prg || g_disk) && (frodo_ready() || g_boot >= kBootFrames)) {
        if (g_prg) {
            const int at = frodo_load_prg(g_prg, g_prg_size);
            if (at == 0x0801) Line().s("frodo: loaded at $0801, RUN").out();
            else Line().s("frodo: loaded at $").x(u32(at)).s(": SYS ").d(at).s(" to start it").out();
            free(g_prg); g_prg = nullptr;
        } else {
            frodo_load_drive8();
            say("LOAD\"*\",8,1 and RUN typed");
            g_disk = false;
        }
    }
    ++g_boot;
    controls_frame();                              // the C64's keys pressed and let go, the joysticks
    for (g_cycles += kCyclesPerSecond; g_cycles >= 60 * kCyclesPerLine; g_cycles -= 60 * kCyclesPerLine) {
        if (frodo_line()) {
            frodo_vblank();
            picture();
        }
    }
    frodo_audio(g_samples, int(g_per));
    sound_out(g_per, g_samples);
    ++g_frames;
    const u32 e = us_between(t0, clock());
    g_emu_us += e; g_span_us += e;
    if (e > g_emu_max) g_emu_max = e;
    if (g_frames % kReportFrames == 0) {
        Line().s("frodo: ").d(g_frames).s(" frames: emulation ").d(u32(g_span_us / kReportFrames))
              .s(" us a frame of 16667, ").d(g_late - g_span_late).s(" display frames missed").out();
        g_span_us = 0; g_span_late = g_late;
    }
}

// ---------------------------------------------------------------------------
//  Keys
// ---------------------------------------------------------------------------
void matrix(int m, bool down) { frodo_matrix(unsigned(m), down ? 1 : 0); }

// Once a frame: each function pressed or let go -- a C64 key held while it is, RESTORE the NMI
// -- and each joystick as its functions are held.
void controls_frame() {
    if (!g_controls) return;
    g_controls->poll();
    g_edges.each(*g_controls, 0, [](u32 f, bool down) {
        const c64kbd::Function& fn = c64kbd::kFunctions[f];
        if (fn.m == c64kbd::kRestore) { if (down) frodo_restore(); }
        else if (fn.m >= 0) g_kbd.press(c64kbd::Key{fn.m, fn.shift}, down, matrix);
    });
    u8 j[3] = {};
    for (u32 f = 0; f < c64kbd::kFunctionCount; ++f)
        if (c64kbd::kFunctions[f].port && g_controls->down(0, f)) j[c64kbd::kFunctions[f].port] |= c64kbd::kFunctions[f].joy;
    g_controls->end_frame();
    frodo_joystick(0, j[1]);                          // (c64kbd's JOY_* are FRODO_JOY_*)
    frodo_joystick(1, j[2]);
}

void release_all() {
    g_kbd.release_all(matrix);
    frodo_release_keys();
    if (g_controls) g_controls->all_up();
    g_edges.release(0, [](u32, bool) {});
}

void key(const usys::WmEvent& e) {
    if (g_pic.key(e)) return;                         // Ctrl+F11 / Ctrl+F12: the next whole size (picture.hpp)
    if (upadmap::dialog_key(e)) {                     // Ctrl+F2: the game controls' dialog
        if (g_controls && g_controls->open_dialog("Frodo C64", nullptr, 0) <= 0) say("the controls dialog would not start");
        return;
    }
    if (g_controls) g_controls->key(e);
    const bool down = e.y & usys::KEY_PRESSED;
    if (down && (e.y & usys::KEY_REPEAT)) return;      // the C64 repeats keys itself
    if (down) {
        if (e.x == usys::KEY_PAUSE) {
            g_paused = !g_paused;
            say(g_paused ? "paused" : "running");
            return;
        }
        if (e.x == usys::KEY_F12) { frodo_reset(); say("reset"); return; }
    }
    const u8 code = u8(usys::key_usage(e.a));
    if (down && g_controls && g_controls->key_bound(0, code)) return;   // a function's key (controls_frame)
    g_kbd.key(code, down ? e.b : 0, (e.y & usys::MOD_SHIFT) != 0, down, matrix);
}

u32  g_due = 0;
bool g_ticked = false;
u16  g_fc = 0;
void tick(u16 fc) {
    g_due += g_ticked ? u16(fc - g_fc) : 1u;
    g_fc = fc; g_ticked = true;
}

void events(bool block) {
    usys::WmEvent ev[16];
    for (u32 flags = block ? usys::WM_WAIT_BLOCK : 0u;; flags = 0) {
        const i32 n = g_pic.wait(ev, 16, flags);   // (less the toolkit's: picture.hpp)
        if (n <= 0) return;
        for (i32 i = 0; i < n; ++i) {
            const usys::WmEvent& e = ev[i];
            switch (e.type) {
            case usys::WM_EV_KEY:   key(e); break;
            case usys::WM_EV_SHOWN: on_shown(u32(e.x)); break;
            case usys::WM_EV_FRAME: tick(u16(e.x)); break;
            case usys::WM_EV_RESIZED: g_pic.resized(e); break;
            case usys::WM_EV_CLOSE: g_quit = true; break;
            case usys::WM_EV_FOCUS: if (!e.a) release_all(); break;
            case usys::WM_EV_LOST:  release_all(); break;
            }
        }
        if (n < 16) return;
    }
}

// ---------------------------------------------------------------------------
//  Files
// ---------------------------------------------------------------------------
u8* slurp(const char* path, u32* size) {
    const i32 fd = open(ustr(path), usys::OPEN_RDONLY);
    if (fd < 0) return nullptr;
    const i64 n = lseek(fd, 0, usys::WHENCE_END);
    u8* data = nullptr;
    if (n > 0 && n < (1 << 20) && lseek(fd, 0, usys::WHENCE_SET) == 0) {
        data = static_cast<u8*>(malloc(u32(n)));
        if (data && read(fd, data, u32(n)) != i32(n)) { free(data); data = nullptr; }
    }
    close(fd);
    *size = data ? u32(n) : 0u;
    return data;
}

bool exists(const char* path) { usys::Stat st{}; return stat(ustr(path), &st) == 0; }
bool has_slash(const char* s) { for (; *s; ++s) if (*s == '/') return true; return false; }
bool ends_with(const char* s, const char* t) {
    const u32 n = u::strlen(s), m = u::strlen(t);
    if (m > n) return false;
    for (u32 i = 0; i < m; ++i) {
        char a = s[n - m + i];
        if (a >= 'A' && a <= 'Z') a = char(a - 'A' + 'a');
        if (a != t[i]) return false;
    }
    return true;
}
bool is_disk(const char* s) {
    for (const char* e : { ".d64", ".g64", ".x64", ".t64", ".lnx" }) if (ends_with(s, e)) return true;
    return false;
}
bool is_cart(const char* s) { return ends_with(s, ".crt"); }
void cat(char* d, u32 cap, const char* a, const char* b = "", const char* c = "") {
    u32 n = 0;
    for (const char* s : { a, b, c }) while (*s && n + 1 < cap) d[n++] = *s++;
    d[n] = 0;
}
void join(char* d, u32 cap, const char* dir, const char* name, const char* ext = "") {
    const u32 n = u::strlen(dir);
    cat(d, cap, dir, n && dir[n - 1] == '/' ? "" : "/", name);
    cat(d + u::strlen(d), cap - u::strlen(d), ext);
}

ucfg::Cfg g_config;                         // config/FrodoC64/app[.base].cfg

u8* load_rom(const char* const* names, u32 size, const char* what, bool needed) {
    u8* found = nullptr;
    ucfg::each_folder(g_config, "roms", usys::DIR_DATA, "roms/c64/", [&](const char* dir) {
        for (const char* const* n = names; *n && !found; ++n) {
            char path[kPath];
            join(path, kPath, dir, *n);
            u32 got = 0;
            u8* d = slurp(path, &got);
            if (d && got == size) found = d;
            else free(d);
        }
    });
    if (!found && needed) Line().s("frodo: no ").s(what).s(" ROM (").d(size).s(" bytes) in the settings' roms folders").out();
    return found;
}

// What `arg` names: a path as given, or a bare name (NAME, NAME.prg, or NAME
// with a disk image's or a cartridge's extension) in each `prg` folder of the
// settings in turn.
// Its path into `path`; false if there is nothing there.
bool find(const char* arg, char* path) {
    if (has_slash(arg)) { cat(path, kPath, arg); return exists(path); }
    bool found = false;
    ucfg::each_folder(g_config, "prg", usys::DIR_DATA, "assets/c64/", [&](const char* dir) {
        if (found) return;
        for (const char* ext : { "", ".prg", ".d64", ".t64", ".g64", ".crt" }) {
            join(path, kPath, dir, arg, ext);
            if (exists(path)) { found = true; return; }
        }
    });
    if (!found) { cat(path, kPath, arg); found = exists(path); }
    return found;
}

// ---------------------------------------------------------------------------
//  Setting up
// ---------------------------------------------------------------------------
bool open_window(const char* title, const ucfg::State& state, const Args& args) {
    usys::WmCreate req{};
    // The picture: the machine's own size (--no-border: its screen alone), a canvas view the window
    // manager draws at the window's size (apps/common/picture.hpp).
    if (picture::no_border(args)) { g_px = 32; g_py = 35; g_pw = 320; g_ph = 200; }
    req.bg = 0xFF000000u;                                           // the filler: the bars while it is resized
    req.flags = usys::WM_FRAME_EVENTS;
    if (!picture::no_border(args)) g_pic.crop(16, 19, 352, 232);        // what a TV shows: the screen (32, 35) and 16 px of border round it
    if (!g_pic.open(req, g_pw, g_ph, state, args, "frodo")) return false;
    g_win = g_pic.win;
    usys::WmCanvas cq{};
    cq.w = g_pw; cq.h = g_ph; cq.flags = usys::WM_INDEXED8; cq.buffers = kBuffers;
    if (!g_pic.canvas(cq, "frodo")) return false;
    g_canvas = reinterpret_cast<u8*>(uintptr_t(cq.canvas));
    g_canvas_id = cq.canvas;
    g_stride = cq.stride;
    g_cw = g_pw; g_ch = g_ph;
    layout();
    u32* pal = reinterpret_cast<u32*>(uintptr_t(cq.palette));
    const u32* vic = frodo_palette();
    for (u32 i = 0; i < 256; ++i) pal[i] = i < 16 ? vic[i] : 0xFF000000u;
    g_pic.title(title);                    // shaped in the theme's UI font (ui.lib)
    memset(g_canvas, kBlack, g_stride * g_ch);
    g_clear &= ~1u;
    present(0);
    wm_present(g_win);                                              // and the window
    return true;
}

bool open_sound() {
    u::audio::Stream::Config sc;
    sc.channels = 1; sc.sample = u::audio::Sample::S16; sc.samples = kRing;
    const i32 e = g_snd.open(sc);
    g_per = g_snd.per_frame();
    if (e < 0) { Line().s("frodo: no sound: ").d(e).out(); return false; }
    if (g_per != 800) Line().s("frodo: the mixer takes ").d(g_per).s(" samples a frame, not 800").out();
    if (g_per > sizeof g_samples / sizeof g_samples[0]) g_per = sizeof g_samples / sizeof g_samples[0];
    return true;
}

void report(u32 underruns) {
    const u32 frames = g_frames ? g_frames : 1u;
    Line().s("frodo: ").d(g_frames).s(" display frames, ").d(g_pictures).s(" pictures, ").d(g_drops)
          .s(" dropped, ").d(underruns).s(" audio underruns").out();
    Line().s("frodo: pacing: ").d(g_extra).s(" frames added, ").d(g_skipped).s(" let go (the ring's guard), ")
          .d(g_late).s(" display frames missed").out();
    Line().s("frodo: emulation ").d(u32(g_emu_us / frames)).s(" us a display frame (max ").d(g_emu_max).s(")").out();
}

}  // namespace

int umain(const Args& args) {
    hirav_compat_log = say;
    g_config = ucfg::load_cfg(args);
    ucfg::State* state = new ucfg::State(args);

    static const char* const drive_names[] = { "1541", "1541.rom", "1541.bin", "dos1541", "dos1541.bin", nullptr };
    u8* basic = load_rom(c64h_basic_names, 0x2000, "BASIC", true);
    u8* kernal = load_rom(c64h_kernal_names, 0x2000, "KERNAL", true);
    u8* chars = load_rom(c64h_chargen_names, 0x1000, "character", true);
    u8* drive = load_rom(drive_names, 0x4000, "1541", false);
    if (!basic || !kernal || !chars) return 1;

    static char path[kPath];
    char arg[kPath] = {};
    if (const u32 i = picture::plain(args)) args[i].copy_to(arg, kPath - 1);
    const char* drive8 = nullptr;
    const char* cart = nullptr;
    if (arg[0]) {
        if (!find(arg, path)) { Line().s("frodo: no such program or disk: ").s(arg).out(); return 1; }
        if (is_cart(path)) {
            cart = path;
            Line().s("frodo: ").s(path).s(" in the expansion port").out();
        } else if (is_disk(path)) {
            drive8 = path;
            g_disk = true;
            Line().s("frodo: ").s(path).s(" in drive 8, loaded once BASIC is up").out();
        } else {
            g_prg = slurp(path, &g_prg_size);
            if (!g_prg || g_prg_size < 3) { Line().s("frodo: cannot read ").s(path).out(); return 1; }
            Line().s("frodo: ").s(path).s(" (").d(g_prg_size).s(" bytes), loaded once BASIC is up").out();
        }
    }
    Line().s("frodo: 1541 ").s(drive ? "emulated to its processor (1541 ROM found)" : "emulated at the DOS level").out();

    const int bad_cart = frodo_init(basic, kernal, chars, drive, drive8, cart, say);
    {
        // The keyboard's way, and the game controls: controls.cfg beside the settings, over its base.
        char mode[16] = {};
        if (g_config.get("keyboard", mode, sizeof mode) && ustr(mode) == ustr("positions")) g_kbd.mode = c64kbd::Keyboard::Positions;
        static char cpath[kPath];
        static const char* names[c64kbd::kFunctionCount];
        for (u32 f = 0; f < c64kbd::kFunctionCount; ++f) names[f] = c64kbd::kFunctions[f].name;
        if (!u::dir_path(usys::DIR_CONFIG, usys::DIR_APP | usys::DIR_WRITE, "controls.cfg", cpath, kPath)) cpath[0] = 0;
        g_controls = new upadmap::Input();
        g_controls->begin(cpath, names, c64kbd::kFunctionCount, 1);
        if (!g_controls->load()) Line().s("frodo: controls: neither ").s(cpath).s(" nor its .base.cfg").out();
        Line().s("frodo: keyboard by ").s(g_kbd.mode == c64kbd::Keyboard::Positions ? "positions" : "characters").out();
    }
    free(basic); free(kernal); free(chars); free(drive);    // the machine keeps its own copies
    if (bad_cart) return 1;                                 // why: the machine said
    Line().s("frodo: image at ").x(u32(uintptr_t(__image_start))).out();

    // "Frodo C64 - gorf" for gorf.crt (the file's name, without folder or
    // extension); just "Frodo C64" at BASIC's prompt.
    char title[usys::kTitleMax] = "Frodo C64";
    if (arg[0]) {
        const char* name = path;
        for (const char* s = path; *s; ++s) if (*s == '/') name = s + 1;
        u32 end = u::strlen(name);
        for (u32 i = end; i-- > 0;) if (name[i] == '.') { end = i; break; }
        u32 n = u::strlen(title);
        if (end) for (const char* s = " - "; *s && n + 1 < sizeof title; ++s) title[n++] = *s;
        for (u32 i = 0; i < end && n + 1 < sizeof title; ++i) title[n++] = name[i];
        title[n] = 0;
    }
    if (!open_window(title, *state, args)) return 1;
    if (!open_sound()) { wm_destroy(g_win); return 1; }

    usys::AudioRing& h = g_snd.header();
    sound_out(kLead * g_per, nullptr);
    while (!g_quit) {
        events(true);
        if (g_due > kCatchUpMax) { g_late += g_due - kCatchUpMax; g_due = kCatchUpMax; }
        audio_space(&h, kRing);
        const u32 ahead = h.write - __atomic_load_n(&h.read, __ATOMIC_ACQUIRE);
        if (g_due && ahead > kHigh * g_per) { --g_due; ++g_skipped; }
        else if (ahead < kLow * g_per) { ++g_due; ++g_extra; }
        for (; g_due && !g_quit; --g_due) {
            if (g_paused) { sound_out(g_per, nullptr); continue; }
            run_frame();
        }
    }

    const u32 underruns = g_snd.header().underruns;
    g_snd.close();
    g_pic.save(*state);                               // where it was and how big, for next time
    report(underruns);
    wm_destroy(g_win);
    return 0;
}
