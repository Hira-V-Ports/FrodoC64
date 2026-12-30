# Porting Frodo to Hira-V: what we learned

`FrodoC64.app` ("Frodo C64") is a PAL Commodore 64 with a 1541 drive, built
from Christian Bauer's [Frodo 4](https://github.com/cebix/frodo4), commit
`59f096d0`. It uses Frodo Lite, the line-based core, with a Hira-V frontend.
In the emulator it boots, runs programs, and draws and plays correctly. A
display frame's emulation takes **1.1 ms of its 16.7 ms**, about 6% of the
A25's instructions, with no optimisation at all. The code and its README are in
`software/ports/FrodoC64/`.

**Status (2026-10-26).** Built for both machines, the Tang (A25, RV32) and the
Blackhole (X280, RV64), and tested working on both (2026-10-26). On the
Blackhole it first booted the free Open ROMs to READY and ran a typed program on
2026-10-23 (`hw_platform/blackhole/docs/Porting.md` §14). The figures here are
the Tang's, from the emulator, not measured on the board. Disks are still
untested; open items in §9.

This is the second C64 port, after `ChipsC64.app` (`software/ports/ChipsC64/docs/ChipsC64_Porting.md`).
The two make a useful pair: chips is a small C library, cycle-exact, that
needed almost nothing from the platform and then a lot of performance work;
Frodo is a modern C++20 program that needed a lot from the platform and no
performance work. This records what Frodo needed, how the hosted C++ was made
to fit an app the loader moves, and the rules worth keeping.
`software/ports/QuickNES/docs/QuickNES_Porting.md` is the first of the series; lessons that applied
unchanged are only named here.

---

## 1. Choosing what to take

Frodo 4 has two cores. **Frodo SC** (`*_SC.cpp`, `CPU_emulcycle.h`) is
cycle-exact, like chips. **Frodo Lite** runs the machine a raster line at a
time: the VIC draws a line, the SID notes its registers for that line, and
then the CPU runs the line's 63 cycles (PAL) in one call. Lite is the one
taken. It is accurate enough for nearly all software, and it is why the port is
cheap (§6).

**Taken from `src/`:** the Lite chips (`CPUC64`, `CPU1541`, `VIC`, `SID`,
`CIA`, `VIA`), the drive and media (`IEC`, `1541d64`, `1541gcr`, `1541t64`,
`Cartridge`, `REU`, `Tape`), `C64.h`, `CPU_emulline.h`, `SID_wave_tables.h`,
`sysdeps.h`, `debug.h`, `Version.h`, and `COPYING` (GPLv2 or later).

**Not taken:**
- **The ROM headers** (`Basic_ROM.h`, `Kernal_ROM.h`, `Char_ROM.h`,
  `1541_ROM.h`). Upstream compiles Commodore's ROMs into the program. This
  repo never commits them (§3).
- **The frontend**: `main.cpp`, `C64.cpp`, `Display.cpp`, `Prefs.cpp` and
  their headers, all SDL and GTK. `hirav/` replaces them.
- **`1541fs.cpp`** (a drive that is a host folder) and **`SAM.cpp`** (the
  monitor). `CPU_common` belongs to the SC core.

**Delete upstream's copy of a header you replace.** The core includes
`"Display.h"`, `"Prefs.h"` and `"main.h"` with quotes, and a quoted include
looks in the including file's own folder before any `-I`. With upstream's
copies left in `frodo/`, the Hira-V ones in `hirav/` were never seen. Removing
them from `frodo/` was the fix; leaving them renamed would have done too.

**Keep the vendored core's changes few and marked.** Every edit to `frodo/` is
inside `#ifdef HIRAV` and commented `Hira-V:`, so `grep -rn Hira-V frodo/`
lists them all, and a newer upstream can be taken by diffing. There are six;
`software/ports/FrodoC64/README.hira-v.md` lists them. Everything else lives in
`hirav/`.

---

## 2. A hosted C++20 core in an app the loader moves

This was the bulk of the work. Frodo uses `std::string`, `std::vector`,
`std::unique_ptr`, `std::format`, `std::filesystem`, `std::regex`, stdio,
`<cmath>` and `<complex>`. Hira-V apps are freestanding, and the toolchain's
newlib, libm, libstdc++ and libgcc are built with the default (medlow) code
model: their code reaches data by absolute address. A dynamic program is
moved by the loader, so hvlink refuses any absolute reference, which rules out
linking any of them. QuickNES hit this with libgcc alone.

**The answer was to compile against their headers and link none of them.**
The core is built hosted (`-std=c++20`, without `-ffreestanding`), so the
headers are all there, and whatever they leave undefined is supplied by
`hirav/compat.cpp`. The method is the QuickNES one: build, run `nm -u` on the
archive, and supply or remove each symbol until the list is only libu's.

### What turned out to be free

**`std::string`, `std::vector` and `std::unique_ptr` are header templates.**
They need only `operator new`/`delete`, `mem*` (libu has them all) and a
handful of hooks:
- **`std::__throw_length_error`, `__throw_logic_error`,
  `__throw_out_of_range_fmt`, `__throw_bad_alloc`** and their kind. libstdc++
  defines them out of line. `compat.cpp` stubs each one to log and `abort`.
- **`std::basic_string<char>`'s out-of-line members.** libstdc++ declares
  `extern template class basic_string<char>`, so the compiler won't
  instantiate the members itself and expects the library to have them. One
  line in `compat.cpp` provides them all:
  `template class std::basic_string<char>;`.

### What had to change in the core

Three facilities are compiled into libstdc++ itself, not its headers, so the
core's few uses were rewritten (each `Hira-V:`):
- **`std::format`**, in four messages (`CPUC64`, `CPU1541`, `IEC`): `snprintf`
  into a small buffer, or string concatenation with `std::to_string`.
- **`std::filesystem`**, in `IEC`, `1541d64`, `Cartridge` and `Tape`, for
  `is_directory`, `is_regular_file` and `remove`. Each file already said
  `namespace fs = std::filesystem;`, so it became `namespace fs = hirav_fs;`,
  and `hirav/hirav_fs.h` declares the three functions taking `std::string`.
  Nothing else in those files changed.
- **`std::regex`**, in `1541d64.cpp`'s `next_image_file_name`, which guesses
  the next disk of a set (`Game 1.d64` → `Game 2.d64`, `side a` → `side b`
  and so on). It became plain string code matching the four patterns. It was
  checked against the regex version on the host over 312 names, odd ones
  included, and they agree on every one. **When replacing library code by hand,
  keep the original running on the host and compare them.**

### What `compat.cpp` supplies

- **stdio.** A `FILE` reads the whole file into the heap at `fopen` and
  writes it back whole at `fclose` if it changed. The core reads disk images a
  byte or a sector at a time, and an image is at most about 350 KiB, so holding
  it whole is both simpler and faster than seeking. `tmpfile()` is
  heap-only. The Hira-V file calls are in `hirav/sys.cpp` (below).
- **`snprintf`, `vsnprintf`, `sprintf`**, for the formats the core uses, and
  **`fscanf`**, for the Lynx reader's `%d`, `%c` and whitespace. `printf`,
  `fprintf` and `puts` go to the app's log through a function pointer,
  `hirav_compat_log`.
- **String and ctype functions, `rand`, `abort`.**
- **The SID filter's double math.** The filter is designed at start-up with
  `sin`, `cos`, `tan`, `atan2`, `hypot`, `sqrt` and complex `abs`, `arg`,
  `sqrt`, `*` and `/` (`__muldc3`, `__divdc3`). `sin`/`cos` reduce to ±π/4
  and use Taylor series; `sqrt` is the hardware's `fsqrt.d` (both machines have D). Checked on the host
  against `long double` libm: errors under 6e-15, and `tan` under 5e-12
  relative near its poles. **Rounding uses the magic-constant trick**
  (add and subtract 1.5 × 2⁵²) rather than `floor` or a cast to a 64-bit
  integer, because `floor` is libm and a `double` → `int64_t` cast calls
  libgcc's `__fixdfdi`.
- **`__clzsi2`, `__clzdi2` and 64-bit division.** libgcc's read `__clz_tab`
  by absolute address, the same trap as QuickNES and chips. (The division has
  since moved to libu's `software/lib/libu/div64.cpp`, shared by every
  program.)

**Build `compat.cpp` with `-fno-builtin -fno-tree-loop-distribute-patterns
-fno-math-errno`.** Without them GCC recognises the bodies of `strlen`,
`memset`-like loops and `sin` and turns them back into calls to themselves,
or to `errno`-setting library versions.

### Two worlds in one program

libu's headers need the freestanding `<cstdlib>`, and the hosted core's
headers need newlib's; the two don't mix in one unit. So `hirav/sys.cpp` is
built freestanding with libu and exports plain C functions
(`hirav_sys_open/read/write/lseek/close/unlink/kind/exit`, and the open flags
as `extern const unsigned` values), and `compat.cpp`, built hosted, calls
only those. **A `const` at namespace scope in C++ has internal linkage**: the
flags weren't exported until they were declared `extern` as well as defined.
The app itself (`frodo.cpp`) is freestanding like every app and sees the
machine only through the C header `hirav/frodo_api.h`.

---

## 3. The platform's limits, found by hvlink

**`.fini_array` isn't placed.** A global object with a destructor registers
it in `.fini_array`, which `software/lib/libu/dyn.ld` doesn't place, so hvlink refuses the
image. `ThePrefs` (upstream's `Prefs ThePrefs;`) holds `std::string`s. It
became `Prefs & ThePrefs = *new Prefs;`, a reference to a heap object, which
has no destructor to register. A Hira-V program ends by `exit`, so static
destructors would never have run anyway. **Any hosted C++ port should expect
this; check for it with `objdump -h` before hvlink does.**

**`.bss` is in the image.** `software/lib/libu/dyn.ld` places `.bss` inside the image, so
a large zeroed static array is that many zero bytes in the `.bin`. `VIC.cpp`'s
`TextColorTable` is 512 KiB, and the image was 835 KB. Allocating it with
`new` in `init_text_color_table` made it 311 KB (`frodo.bin` is 350 KB with
the loader's tables, and the zar'd bundle 164 KB). ChipsC64.app hit the same thing. **Look at `size -A` on the `.elf`
before the first run, and move anything large in `.bss` to the heap.**

---

## 4. The ROMs

Frodo needs BASIC (8 KiB), KERNAL (8 KiB) and the characters (4 KiB), found
in the settings' `roms` folders (`/net/data/roms/c64/`, then
`/local/disks/sys/data/roms/c64/`, since 2026-10-24)
under the same names ChipsC64.app uses (`ChipsC64/hirav/roms.h`), so the two apps
share one folder. The 1541's ROM (16 KiB) is optional, and decides how the
drive is emulated:

- **With it, down to the drive's 6502**, upstream's default (`Emul1541Proc`).
- **Without it, at the DOS level.** Frodo patches the KERNAL's serial-bus
  routines so that they call its own drive emulation directly. The app
  defaults to this (`Emul1541Proc = false`) and turns the processor-level
  drive on only when a 1541 ROM is found.

**Patching a ROM you don't ship.** Upstream's `apply_patch` checks that the
KERNAL holds Commodore's original bytes before patching, and those bytes were
read from the compiled-in ROM. `glue.cpp` instead keeps a `Patch` table with
just the original bytes at each site (two to five each, taken from upstream's
ROM headers once, when writing the table) and the patched bytes. It makes the
same check, so Commodore's KERNAL is patched exactly as upstream patches it,
and any other KERNAL is left alone. Those few bytes per site are the only ROM
content in the repo.

**Open ROMs boot, but don't load disks.** The MEGA65 project's free Open ROMs
run BASIC and programs. Their KERNAL isn't Commodore's, so it isn't patched,
and there is no free 1541 ROM, so with Open ROMs there is no drive at all.
The first round of testing used Open ROMs only.

**Commodore's ROMs, from a dump set (2026-10-18).** A No-Intro-style set ships
each ROM as its chip: `901226-01` (BASIC), `901227-01/-02/-03` (the KERNAL's
three revisions), `901225-01` (characters), and the 1541's two 8 KiB halves,
`325302-01` ($C000) and `901229-02/-03/-05` ($E000). The app wants the 1541 as
one 16 KiB file, so the halves are concatenated in address order. Before
choosing, every candidate was checked against the patch table's original
bytes: all three KERNALs match all 9 KERNAL sites, and every 1541 pairing (and
the 1541-II's `251968-03`) matches all 9 drive sites. Staged on `/net/roms/c64/` (now `/net/data/roms/c64/`)
as `basic`, `kernal` (`-03`), `chargen` and `1541` (`325302-01` + `901229-05`),
the first names `roms.h` looks for. Disks are still untested (section 9).

**Upstream's auto-start patch isn't made.** It traps BASIC's input loop to
type `LOAD`/`RUN`, and needs Commodore's BASIC. The app starts programs itself,
the same way as ChipsC64.app: once `READY.` is on the screen (`frodo_ready`: the
screen codes found on a line, and the keyboard buffer and cursor quiet), it
loads a `.prg` straight into memory and types `RUN`, or types `LOAD"*",8,1`
and `RUN` for a disk image. This works with any ROM.

---

## 5. The frontend: one raster line at a time

`hirav/glue.cpp` replaces upstream's `C64.cpp`. It builds the chips and wires
them as upstream does, and `C64::HiravLine` is the body of upstream's Lite
`main_loop`, one raster line: VIC, SID, then the CPU (and the drive's CPU
when it's emulated) for the line's cycles. It returns true at VBlank, when
`HiravVBlank` reads the joysticks and keyboard and counts the CIAs' TOD clocks.

**The clock.** Each 60 Hz display frame adds the PAL machine's 985,248
cycles a second to an accumulator and runs lines while it holds at least
60 × 63: 260 or 261 lines a display frame. So the machine keeps its own speed
exactly. ChipsC64.app, by contrast, runs 0.127% slow, because chips's tick count
had to be rounded to give exactly 800 samples a display frame
(`software/ports/ChipsC64/docs/ChipsC64_Porting.md`, §3). Frodo doesn't have that constraint:

**The sound is rendered against time, not cycles.** Frodo's
`DigitalRenderer` notes each line's SID registers in a ring and renders
samples on demand (`calc_buffer`) from that history. So after each display
frame the app simply asks for 800 samples (`MOS6581::HiravRender`, which runs
`calc_filter` and then `calc_buffer`), and machine and sound can't drift. A
440 Hz tone (frequency register 7493) measures 440.03 Hz.

**The picture.** The VIC draws 384 × 272 colour numbers, borders included,
into `Display`'s bitmap, 50 times a second. At each VBlank the app copies the
frame into a free window buffer and presents it. The window is
`WM_INDEXED8` with Frodo's Pepto palette. **Take the palette from the
source, not from memory:** the first version's palette, typed from
recollection, was visibly wrong; upstream's own r/g/b tables fixed it.

**A border that looked wrong wasn't.** Before chasing an apparent border bug,
the pixel values were dumped: the border was colour 0 and matched chips's
frame. Check the data before the rendering.

**The keyboard is by position**, as in Frodo itself: a PC key types the C64
key in its place, and Shift is the C64's Shift, so Shift+2 is `"`. Upstream's
SDL scancode table (`translate_key`) was carried over, first to Set-2 codes
and, since the kernel's keys became USB usages (2026-10-23, `6fa60e6`), to
USB key usages (`usys::HID_KEY_*`; `c64_key_of` in `hirav/glue.cpp`), with
the keypad as joystick 2. The app keeps Pause (pause), F11 (RESTORE) and F12 (reset) for
itself and drops key repeats, since the C64 does its own.

**Cartridges** (added 2026-10-18). A `.crt` argument goes in the expansion
port before the machine is built, and the C64 starts from it as a real one
does; nothing is typed. The core already had all of it: `Cartridge.cpp` was
taken in the first port, and `CPUC64` asks `the_cart` for ROML/ROMH/IO1/IO2
and the EXROM/GAME lines on every access. Only `glue.cpp` ignored it,
building a `NoCartridge`. Now `frodo_init` takes a path, sets
`ThePrefs.CartridgePath`, and `C64::C64` calls upstream's
`Cartridge::FromFile`, which reads through `compat.cpp`'s `fopen`/`fread`.
What it refuses (Ultimax, unknown types) leaves a `NoCartridge`, a line on the
console, and `frodo_init` returns nonzero so the app exits rather than booting
to BASIC as if nothing was asked. The payload builds with `-fno-rtti`, so
"was it fitted" is a flag set where it is fitted, not a `dynamic_cast`.

Of a 243-cartridge US set, 210 are types `FromFile` accepts: 191 normal 8K/16K,
10 Ocean, 3 Dinamic, 2 Zaxxon, one each of C64GS, Fun Play, Super Games and
Simons' BASIC. The rest are Ultimax (12, the MAX Machine games) or types Frodo
doesn't implement (21: Action Replay, Final Cartridge I and III, Magic Desk,
Epyx Fast Load, Expert, Super Snapshot, Warp Speed, COMAL 80 and others).

**The title** is the program, disk or cartridge's file name after the app's:
"Frodo C64 - gorf" for `gorf.crt`, "Frodo C64" alone at BASIC's prompt (the
same form as QuickNES's).

---

## 6. Performance: nothing to do

| | per display frame | of the A25 |
|---|---|---|
| ChipsC64.app, first port | ~22 ms | over 100% |
| ChipsC64.app, after the work in `software/ports/ChipsC64/docs/ChipsC64_Porting.md` | 8.4 ms | ~50% |
| FrodoC64.app, as ported | **1.08 ms** | **~6%** |

Measured in the emulator with `--async-hw` on a raster-bar demo playing a
sawtooth, over 1,300 frames, with no display frame missed; the kernel's idle
task had 85% of the instructions.

**The difference is the model, not the code.** chips is cycle-exact: every
chip ticks on every cycle through a pin bus, about 16,400 ticks a display
frame, each touching every chip. Frodo Lite does each chip's work in bulk:
the VIC draws a whole line in one function, the SID renders a block of
samples at once, and the CPU runs 63 cycles in a tight interpreter loop
(`CPU_emulline.h`) with no bus between it and memory. The `-DPRECISE_CPU_CYCLES=1
-DPRECISE_CIA_CYCLES=1` options (upstream's Lite defaults) cost little.

**The lesson for picking an emulator to port:** the line-based design gives
up exactness for raster tricks that change mid-line, and a few demos notice.
For running games on this hardware, it is an eighth of the cost, and the
cycle-exact one needed six rounds of careful, proved-exact work just to fit.

---

## 7. Testing

**A host reference, as for QuickNES and chips.** `host/frodohost.cpp` builds
the same core and glue with the host's compiler, and runs them exactly as the
app does: the same pacing loop, the same 800 samples a display frame.

```sh
cd software/ports        # glue.cpp takes usys_abi.hpp from software/include/
g++ -O2 -std=c++20 -w -DHIRAV -DPRECISE_CPU_CYCLES=1 -DPRECISE_CIA_CYCLES=1 \
    -IFrodoC64/hirav -IFrodoC64/frodo -IChipsC64/hirav -I../include \
    FrodoC64/frodo/*.cpp FrodoC64/hirav/glue.cpp FrodoC64/host/frodohost.cpp -o frodohost
./frodohost ROMDIR FRAMES [PROG.prg|-] [OUT] [TYPE]   # FRODODRIVE8=GAME.d64 mounts a disk
FRODOCART=GAME.crt FRODOSNAP=600 ./frodohost ROMDIR 5400 - gorf   # a cartridge; a picture every 10 s
```

It writes the last picture (`.ppm`), every sample (`.raw`), and a hash of each
picture. `TYPE` is typed by key position (`|` is RETURN). The host build uses
the host's real libraries, so it doubles as a check on `compat.cpp`: the
math functions were tested against it, and the regex replacement too.

**Results:**
- Boots Open ROMs to `READY.`; 250 pictures in 300 display frames (50 Hz
  against 60 Hz), as it should.
- Programs load and run; typed lines and `LIST` give the same screen as
  chips (ChipsC64.app's test programs, chips's host reference). The palettes
  differ (Pepto's against chips's), so compare colour numbers, not RGB.
- The 440 Hz tone, above.
- In the emulator: the demo, correct picture and sound, no frames missed.
- **Cartridges** (Commodore's ROMs, 90 s each, a picture every 10 s): Gorf,
  Lode Runner, Robotron, Dig Dug, Choplifter!, Moon Patrol, Pole Position and
  Ms. Pac-Man (16K); BadLands, Cyberball and Double Dragon (Ocean); Narco
  Police (Dinamic); Last Ninja Remix (C64GS); Super Zaxxon (Zaxxon) all reach
  their title or attract screens. Gorf's attract mode plays every wave, Lode
  Runner plays itself, Last Ninja Remix loops an animated intro.
- **Not yet:** Ghostbusters, Kung-Fu Master and Wonder Boy, all marked Ocean
  (8 KiB banks at $8000, GAME high), come up as BASIC's screen full of garbage:
  the KERNAL found no cartridge signature, or found one and the cartridge then
  crashed. Treating bit 7 of the $DE00 write as "cartridge off" (Magic Desk's
  meaning) didn't help them and broke Double Dragon, which writes bank numbers
  with bit 7 set, so that is not the answer.

**A picture at 10 s is not a verdict.** Lode Runner was black at 10 s and in
its attract mode at 40; Wonder Boy's failure only showed once it had settled.
Look at a run of pictures (`FRODOSNAP`), not one.
**Building it on the host first paid off again.** The Catweasel SID card
driver in `SID.cpp` is under `#ifdef __linux__`, so the host build hit it
before the Hira-V one would ever have; it is now `#if defined(__linux__) &&
!defined(HIRAV)`. And the 512 KiB table, the patch table and the palette were
all checked on the host before the app ran.

---

## 8. Rules worth keeping

1. **Prefer a line- or frame-based emulator** for this hardware when one
   exists. It's the difference between 6% and 50% of the A25.
2. **Hosted C++ works without its libraries**: compile against the headers,
   link nothing, supply the gaps. `std::string`/`vector`/`unique_ptr` are
   free; `format`, `filesystem` and `regex` are not.
3. **`nm -u` is the to-do list.** Work through it until only libu remains.
4. **Watch for `.fini_array` and big `.bss`** (`objdump -h`, `size -A`).
5. **Never ship ROMs; check for them by their bytes.** A few original bytes
   per patch site are enough to patch only the ROM you expect.
6. **Mark every change to vendored code**, under one macro and one comment
   tag.
7. **Replace library code side by side with the original** on the host, and
   compare outputs.
8. **Copy tables from the source**, never from memory.
9. **Look in the core before writing a feature.** Cartridge support was a
   few lines of glue: the core had carried it, unused, since the first port.

---

## 9. Open items

- **A disk test** with Commodore's KERNAL (the DOS-level 1541) and with the
  1541 ROM (the processor-level one). Neither has been run.
- **An `emu/tests/frodo.sh`**, holding the app's frames and samples to the
  host reference. Not written; the tests' card images come from
  `emu/tests/fixture.sh`.
- **Typing through the app in the emulator**, and joysticks; the host
  reference has tested the key table, the app hasn't been typed into yet.
- **The Tang board's margin.** It works there (2026-10-26); as with ChipsC64.app, the
  margin is measured in instructions.
  With 94% to spare it's not expected to matter.
- **The three Ocean-marked cartridges that don't start** (Ghostbusters,
  Kung-Fu Master, Wonder Boy). Next: compare their CHIP layout and first writes
  to $DE00 against the ones that work, and check how VICE maps them.
- **Cartridges in the emulator and on the machines.** They have only run on
  the host reference.
- **Frodo SC**, the cycle-exact core, could be tried for the demos Lite gets
  wrong, now that the library work is done. It would cost far more.
