# Frodo C64 on Hira-V

`FrodoC64.app`: a PAL Commodore 64 with a 1541, from Christian Bauer's
[Frodo 4](https://github.com/cebix/frodo4). It uses Frodo Lite, the line-based
core, with a Hira-V frontend.

```
FrodoC64                   BASIC's READY prompt
FrodoC64 GAME.prg          the program loaded once BASIC is up, and RUN if it is BASIC
FrodoC64 GAME.d64          the disk in drive 8: LOAD"*",8,1 and RUN typed
FrodoC64 GAME.crt          the cartridge in the expansion port, from power-on
launch FrodoC64 GAME.d64
```

**Status.** Built for every machine (`DYN_APPS` in `software/Makefile`), and tested
working on the Tang and the Blackhole (2026-10-26).
- **The Tang** (A25, RV32): it boots, runs programs and cartridges, and draws
  and plays correctly, in the emulator and in the host reference. A display
  frame's emulation takes **1.1 ms of its 16.7** (6.5% of the A25's
  instructions) running a raster-bar demo with sound. That's about an eighth of
  ChipsC64.app's cost after all its optimisation (`software/ports/ChipsC64/docs/ChipsC64_Porting.md`): Frodo
  Lite runs a raster line at a time, where chips ticks every chip on every
  cycle. Works on the board (2026-10-26); the figures are the emulator's.
- **The Blackhole** (X280, RV64): boots the free Open ROMs to READY and runs a
  typed program (2026-10-23, `hw_platform/blackhole/docs/Porting.md` §14).
- **Disks are untested.** They need Commodore's ROMs (see
  [The ROMs](#the-roms)); a set was staged on 2026-10-18
  (`software/ports/FrodoC64/docs/FrodoC64_Porting.md`), but no disk has been run yet.

What the port taught is in `software/ports/FrodoC64/docs/FrodoC64_Porting.md`.

## Where it came from

| | |
|---|---|
| Upstream | <https://github.com/cebix/frodo4> |
| Commit | `59f096d08ff483dd1826bdb4e36d9ff26a384e90` (2026-02-15) |
| Taken | from `src/`: the Frodo Lite core (`CPUC64`, `CPU1541`, `VIC`, `SID`, `CIA`, `VIA`, `IEC`, `1541d64`, `1541gcr`, `1541t64`, `Cartridge`, `REU`, `Tape`, and their headers, `CPU_emulline.h`, `SID_wave_tables.h`), `C64.h`, `sysdeps.h`, `debug.h`, `Version.h`, `COPYING` |
| License | GPL-2.0-or-later (`frodo/COPYING`), so `FrodoC64.app` as a whole is GPLv2 |

Not taken:

- **The ROM headers** (`Basic_ROM.h`, `Kernal_ROM.h`, `Char_ROM.h`,
  `1541_ROM.h`): Commodore's ROMs, compiled in upstream, which this repo never
  commits.
- **Frodo's SDL/GTK frontend** (`main.cpp`, `C64.cpp`, `Display.cpp`,
  `Prefs.cpp` and their headers). `hirav/` replaces them.
- **The cycle-exact Frodo** (`*_SC.cpp`, `CPU_common`, `CPU_emulcycle.h`).
- **`1541fs.cpp`**, a drive mapped to a host folder, and **`SAM.cpp`**, the
  monitor.

### Local changes to `frodo/`

Each is marked `Hira-V:` and switched by `HIRAV`, which the Makefile defines.

1. **No SDL.** `C64.h`'s joystick members, `SID.cpp`'s audio device (the
   frontend takes the samples: `MOS6581::HiravRender`), and the Catweasel SID
   card driver, which is a Linux host's hardware.
2. **No `std::filesystem`.** `IEC`, `1541d64`, `Cartridge` and `Tape` use
   `hirav_fs::is_directory`, `is_regular_file` and `remove`
   (`hirav/hirav_fs.h`) through the same `namespace fs =` line. `IEC` mounts
   no folders.
3. **No `std::regex`.** `1541d64.cpp`'s `next_image_file_name` (the next disk
   of a set) is plain string code that matches the four patterns exactly.
   Checked against the regex version on the host over 312 names, odd ones
   included: identical.
4. **No `std::format`.** Four messages, in `CPUC64`, `CPU1541` and `IEC`.
5. **`VIC.cpp`'s `TextColorTable` on the heap.** It's 512 KiB, and as a
   static array it was 512 KiB of zeros in the image (`software/lib/libu/dyn.ld` places
   `.bss` in it, as ChipsC64.app found too): the image was 835 KB, now 311 KB.
6. **`C64.h` declares the frontend's entry points**: `HiravLine` (one raster
   line), `HiravVBlank` and `HiravLoadROMs`, plus the joystick state.
7. **The cycles the sprites take from the CPU, as a real VIC takes them**
   (`VIC.cpp`'s `el_update_mc`). Upstream charges 2 cycles a sprite on each
   counter step, missing the fetch of row 0 at the Y match and BA going low 3
   cycles before each fetch: 8 sprites cost 16 cycles a line, not 19. A sprite
   multiplexer timed on a real C64 then ran ahead. Double Dragon's title
   switches its sprite pointers (`$D018`) just after the VIC fetches them, and
   that write landed a line early, so each band of the kanji ended in a row
   drawn from the next band's sprites.
8. **`HiravBorrowed()` on both processors** (`CPUC64.h`, `CPU1541.h`), for
   `glue.cpp`'s line. While the 1541's processor is awake, the C64 and the
   drive run an instruction at a time until both have used their line's
   cycles. Upstream drops what each ran past the line's end, so the C64 ran
   about an instruction a line fast whenever the drive woke (any VIA
   interrupt wakes it, even with no disk in use). `glue.cpp` carries it into
   the next line, as `EmulateLine` does when it runs a line by itself. That
   was the rest of Double Dragon's title: the same pointer switch landing a
   line early for a frame or two every second or so.

## The files

| File | What |
|---|---|
| `frodo.cpp` | The app: window, palette, keys, sound, pacing, settings, loading. Freestanding, like every app. |
| `hirav/glue.cpp` | The machine for Hira-V, in place of upstream's `C64.cpp`. The chips built and wired, the ROMs, the ROM patches, reset, one raster line as `main_loop` runs it, the VBlank's work; `Display` (the frame buffer, the keyboard by position) and `Prefs`. Its C interface is `hirav/frodo_api.h`. |
| `hirav/compat.cpp` | The C library the core calls (below). |
| `hirav/sys.cpp` | Hira-V's files for `compat.cpp`, as plain C. Built freestanding, since libu's headers need the freestanding `<cstdlib>`. |
| `hirav/Display.h`, `Prefs.h`, `main.h`, `sysconfig.h`, `hirav_fs.h` | The headers the core includes, in place of upstream's frontend ones. |
| `host/frodohost.cpp` | The core and glue on the host, run as the app runs them: the reference. |

## The C++ library without the library

The core is hosted C++20. The toolchain's newlib, libm and libstdc++ are built
with the default code model, so their code addresses data absolutely, which a
program the loader moves can't have (hvlink refuses it; QuickNES found the same
with libgcc). So the core is built against their **headers** with **neither
linked**:

- **Containers and smart pointers.** `std::string`, `std::vector` and
  `std::unique_ptr` turned out to be header templates, needing only the heap,
  `mem*` and `new`/`delete` (libu has them), a few `std::__throw_*` hooks, and
  `std::basic_string<char>`'s out-of-line members. `compat.cpp` instantiates
  those with `template class std::basic_string<char>;`.
- **Library-only facilities.** `std::format`, `std::regex` and
  `std::filesystem` need the library, so they were changed where used (above).
- **Everything else is in `compat.cpp`:**
  - **stdio.** A `FILE` reads the whole file into the heap at `fopen`, and
    writes it back whole at `fclose` if it changed. Disk images are at most
    350 KiB and are read a byte or a sector at a time. `tmpfile()` lives only
    on the heap.
  - **`snprintf` and `fscanf`**, for the formats the core uses: the Lynx
    reader's `%d`, `%c` and whitespace.
  - **The SID filter design's double math:** `sin`/`cos` by reduction to ±π/4
    and Taylor series, `tan`, `atan2`, `sqrt` as the A25's `fsqrt.d`, and
    complex `abs`, `sqrt`, `*` and `/`. Checked on the host against `long
    double` libm: errors under 6e-15, and `tan` under 5e-12 relative near its
    poles.
  - **`__clzsi2` and `__clzdi2`.** libgcc's versions read `__clz_tab`
    absolutely. (64-bit division, the same trap, is libu's
    `software/lib/libu/div64.cpp`, linked into every program.)

**Globals with destructors need `.fini_array`**, which `software/lib/libu/dyn.ld`
doesn't place, so hvlink refuses the image. `ThePrefs` holds `std::string`s, so
`hirav/Prefs.h` declares it as a reference to a heap object. A Hira-V program
ends by `exit`, so static destructors would never run anyway.

## The ROMs

A C64 needs its BASIC (8 KiB), KERNAL (8 KiB) and character (4 KiB) ROMs.
They're looked for in the settings' `roms` folders: `/net/data/roms/c64/` then
`/local/disks/sys/data/roms/c64/`, the same as ChipsC64.app's (programs and disks in
`/net/data/assets/c64/`, then `/local/disks/sys/data/assets/c64/`), under the names in
`ChipsC64/hirav/roms.h`. The 1541 is emulated in one of two ways:

- **With the 1541's ROM** (16 KiB: `1541`, `1541.rom`, `dos1541.bin`), down
  to its 6502. That's upstream's default.
- **Without it, at the DOS level.** Frodo patches the KERNAL's serial-bus
  routines to reach its own drive emulation. The patches go in only where the
  KERNAL holds Commodore's original bytes, as upstream's `apply_patch` checks.
  `glue.cpp` keeps just those bytes (a few per site) rather than the whole
  ROM, so a different KERNAL, such as Open ROMs, is left unpatched.

**So disks need Commodore's ROMs.** The MEGA65 project's free Open ROMs boot
BASIC and run programs, but their KERNAL isn't patched, and there's no free
1541 ROM. The first round of testing used Open ROMs only; Commodore's were
staged on 2026-10-18 (`software/ports/FrodoC64/docs/FrodoC64_Porting.md`).

Upstream's auto-start patch, a trap in BASIC's input loop, isn't made. The app
starts programs itself, from any ROM: once `READY.` is on the screen
(`frodo_ready`), it loads a `.prg` straight into memory and types `RUN`, or
types `LOAD"*",8,1` and `RUN` for a disk. That's the same approach as ChipsC64.app.

## Cartridges

A `.crt` goes in the expansion port before the C64 is switched on, and the C64
starts from it as a real one does: nothing is typed. Frodo's own
`Cartridge::FromFile` reads it, so the types are upstream's: normal 8K and 16K,
Simons' BASIC, Ocean, Fun Play, Super Games, C64 Games System, Dinamic and
Zaxxon. Ultimax cartridges (MAX Machine games among them) and the other types
are refused with a line saying so. `glue.cpp` fits it (`ThePrefs.CartridgePath`,
which `frodo_init` sets); the host reference takes `FRODOCART=GAME.crt`.

Seen to start on the host reference (2026-10-18): Gorf, Lode Runner, Robotron,
Dig Dug, Choplifter!, Moon Patrol, Pole Position, Ms. Pac-Man (16K); BadLands,
Cyberball, Double Dragon (Ocean); Narco Police (Dinamic); Last Ninja Remix (C64
Games System); Super Zaxxon. **Not yet:** Ghostbusters, Kung-Fu Master and
Wonder Boy (all marked Ocean) come up as BASIC's screen full of garbage.

## How it runs

**The clock.** Each display frame (60 Hz) runs its share of the PAL C64's
985,248 cycles a second, a raster line (63 cycles) at a time, through an
accumulator: 260 or 261 lines. So the machine keeps its own speed, unlike
ChipsC64.app, which runs 0.127% slow. Each display frame then takes 800 samples
of the SID, which is what the Audio Service plays. Frodo's SID renders against
time, sampling the registers through a per-line ring, so sound and machine
can't drift. A 440 Hz tone (frequency register 7493) measures 440.03 Hz.

**The picture.** The VIC draws 384 × 272 colour numbers, borders included, 50
times a second. At each VBlank the frame is copied into a free window buffer
and presented. The window is `WM_INDEXED8`, with Frodo's Pepto palette fixed.
The picture is a canvas view of the machine's own size, drawn by the window manager at the
window's size, box-filtered (`software/apps/common/picture.hpp`). Drag the frame to any size: the
picture fits inside, centred, with its proportions kept; let go and the window shrinks round it.
Ctrl+F11 / Ctrl+F12 step to the next whole size down / up (¼ to 4×); it never goes below ¼ or
above 4×. It opens at the size it last had (`state.cfg` `main.w`/`main.h`), or with
`--size=WxH`, `--size=I:O` (input to output pixels: `2:1` half, `1:3` three times) or
`--size=auto` (the biggest whole size that fits the screen, 2× at most; also the first time). `--no-border` shows the 320 × 200 screen alone (`a136aad`).

**The keyboard** is the C64s' own, shared with Chips C64 (`software/apps/common/c64keyboard.hpp`;
docs/Gamepads.md, "The C64s"): by characters (the default: Shift+' types `"`, the C64's Shift+2)
or, with `keyboard = positions`, by position as Frodo's own was (Shift+2 types `"`). It sets the
C64's key matrix (`frodo_matrix`). The C64's own keys (RUN/STOP, RESTORE, C=, CTRL, F1–F8,
CLR/HOME, pound, the arrows) and both joysticks are game controls, edited with Ctrl+F2; their
defaults are listed at the top of `frodo.cpp`.

## Testing

```sh
g++ -O2 -std=c++20 -w -DHIRAV -DPRECISE_CPU_CYCLES=1 -DPRECISE_CIA_CYCLES=1 \
    -IFrodoC64/hirav -IFrodoC64/frodo -IChipsC64/hirav -I../apps/common \
    FrodoC64/frodo/*.cpp FrodoC64/hirav/glue.cpp FrodoC64/host/frodohost.cpp -o frodohost
./frodohost ROMDIR FRAMES [PROG.prg|-] [OUT] [TYPE]   # FRODODRIVE8=GAME.d64 to mount a disk
```

On the host, with Open ROMs and ChipsC64.app's test programs, Frodo and chips end
with identical screens: BASIC's output, typed lines and `LIST` alike. Their
palettes differ, Pepto's against chips's. In the emulator, a raster-bar demo
with a sawtooth playing ran with no display frame missed.

Not yet done: a disk test (Commodore's ROMs), an `emu/tests/frodo.sh` (none
exists; card images come from `emu/tests/fixture.sh`), typing tested
through the app in the emulator, and the Tang board.
