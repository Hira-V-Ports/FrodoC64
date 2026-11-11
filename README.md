# Frodo C64

`FrodoC64.app` ("Frodo C64"): a PAL Commodore 64 with a 1541 drive, Christian Bauer's Frodo
with a Hira-V frontend — the everyday C64 on the Tang. How it was ported and its internals:
[README.hira-v.md](README.hira-v.md), [software/ports/FrodoC64/docs/FrodoC64_Porting.md](docs/FrodoC64_Porting.md).
Source: `frodo.cpp` (the frontend), `hirav/glue.cpp` (the core's glue), `frodo/` (upstream).

```
FrodoC64                    BASIC's READY prompt
FrodoC64 GAME.prg           the program loaded once BASIC is up, and RUN if it is BASIC
FrodoC64 GAME.d64           the disk in drive 8: LOAD"*",8,1 and RUN typed
FrodoC64 GAME.crt           the cartridge, from power-on
FrodoC64 --3x GAME.d64      the picture 1 to 4 times as big (--1x .. --4x); --no-border: the screen alone
```

## Settings

`/sd/config/FrodoC64/app.cfg` over `app.base.cfg`: `roms` (folders the C64's ROMs, and the 1541's,
are looked for in), `prg` (folders a bare program or disk name is looked for in), `keyboard`
(`characters` or `positions`, below).

## The keyboard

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

## The controls

The C64's own keys and both joysticks are game controls (docs/Gamepads.md, "The C64s"), each
bound to keys and/or a game controller's controls, in `/sd/config/FrodoC64/controls.cfg` over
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

## The app's own keys

| Key | |
|---|---|
| Ctrl+F2 | the Controls dialog |
| F12 | reset |
| Pause | pause |
| Ctrl+F11 / Ctrl+F12 | the picture a whole size smaller / bigger |
