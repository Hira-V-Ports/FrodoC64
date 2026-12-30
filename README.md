# Frodo C64

`FrodoC64.app` ("Frodo C64"): a PAL Commodore 64 with a 1541 drive in a window, for Hira-V. It is
Christian Bauer's Frodo 4 (the line-based Frodo Lite) with a Hira-V frontend: the everyday C64 on
the Tang.

This repository is one of the "Hira-V Ports": a program another project wrote, made to run on
Hira-V as an app bundle. Hira-V's `software/ports/README.md` describes them all.

## Upstream

| | |
|---|---|
| Project | Christian Bauer's Frodo 4: <https://github.com/cebix/frodo4> |
| Commit | `59f096d08ff483dd1826bdb4e36d9ff26a384e90` (2026-02-15) |
| Taken | from upstream's `src/`, the Frodo Lite core and its 1541 (`CPUC64`, `CPU1541`, `VIC`, `SID`, `CIA`, `VIA`, `IEC`, `1541d64`, `1541gcr`, `1541t64`, `Cartridge`, `REU`, `Tape`, ...), and `COPYING`, in `frodo/` |
| Not taken | the ROM headers (Commodore's ROMs), Frodo's SDL/GTK frontend, the cycle-exact Frodo, `1541fs.cpp`, `SAM.cpp` |

## Licence

GPL-2.0-or-later: [LICENSE.txt](LICENSE.txt) has the full text (upstream's `COPYING`, also kept
as [frodo/COPYING](frodo/COPYING)). Linked into one program with Hira-V's glue, `FrodoC64.app` as
a whole is GPL. Hira-V's own files here (the table below) are under the Mozilla Public License 2.0 (MPL-2.0), as is the Hira-V SDK the port builds against; each of their source files carries MPL-2.0's notice, and the MPL-2.0 text is at the end of LICENSE.txt. `hirav/glue.cpp`, `hirav/Display.h`, `hirav/Prefs.h`, `hirav/main.h` also hold code or tables taken from upstream, so they carry no MPL notice; LICENSE.txt says why. MPL-2.0 is compatible with the GPL (it names the GPL as a Secondary License, MPL-2.0 §3.3), so these files can be part of the GPL app, which is distributed under the GPL with its full source.

## What Hira-V changed and added

Changes inside `frodo/` (no SDL, no `std::filesystem`, `std::regex` or `std::format`, a table moved
to the heap, the frontend's entry points), each marked `Hira-V:`, switched by `HIRAV` and described
in [README.hira-v.md](README.hira-v.md), "Local changes to frodo/". Hira-V added:

| File | What |
|---|---|
| `frodo.cpp` | the frontend: the window, keyboard and joysticks, sound, pacing, settings, loading |
| `hirav/glue.cpp` | the machine around the core: setup, the frame loop, ROMs, disks, cartridges |
| `hirav/compat.cpp`, `hirav/sys.cpp` | the C and C++ library pieces the core calls (newlib's and libstdc++'s headers, neither linked) |
| `hirav/Display.h`, `hirav/Prefs.h`, `hirav/main.h` | replace upstream's headers of those names |
| `hirav/frodo_api.h`, `hirav/hirav_fs.h`, `hirav/roms.h`, `hirav/sysconfig.h` | the machine as the frontend sees it; files; ROM names; configuration |
| `host/frodohost.cpp` | the same core built for a PC: the reference |
| `FrodoC64.app/`, `icon.txt` | the bundle's skeleton (`info.cfg`, strings) and its icon |

## Building

Not on its own: this repository is a submodule of Hira-V, at `software/ports/FrodoC64`, and is
built only as part of Hira-V. It needs Hira-V's headers (`software/include/`), its libraries
(`software/lib/NAME/`, included as `"NAME/NAME.hpp"`) and its `software/Makefile`.

- Fetch it with Hira-V: `git clone --recurse-submodules`, or `git submodule update --init
  software/ports` in a clone. A port that is not checked out is left out of the build
  (`PORTS_ABSENT`).
- Hira-V's `software/Makefile` builds it with the other apps (`make -C software apps`; also
  `all`, `disk`, `install-apps`, `install-disk`). There it is the program `frodo`
  (`PORT_PROGS`: `frodo:FrodoC64`) and the bundle `FrodoC64.app`; its rules are the section headed
  FRODO.
- Products: `software/build_out/<config>/ports/FrodoC64/` (the objects, `frodo.elf`, `frodo.bin`,
  the bundle `FrodoC64.app`), and the zar bundle the installs put on a card,
  `software/build_out/<config>/apps/packed/FrodoC64.app`.
- Its base settings are Hira-V's `software/disk/config/FrodoC64/app.base.cfg`.

## Machines

Built for every Hira-V machine (`DYN_APPS` in Hira-V's `software/Makefile`): the Tang (Andes A25, RV32), the Blackhole (X280), the Pioneer (SG2042), the VisionFive 2 (JH7110) and the SpacemiT K3. Hira-V's `software/ports/README.md` records it as tested working on the Tang and the Blackhole (2026-10-26). On the Tang a display frame's emulation takes about 1.1 ms of its 16.7
(the emulator's figure); on the Blackhole it boots the free Open ROMs to READY (2026-10-23). See
[README.hira-v.md](README.hira-v.md), "Status".

## ROMs and data

A C64's BASIC, KERNAL and character ROMs and, for disks run down to the drive's 6502, the 1541's
ROM. Commodore's are not free to redistribute, and none are in this repository (`.gitignore` keeps
out `roms/`, `*.prg`, `*.d64`). They are looked for in the settings' `roms` folders,
`/net/data/roms/c64/` then `/local/disks/sys/data/roms/c64/`, under the same names as ChipsC64's. Programs,
disks (`.d64`) and cartridges (`.crt`) in `/net/data/assets/c64/`, then `/local/disks/sys/data/assets/c64/`.
Disks need Commodore's ROMs; the free Open ROMs run BASIC and programs only.

ROMs, disk images and game data are never committed to this repository.

## Status and limits

- Disks are untested: a set of Commodore's ROMs was staged, but no disk has been run yet.
- Cartridges: upstream's types; Ultimax cartridges are refused. Some Ocean cartridges (Ghostbusters,
  Kung-Fu Master, Wonder Boy) come up as garbage.
- Not yet: an `emu/tests/frodo.sh`, typing tested through the app in the emulator, figures from
  the Tang board.

## Using it

```
FrodoC64                    BASIC's READY prompt
FrodoC64 GAME.prg           the program loaded once BASIC is up, and RUN if it is BASIC
FrodoC64 GAME.d64           the disk in drive 8: LOAD"*",8,1 and RUN typed
FrodoC64 GAME.crt           the cartridge, from power-on
FrodoC64 --3x GAME.d64      the picture 1 to 4 times as big (--1x .. --4x); --no-border: the screen alone
```

### Settings

`/local/disks/sys/config/FrodoC64/app.cfg` over `app.base.cfg`: `roms` (folders the C64's ROMs, and the 1541's,
are looked for in), `prg` (folders a bare program or disk name is looked for in), `keyboard`
(`characters` or `positions`, below).

### The keyboard

Both C64s type through one keyboard (`software/apps/common/c64keyboard.hpp`), into the C64's key
matrix, two ways (the setting `keyboard`):

- **characters** (the default): what the PC's key types is what the C64 gets. Shift+' types `"`
  (the C64's Shift+2); Shift+2 types `@`. The C64's Shift is pressed for a character that needs
  it, and the PC's own Shift is not passed on. Letters are the other way round, as on every
  PC-hosted C64: unshifted they type the C64's capitals, shifted its graphics. `\` is the pound,
  `^` the up arrow, `` ` `` and `_` the left arrow. A key typing no character the C64 has goes by
  position.
- **positions**: the C64's key where the PC's is (Shift+2 types `"`, as printed on a C64), and
  Shift is the C64's.

Either way: Return, Space, Backspace (DEL; Shift: INST), Insert (INST), Delete (DEL), and the arrows
(the C64's cursor keys).

### The controls

The C64's own keys and both joysticks are game controls (Hira-V's docs/Gamepads.md, "The C64s"), each
bound to keys and/or a game controller's controls, in `/local/disks/sys/config/FrodoC64/controls.cfg` over
`controls.base.cfg`. **Ctrl+F2** opens the Controls dialog. A key bound to a function is the
function's, not typed; the PC's Shift held goes with a function's key (Shift+RUN/STOP is RUN).

| Function | Default key |
|---|---|
| RUN/STOP | Esc |
| RESTORE | Page Up |
| C= (Commodore) | Left Alt, Right Alt |
| CTRL | Tab, Left Ctrl |
| F1 – F8 | F1 – F8 |
| CLR/HOME | Home |
| Pound | End |
| Left arrow | `` ` `` |
| Up arrow | Page Down |
| Joystick 1 up, down, left, right, fire | none |
| Joystick 2 up, down, left, right, fire | keypad 8, 2, 4, 6, 0 |

A function can have up to four bindings: the `+` beside its key box in the dialog adds one.

### The app's own keys

| Key | |
|---|---|
| Ctrl+F2 | the Controls dialog |
| F12 | reset |
| Pause | pause |
| Ctrl+F11 / Ctrl+F12 | the picture a whole size smaller / bigger |

## More

- [README.hira-v.md](README.hira-v.md): how it was ported, how it runs, its tests
- [docs/FrodoC64_Porting.md](docs/FrodoC64_Porting.md): what the port taught
