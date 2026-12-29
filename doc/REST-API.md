# REST API for the T-HMI-C64 Emulator

## Overview

The REST API allows external control of the C64 emulator via HTTP.
It is part of the desktop builds for Linux and macOS (the Windows build and
the ESP32 boards have neither the API nor the debugger).

**Main use cases:**
- Automated testing (e.g., an LLM fixes a bug, starts the emulator, loads a program, and verifies the result)
- Remote control of the emulator via HTTP

The server runs in its own thread and communicates thread-safely through the
`ExtCmdQueue` with the emulator's main thread.

## Starting

The REST API server starts automatically with the Linux and macOS build of the
emulator:

```bash
./c64linux            # or ./c64mac
./c64linux -port 8095 # use another port
```

The server listens on **localhost:8080** by default (not accessible from
outside). Use `-port <n>` to change the port. Running several instances needs
different ports.

## Endpoint Reference

| Method | Path | Description |
|--------|------|-------------|
| POST | `/api/load` | Loads and starts a PRG program |
| POST | `/api/reset` | Performs a cold reset of the emulator |
| POST | `/api/pause` | Toggles between pause and resume |
| POST | `/api/key` | Simulates a key press on the C64 keyboard |
| POST | `/api/joy` | Sets the joystick value (keyboard joystick mode) |
| POST | `/api/kbjoystick` | Enables/disables keyboard joystick mode |
| POST | `/api/volume` | Sets the sound volume (0 = mute) |
| GET | `/api/volume` | Returns the volume the emulator mixes with |
| POST | `/api/osd` | Turns the emulator's on screen notifications on or off |
| POST | `/api/shutdown` | Stops the emulator process |
| POST | `/api/d64` | Attaches a disk image from the programs directory |
| DELETE | `/api/d64` | Detaches the disk image |
| GET | `/api/status` | Returns the run state as JSON |
| GET | `/api/memory` | Reads arbitrary C64 memory (RAM, VIC registers, …) |
| POST | `/api/memory` | Writes into C64 memory |
| GET | `/api/screen/text` | Returns the text screen content as JSON |
| GET | `/api/screen/ppm` | Returns the complete screen as a PPM image |

The command endpoints (`load`, `reset`, `pause`, `key`, `joy`, `kbjoystick`)
answer `202 Accepted`: the command has reached the queue at that point, not
the emulator yet. Poll `/api/status` or `/api/screen/text` if you need to know
when it took effect. `/api/volume` answers `200` with the accepted value.

Debugger and state endpoints (the whole REST API is Linux/macOS only, see
[Debugger](#debugger-instruction-trace-step-breakpoints)):

| Method | Path | Description |
|--------|------|-------------|
| GET | `/api/cpu` | Complete CPU state plus the current instruction |
| GET | `/api/disasm` | Disassembles memory as 6502 code |
| GET | `/api/trace` | The last executed instructions |
| DELETE | `/api/trace` | Clears the trace buffer |
| POST | `/api/debug/step` | Executes *n* instructions and stops |
| POST | `/api/debug/run` | Continues emulation |
| POST | `/api/debug/halt` | Stops the CPU |
| POST | `/api/debug/runto` | Runs until an address is reached |
| POST | `/api/debug/frames` | Runs *n* complete frames and stops |
| POST | `/api/debug/registers` | Sets CPU registers |
| GET | `/api/debug/break` | Lists all breakpoints |
| POST | `/api/debug/break` | Sets a breakpoint or watchpoint |
| DELETE | `/api/debug/break/{id}` | Deletes one breakpoint |
| DELETE | `/api/debug/break` | Deletes all breakpoints |
| GET | `/api/snapshot` | Downloads the complete machine state |
| PUT | `/api/snapshot` | Restores a downloaded machine state |

---

### POST /api/load

Loads a PRG file from the configured program directory (default: `c64prgs/`)
and auto-starts it.

**Request body (JSON):**

```json
{
    "filename": "game.prg"
}
```

The filename may include or omit the `.prg` extension.

The emulator writes the program into RAM at its load address and then puts
`RUN:` into the keyboard buffer, the same way the file dialog does. It
therefore needs the KERNAL at the BASIC prompt: while the CPU is stopped in
the debugger or busy inside another program the command looks like it did
nothing.

**Example:**

```bash
curl -X POST http://localhost:8080/api/load \
  -H 'Content-Type: application/json' \
  -d '{"filename": "game.prg"}'
```

---

### POST /api/reset

Performs a cold reset of the C64 (resets CPU, VIC, CIA, SID).

**Request body:** `{}` (empty)

**Example:**

```bash
curl -X POST http://localhost:8080/api/reset \
  -H 'Content-Type: application/json' \
  -d '{}'
```

---

### POST /api/pause

Toggles between pausing and resuming emulation.
After a pause command, the emulator is halted; a subsequent call resumes it.

**Request body:** `{}` (empty)

**Example:**

```bash
curl -X POST http://localhost:8080/api/pause \
  -H 'Content-Type: application/json' \
  -d '{}'
```

---

### POST /api/key

Simulates a key press on the C64 keyboard. The key remains active for a
configurable number of scans (1 scan = 8 ms).

**Request body (JSON):**

```json
{
    "dc00": 254,
    "dc01": 191,
    "shift": 0,
    "duration": 3
}
```

| Field | Type | Description |
|-------|------|-------------|
| `dc00` | int | C64 matrix column (see keycodes below) |
| `dc01` | int | C64 matrix row (see keycodes below) |
| `shift` | int (optional) | Shift/Ctrl/Commodore code: bit 0=Shift, bit 1=Ctrl, bit 2=Commodore (default: 0) |
| `duration` | int (optional) | Number of scans (8 ms/scan), default: 3 (~24 ms) |

**Example – press key `A`:**

```bash
curl -X POST http://localhost:8080/api/key \
  -H 'Content-Type: application/json' \
  -d '{"dc00": 253, "dc01": 251, "shift": 0}'
```

**Example – press `Shift`+`A`:**

```bash
curl -X POST http://localhost:8080/api/key \
  -H 'Content-Type: application/json' \
  -d '{"dc00": 253, "dc01": 251, "shift": 1}'
```

---

### POST /api/joy

Sets the joystick value in keyboard joystick mode. The value remains active until
a new command overwrites it. Send `255` to release all directions.

**Request body (JSON):**

```json
{
    "value": 239
}
```

| Field | Type | Description |
|-------|------|-------------|
| `value` | int | Joystick bitfield: bit 0=Up, 1=Down, 2=Left, 3=Right, 4=Fire1. 255 = release all |

**Joystick bitfield values:**

| Value | Meaning |
|-------|---------|
| 255 | neutral (all released) |
| 239 | Fire pressed (255 - (1<<4)) |
| 251 | Up pressed (255 - (1<<0)) |
| 127 | Up + Fire (255 - (1<<0) - (1<<4)) |
| 254 | Down pressed |
| 253 | Left pressed |
| 247 | Right pressed |

**Example – press fire:**

```bash
curl -X POST http://localhost:8080/api/joy \
  -H 'Content-Type: application/json' \
  -d '{"value": 239}'
```

**Example – release joystick:**

```bash
curl -X POST http://localhost:8080/api/joy \
  -H 'Content-Type: application/json' \
  -d '{"value": 255}'
```

> **Note:** For joystick control via REST API to work, the keyboard joystick mode
> must be active (not enabled by default). Enable it via the emulator key combo
> `RCTRL+K` or set `kbjoystickmode` in the source code.

---

### GET /api/status

Returns whether the CPU executes right now, why it does not, and where it is.
Cheap enough to poll.

**Example:**

```bash
curl -s http://localhost:8080/api/status | python3 -m json.tool
```

**Response:**

```json
{
    "pid": 4242,
    "halted": false,
    "haltReason": "none",
    "cycles": 3796577,
    "rasterline": 190,
    "joystickMode": 0,
    "kbJoystickMode": 2
}
```

| Field | Type | Description |
|-------|------|-------------|
| `pid` | int | Process id, tells one instance from another |
| `halted` | bool | The CPU does not execute (pause command or debugger) |
| `haltReason` | string | `none`, `pause`, `manual`, `step`, `breakpoint`, `watchpoint` |
| `cycles` | int | Cycle counter since reset |
| `rasterline` | int | Current VIC rasterline (0-311) |
| `joystickMode` | int | Joystick port of the driver (0=off, 1=port 1, 2=port 2) |
| `kbJoystickMode` | int | Keyboard joystick port (0=off, 1=port 1, 2=port 2) |

Registers, flags, memory banking and the current instruction are in
`/api/cpu`.

> **Note:** `/api/pause` is a toggle. `/api/debug/halt` and `/api/debug/run`
> are the idempotent variants, use those for automation.

---

### GET /api/memory?addr=0x1000&len=32

Reads arbitrary C64 memory (RAM, VIC-II registers, color RAM, …).

**Parameters (query string):**

| Parameter | Type | Default | Description |
|-----------|------|---------|-------------|
| `addr` | hex | 0x0000 | Start address (e.g. `0xD000` for VIC-II registers) |
| `len` | int | 16 | Number of bytes to read (clamped to the end of memory) |
| `raw` | 0/1 | 0 | `1` reads the underlying 64K RAM instead of the CPU view |
| `format` | string | `json` | `json`, `hex` (hex dump) or `bin` (octet stream) |

**Response (`format=json`):**

```json
{
    "addr": 1024,
    "len": 32,
    "mode": "bus",
    "data": [32, 32, 0, 0, ...]
}
```

**Hex dump:**

```bash
curl -s "http://localhost:8080/api/memory?addr=0x0400&len=32&format=hex"

0400: 20 20 20 20 20 20 20 20  20 20 20 20 20 20 20 20  |                |
0410: 20 20 20 20 20 20 20 20  20 20 20 20 20 20 20 20  |                |
```

**`raw=0` vs `raw=1`:**

- `raw=0` (default, `mode: "bus"`) is what the CPU sees: the memory map
  including the ROMs, the I/O registers and the banking of `$01`. Reads of
  `$D01E`/`$D01F`, `$DC0D` or `$D41B` have the same side effects as a read by
  the emulated program (they clear the collision register, acknowledge the CIA
  interrupt, …), and are therefore routed through the emulator thread at an
  instruction boundary.
- `raw=1` (`mode: "ram"`) reads the 64K RAM behind the PLA. It is never
  masked by ROMs or I/O and has no side effects at all, which is what you want
  when inspecting variables, the screen or the stack.

---

### POST /api/memory

Writes bytes into C64 memory.

**Request body (JSON):**

```json
{
    "addr": 49152,
    "data": [169, 1, 96],
    "raw": false
}
```

`raw=1` writes the RAM directly (useful to patch code or variables even if
ROMs are mapped in), `raw=0` goes through the memory map like the CPU would
(so writes to `$D000` reach the VIC, writes to `$DC00` the CIA, …).

---

### POST /api/kbjoystick

Enables or disables the keyboard joystick mode.

**Request body (JSON):**

```json
{
    "mode": 2
}
```

| Value | Meaning |
|-------|---------|
| 0 | Keyboard joystick off |
| 1 | Keyboard joystick on, port 1 (`$DC01` reads the value) |
| 2 | Keyboard joystick on, port 2 (`$DC00` reads the value) |

---

### POST /api/volume / GET /api/volume

Sets the volume the emulator mixes with, independent of the SID volume nibble
in `$d418`. That matters because a program can write `$d418` at any time (it
does, e.g. for digis), so poking `$d418` is not a reliable mute.

```bash
# mute
curl -X POST http://localhost:8080/api/volume -d '{"value": 0}'

# back to a comfortable level
curl -X POST http://localhost:8080/api/volume -d '{"value": 128}'

# what is it set to?
curl -s http://localhost:8080/api/volume
```

| Field | Description |
|-------|-------------|
| `value` | 0..255, `0` is silent, 255 is loudest (the default comes from `Config::DEFAULT_VOLUME`, 20 in the desktop build) |

The value is not stored in the config file; to start muted, set `"volume": 0`
(0..99) in the emulator's config file, which is applied on every start. The
SDL window has the same control on `RCTRL+,` and `RCTRL+.`.

---

### POST /api/d64 / DELETE /api/d64

Attaches a `.d64` image from the programs directory, the same way the file
dialog of the SDL window does, or detaches the current one. Useful to drive a
multi-file game from a script; the game still has to be loaded by hand
(`LOAD"*",8,1` and `RUN`, which `/api/key` can type).

```bash
curl -X POST http://localhost:8080/api/d64 -d '{"filename":"loderun.d64"}'
curl -X DELETE http://localhost:8080/api/d64
```

Both answer `202 Accepted`: the command is queued, the attach happens with the
next external command cycle.

### POST /api/shutdown

Stops the emulator process. The emulator's timer calls `board->powerOff()`
within about a second, which is `exit(0)` on Linux, so the answer of this
request still leaves before the process is gone.

```bash
curl -X POST http://localhost:8080/api/shutdown -d '{}'
```

```json
{"ok": true}
```

Use it whenever you started an emulator yourself: a stale instance that still
holds the port is otherwise easy to mistake for the new one. `/api/status`
reports the `pid`, which is the reliable way to tell them apart.

---

### POST /api/osd

```bash
# hide the notifications (volume, joystick mode, attached image, ...)
curl -X POST http://localhost:8080/api/osd -d '{"enabled":false}'

# show them again
curl -X POST http://localhost:8080/api/osd -d '{"enabled":true}'
```

The emulator draws those notifications as overlays that disappear after a few
seconds. A screenshot taken while one is visible therefore depends on the
moment it was taken. Switching them off also drops the ones that are visible,
which makes a screenshot reproducible. The program's own output is not
affected.

### GET /api/screen/text

Returns the C64 screen content as a 40×25 character grid in JSON format.

The grid is read from the screen matrix the VIC is currently using
(`screenmemstart`, derived from the bank and `$d018`), not from a hardcoded
`$0400`, and the colours from the colour RAM at `$d800`. The read happens on
the emulator thread at an instruction boundary, so it is one consistent
moment and cannot trigger a watchpoint.

**Example:**

```bash
curl -s http://localhost:8080/api/screen/text | python3 -c "
import sys, json
d = json.load(sys.stdin)
for row in d['chars']:
    line = ''.join(chr(c) if 32 <= c < 128 else '.' for c in row)
    print(line)
"
```

**Response:**

```json
{
    "cols": 40,
    "rows": 25,
    "chars": [[0, 0, ...], [32, 32, ...], ...],
    "colors": [[0, 0, ...], [14, 14, ...], ...]
}
```

| Field | Type | Description |
|-------|------|-------------|
| `cols` | int | Columns (always 40) |
| `rows` | int | Rows (always 25) |
| `chars` | array | 25×40 PETSCII character codes (0–255) |
| `colors` | array | 25×40 color indices (0–15) |

The characters are PETSCII codes:
- 0–31: Control characters (also used for umlauts and graphic characters in the C64 charset)
- 32–63: Space, digits, special characters
- 64–95: Uppercase letters, @, [, \, ], ^, _
- 96–127: Lowercase letters
- 128–255: Reverse variants of the first 128 characters

The color indices correspond to the 16 C64 colors:

| Index | Color |
|-------|-------|
| 0 | Black |
| 1 | White |
| 2 | Red |
| 3 | Cyan |
| 4 | Purple |
| 5 | Green |
| 6 | Blue |
| 7 | Yellow |
| 8 | Orange |
| 9 | Brown |
| 10 | Light Red |
| 11 | Dark Gray |
| 12 | Medium Gray |
| 13 | Light Green |
| 14 | Light Blue |
| 15 | Light Gray |

---

### GET /api/screen/ppm

Returns the complete screen (320×200 pixels) as a **PPM image** (Portable Pixmap, binary).
The format is `P6` with 8 bits per color channel (RGB).

**Example:**

```bash
# Save to file
curl -s http://localhost:8080/api/screen/ppm -o screenshot.ppm

# Convert with ImageMagick (if available)
curl -s http://localhost:8080/api/screen/ppm | convert ppm:- screenshot.png
```

**Response headers:**
- `Content-Type: image/x-portable-pixmap`
- Content-Length = 192,015 bytes (header 15 + 320×200×3 = 192,000)

The image is generated from the raw framebuffer of the VIC-II chip.
The 16 C64 colors are converted to 24-bit RGB.

---

## Debugger (instruction trace, step, breakpoints)

The REST API itself is only built for Linux and macOS, so these endpoints come
with the same builds. Their code is additionally behind `USE_DEBUGGER`
(`src/Config.h`), which exists to keep the ESP32 builds free of the debug
hooks: no trace buffer, no cycle counter, no debug code in the instruction
loop, so the emulation speed and the RAM usage of the boards are unchanged.
Within a Linux/macOS build the flag is always set, the two are not separate
gates.

The emulator freezes completely when it is stopped by the debugger: the
instruction loop returns and the rasterline does not advance either, so the
screen, the VIC and the CIAs all stand still while you inspect them.

Because the CPU runs in its own thread, all debug requests are executed by
that thread at an instruction boundary (or while it is frozen). The REST API
is therefore always consistent, but it needs the emulator to be alive: if the
CPU core hangs in a JAM instruction the requests will time out with
`504 Gateway Timeout`.

### GET /api/cpu

Returns registers, flags, cycle counter, halt state, banking, VIC and CIA
state, and the disassembly of the instruction at `pc`.

**Response (shortened):**

```json
{
    "pc": 58829,
    "pcNext": 58829,
    "opcode": 165,
    "disasm": "$E5CD  A5 C6    LDA $C6",
    "a": 0,
    "x": 0,
    "y": 10,
    "sp": 243,
    "sr": 34,
    "flags": {"n": false, "v": false, "b": false, "d": false,
              "i": false, "z": true, "c": false},
    "cycles": 3796577,
    "halted": false,
    "haltReason": "none",
    "banking": {"ramVisibleA000": false, "ramVisibleD000": true,
                "ramVisibleE000": false, "ioVisible": true},
    "register1": 7,
    "vic": {"rasterline": 190, "mode": "multicolor_text", "mem": 65533,
            "screenmemstart": 1024, "bitmapstart": 8192, "charbase": 4096,
            "charrom": true, "vspShift": 0, "vscroll": 3,
            "latchd011": 155, "regs": [0, 0, ...]},
    "cia1": {"latch": 0, "timerA": 4734, "timerB": 65535,
             "underflowTimerA": true, "regs": [127, 255, ...]},
    "cia2": {"latch": 0, "timerA": 65535, "timerB": 65535,
             "underflowTimerA": false, "regs": [151, 255, ...]}
}
```

| Field | Description |
|-------|-------------|
| `pc` | Address of the instruction that is about to be executed |
| `pcNext` | The raw program counter (`pc` after the opcode fetch) |
| `opcode`, `disasm` | Opcode at `pc` and its disassembly |
| `a`, `x`, `y`, `sp` | CPU registers |
| `sr`, `flags` | Status register and the individual flags, built from the live flag variables (`sr` alone is only refreshed by `php`/`plp`/`rti`) |
| `cycles` | Cycle counter since reset (not part of a snapshot) |
| `halted`, `haltReason` | Debugger state |
| `event` | Only after a stop: which breakpoint (`id`, `value`) or watchpoint (`type` = read/write, `value`) caused it |
| `banking` | PLA state: which RAM/ROM/IO is visible at `$A000`, `$D000`, `$E000` |
| `register1` | The pins of the 6510 port, that is what `$01` reads and what the PLA uses |
| `vic` | Rasterline, drawing mode, VIC bank, the decoded base addresses, the VSP fetch offset, the latched play area scroll and all 64 VIC registers (see below) |
| `cia1`, `cia2` | Interrupt latch, timers and all 16 CIA registers |

The decoded `vic` fields save the client from interpreting `$d018` itself:

| Field | Description |
|-------|-------------|
| `rasterline` | Rasterline the VIC is in (0-311) |
| `mode` | `text`, `multicolor_text`, `extended_color_text`, `bitmap`, `multicolor_bitmap` or `illegal` (ECM with BMM/MCM, which draws black) |
| `mem` | Base address of the VIC bank (`$dd00` bits 0-1), one of `$0000`, `$4000`, `$8000`, `$c000` |
| `screenmemstart` | Video matrix (`$d018` bits 4-7 plus the bank), used in text and bitmap mode |
| `bitmapstart` | Bitmap (`$d018` bit 3 plus the bank), only meaningful in the bitmap modes |
| `charbase`, `charrom` | Where the character data is read from; `$1000`/`$1800` with `charrom` true mean the character ROM |
| `vspShift` | Horizontal fetch offset caused by VSP/DMA delay |
| `vscroll` | The latched play area scroll (YSCROLL plus the coarse bit) |
| `latchd011` | Raster compare value (`$d011` bit 7 and `$d012`) |
| `regs` | All 64 VIC registers, `regs[0]` = `$d000` |

> **Note:** The snapshot is taken by the emulator thread at an instruction
> boundary, so all values belong to the same instruction.

### GET /api/disasm?addr=0xC000&count=16

Disassembles memory without executing it. The output is a list with one
string per instruction, ready to be printed:

```bash
curl -s "http://localhost:8080/api/disasm?addr=0xC000&count=4"

{
  "instructions": [
    {"addr": 49152, "text": "$C000  A9 01    LDA #$01"},
    {"addr": 49154, "text": "$C002  85 02    STA $02"},
    {"addr": 49156, "text": "$C004  A5 02    LDA $02"},
    {"addr": 49158, "text": "$C006  4C 00 C0 JMP $C000"}
  ]
}
```

The mnemonics come from the opcode table of the CPU core, the addressing mode
from the handler names, so the disassembler cannot drift from what the
emulator actually executes. Undocumented opcodes are printed with their
community mnemonic (`SLO`, `ISC`, `LAX`, `DCP`, …).

### GET /api/trace?count=64

The trace always records the executed instructions into a ring buffer of 4096
entries, also while the emulator runs normally. `count` returns the last *n*
instructions in chronological order.

```json
{
  "total": 2188016,
  "count": 2,
  "entries": [
    {"addr": 58829, "cyc": 7308852, "disasm": "$E5CD  A5 C6    LDA $C6",
     "a": 0, "x": 0, "y": 10, "sp": 243, "sr": 34},
    {"addr": 58831, "cyc": 7308855, "disasm": "$E5CF  85 CC    STA $CC",
     "a": 0, "x": 0, "y": 10, "sp": 243, "sr": 34}
  ]
}
```

`total` is the number of instructions recorded since the last clear,
`cyc` the cycle counter at the start of the instruction and the registers are
the state **after** the instruction. `DELETE /api/trace` clears the buffer.

### POST /api/debug/step, /run, /halt, /runto

```bash
# four instructions, then stop again
curl -X POST http://localhost:8080/api/debug/step -d '{"count":4}'

# continue emulation
curl -X POST http://localhost:8080/api/debug/run -d '{}'

# stop at the next instruction boundary
curl -X POST http://localhost:8080/api/debug/halt -d '{}'

# run until the address is reached (temporary breakpoint)
curl -X POST http://localhost:8080/api/debug/runto -d '{"pc":49152}'
```

A step stops *before* the next instruction, so `pc` always points at the
instruction that was not executed yet.

### POST /api/debug/frames

```bash
# run 50 frames (one second of emulated time), then stop
curl -X POST http://localhost:8080/api/debug/frames -d '{"count":50}'
```

The request answers immediately and the machine stops at the next frame
boundary; `/api/cpu` or `/api/status` then reports `haltReason: "frames"`.
The emulator counts the wraps of the rasterline, so a frame is exactly what
the C64 draws - independent of how many cycles the CPU gets in a line. This
is the deterministic replacement for "sleep and hope": a screenshot taken
afterwards shows the state of that frame.

### POST /api/debug/registers

```bash
# jump into machine code at $C000 with a clean status register
curl -X POST http://localhost:8080/api/debug/registers \
  -d '{"pc":49152,"a":0,"x":0,"y":0,"sp":253,"p":48}'
```

Any subset of `pc`, `a`, `x`, `y`, `sp` and `p` is accepted; registers that
are not given keep their value. The answer is the new state, the same JSON
`/api/cpu` returns. The values are applied at an instruction boundary, so a
new `pc` takes effect with the next instruction - this is the way to start a
routine that has no `SYS` stub in front of it.

### Breakpoints and watchpoints

```bash
# stop before the instruction at $C000
curl -X POST http://localhost:8080/api/debug/break -d '{"type":"pc","value":49152}'

# stop after $02 was written
curl -X POST http://localhost:8080/api/debug/break -d '{"type":"write","value":2}'

# stop after $C6 was read
curl -X POST http://localhost:8080/api/debug/break -d '{"type":"read","value":198}'

# stop at rasterline 100
curl -X POST http://localhost:8080/api/debug/break -d '{"type":"raster","value":100}'

# list, delete one, delete all
curl http://localhost:8080/api/debug/break
curl -X DELETE http://localhost:8080/api/debug/break/1
curl -X DELETE http://localhost:8080/api/debug/break
```

| Type | `value` | Stops |
|------|---------|-------|
| `pc` | address | before the instruction at that address |
| `read` | address | after the instruction that read the address |
| `write` | address | after the instruction that wrote the address |
| `raster` | 0-312 | at the beginning of the instruction after the rasterline was reached |

A watchpoint stops *after* the access, so the trace already contains the
instruction that caused it. `haltReason` in `/api/cpu` tells you which kind of
stop happened (`breakpoint`, `watchpoint`, `step`, `frames`, `manual`).

The debugger's own memory reads never trigger watchpoints, so inspecting
memory through the REST API cannot stop the emulator by accident.

### Diagnosing a hang

A program that "does nothing" is rarely frozen: it waits for something, and
the trace shows what.

```bash
curl -s "http://localhost:8080/api/trace?count=32"
```

A short loop over a handful of addresses is the suspicious pattern. What it
reads tells you what it waits for:

| The loop reads | It waits for |
|----------------|--------------|
| `$dc00`/`$dc01` | the keyboard matrix (a key press) |
| `$dd00` | the serial bus, that is for the drive to pull clock or data low |
| `$d012`/`$d019` | a raster line or an interrupt |

For the drive case there is an important limit in this emulator: the 1541 is
emulated at the KERNAL level, so only programs that call `IECIN`, `IECOUT`
or `WaitForClock` are answered. A program that drives `$dd00` itself never
sees a reaction, because bits 6 and 7 (clock and data in) always read as
high. It waits forever instead of getting an error - see the 1541 limits in
the README.

To look at such a spot, stop the machine and disassemble around the loop:

```bash
curl -X POST http://localhost:8080/api/debug/halt -d '{}'
curl -s "http://localhost:8080/api/disasm?addr=0x2826&count=8"
```

Example: in 7 Cities of Gold, "press F7 to begin a new quest" moves the CPU
into `$2826`, which calls `$2b84` (`LDA $dd00`, `CMP $dd00`, `ASL A`) and
branches back while bit 6 (clock in) is still high. The drive never pulls it
low, so the screen stays as it is and nothing appears to happen. An
`.d64` image is attached and write enabled, so it is not a disk problem.

### GET /api/snapshot

Downloads the complete machine state as one binary blob
(`Content-Type: application/octet-stream`, about 131 KB).

```bash
curl -s http://localhost:8080/api/snapshot -o bug.c64snap
```

The blob holds:

| Part | Size |
|------|------|
| RAM | 64 KB |
| colour RAM (`$d800`) | 1000 B |
| CPU: `pc`, status register, `a`, `x`, `y`, `sp` | 7 B |
| VIC: 64 registers, latches, bank, screen and bitmap base | 72 B |
| VIC raster state: rasterline, badline/scroll counters, VSP offset, sprite DMA | 76 B |
| the frame the VIC drew last (320×200 colour indices) | 64000 B |
| PLA/banking (`$01`) | 1 B |
| CIA 1 and CIA 2: registers, timers, latch | 2×22 B |
| SID: 32 registers, volume | 33 B |
| joystick modes, `d64attached` flag | 3 B |
| checksum (CRC32) | 4 B |

Layout: magic `C64SNAP3` (8 B), then the fields above, little-endian, then the
CRC32 over everything before it. The version is part of the magic, so a blob
from a different build is rejected instead of being misread.

The VIC raster state is what the CPU cannot see: the badline and scroll
counters, the VSP offset, the latched sprite fetch (start line, pointer and
the pending pointer fetch) and where the character data comes from. Without
it a restored machine starts with fresh counters, so the first frames show the
wrong character row, a missing charset base or sprites without data. The
framebuffer is part of the blob so a restored machine shows the same picture
even while it stays halted.

Two limitations, by design:

- the **1541 emulation is not part of it**. A snapshot taken while the drive
  is loading restores the machine, not the drive. Take it at a stable point.
- the cycle counter and the debugger trace are not part of it: they describe
  the run, not the machine.

### PUT /api/snapshot

Restores a state written by `GET /api/snapshot`. The body is the raw blob.

```bash
curl -X PUT --data-binary @bug.c64snap \
  -H 'Content-Type: application/octet-stream' \
  http://localhost:8080/api/snapshot
```

**Response:**

```json
{"ok": true, "pc": 58836}
```

A truncated or foreign blob is rejected with `400 Bad Request` and the
emulator is left untouched (magic, length and checksum are all checked before
anything is written). The trace is cleared afterwards, it belongs to the old
timeline. Restoring does not stop the machine: halt it first with
`/api/debug/halt` if you want to inspect the exact restored instruction.

The framebuffer of the blob is copied back as well, so `/api/screen/ppm`
answers the restored picture right away - also when the machine stays halted.

---


## Typical LLM Workflow

An LLM that wants to automatically fix a bug and test it could use the
following workflow:

```python
import requests, time, json

BASE = "http://localhost:8080"

def wait_for_text(text, timeout=10):
    """Wait until a specific text appears on the C64 screen."""
    for _ in range(timeout * 5):  # check every 200ms
        resp = requests.get(f"{BASE}/api/screen/text")
        data = resp.json()
        screen_text = ""
        for row in data["chars"]:
            screen_text += "".join(chr(c) if 32 <= c < 128 else "." for c in row)
            screen_text += "\n"
        if text in screen_text:
            return True
        time.sleep(0.2)
    return False

def type_text(text):
    """Type text on the C64 keyboard."""
    # Simplified: each character would need to be sent via /api/key
    keycodes = {
        "A": {"dc00": 253, "dc01": 251},
        "B": {"dc00": 247, "dc01": 239},
        # ... full table in the project documentation
    }
    for ch in text.upper():
        if ch in keycodes:
            requests.post(f"{BASE}/api/key", json=keycodes[ch])
            time.sleep(0.05)
    # RETURN
    requests.post(f"{BASE}/api/key", json={"dc00": 254, "dc01": 253})

# 1. Reset
requests.post(f"{BASE}/api/reset", json={})

# 2. Wait for READY.
wait_for_text("READY.")

# 3. Load program
requests.post(f"{BASE}/api/load", json={"filename": "test.prg"})

# 4. Wait for loading to complete
wait_for_text("READY.")

# 5. Start the program
type_text("RUN")
```

---

## C64 Keycode Reference (Important Keys)

Each key on the C64 keyboard is defined by two values:
- **dc00** (matrix column)
- **dc01** (matrix row)

| Key | dc00 | dc01 | Shift Code |
|-----|------|------|------------|
| `A` | 253 (0xFD) | 251 (0xFB) | – |
| `B` | 247 (0xF7) | 239 (0xEF) | – |
| `C` | 251 (0xFB) | 239 (0xEF) | – |
| `D` | 251 (0xFB) | 251 (0xFB) | – |
| `E` | 253 (0xFD) | 191 (0xBF) | – |
| `F` | 251 (0xFB) | 223 (0xDF) | – |
| `G` | 247 (0xF7) | 251 (0xFB) | – |
| `H` | 247 (0xF7) | 223 (0xDF) | – |
| `I` | 239 (0xEF) | 253 (0xFD) | – |
| `J` | 239 (0xEF) | 251 (0xFB) | – |
| `K` | 239 (0xEF) | 223 (0xDF) | – |
| `L` | 223 (0xDF) | 251 (0xFB) | – |
| `M` | 239 (0xEF) | 239 (0xEF) | – |
| `N` | 239 (0xEF) | 127 (0x7F) | – |
| `O` | 239 (0xEF) | 191 (0xBF) | – |
| `P` | 223 (0xDF) | 253 (0xFD) | – |
| `Q` | 127 (0x7F) | 191 (0xBF) | – |
| `R` | 251 (0xFB) | 253 (0xFD) | – |
| `S` | 253 (0xFD) | 223 (0xDF) | – |
| `T` | 251 (0xFB) | 191 (0xBF) | – |
| `U` | 247 (0xF7) | 191 (0xBF) | – |
| `V` | 247 (0xF7) | 127 (0x7F) | – |
| `W` | 253 (0xFD) | 253 (0xFD) | – |
| `X` | 251 (0xFB) | 127 (0x7F) | – |
| `Y` | 247 (0xF7) | 253 (0xFD) | – |
| `Z` | 253 (0xFD) | 239 (0xEF) | – |
| `0` | 239 (0xEF) | 247 (0xF7) | – |
| `1` | 127 (0x7F) | 254 (0xFE) | – |
| `2` | 127 (0x7F) | 247 (0xF7) | – |
| `3` | 253 (0xFD) | 254 (0xFE) | – |
| `4` | 253 (0xFD) | 247 (0xF7) | – |
| `5` | 251 (0xFB) | 254 (0xFE) | – |
| `6` | 251 (0xFB) | 247 (0xF7) | – |
| `7` | 247 (0xF7) | 254 (0xFE) | – |
| `8` | 247 (0xF7) | 247 (0xF7) | – |
| `9` | 239 (0xEF) | 254 (0xFE) | – |
| RETURN | 254 (0xFE) | 253 (0xFD) | – |
| SPACE | 127 (0x7F) | 239 (0xEF) | – |
| RUN/STOP | 127 (0x7F) | 127 (0x7F) | 0x80 |
| F1 | 254 (0xFE) | 239 (0xEF) | – |
| F3 | 254 (0xFE) | 223 (0xDF) | – |
| F5 | 254 (0xFE) | 191 (0xBF) | – |
| F7 | 254 (0xFE) | 247 (0xF7) | – |
| CURSOR RIGHT | 254 (0xFE) | 251 (0xFB) | – |
| CURSOR LEFT | 254 (0xFE) | 251 (0xFB) | 1 |
| CURSOR DOWN | 254 (0xFE) | 127 (0x7F) | – |
| CURSOR UP | 254 (0xFE) | 127 (0x7F) | 1 |
| DEL | 254 (0xFE) | 254 (0xFE) | – |
| INS | 254 (0xFE) | 254 (0xFE) | 1 |
| HOME | 191 (0xBF) | 247 (0xF7) | – |
| CLR | 191 (0xBF) | 247 (0xF7) | 1 |
| SHIFT (left) | – | – | Bit 0 |
| SHIFT (right) | – | – | Bit 0 |
| CTRL | – | – | Bit 1 |
| COMMODORE | – | – | Bit 2 |

The Shift/Ctrl/Commodore modifiers are controlled via the `shift` parameter.
For uppercase letters (`Shift`+`A` = `A` in C64 mode): set `shift: 1`.

> **Note:** In C64 BASIC mode, **unshifted** letters (e.g., `dc00=253, dc01=251, shift=0`)
> produce lowercase characters, while **shifting** produces uppercase. In **Shift Lock** mode
> (Commodore+Shift) the mapping is reversed.

---

## Build Notes

The REST API is only enabled in the Linux build (`PLATFORM_LINUX`, which the
macOS build also defines). It uses **no external libraries** – only POSIX
sockets and `nlohmann/json.hpp` (already included in the project).

```bash
# Standard build (includes REST API automatically)
make cleanlinux && make

# Run (a different port is useful to run two instances side by side)
./c64linux
./c64linux -port 8091
```

The server starts automatically and logs:

```
[I][RestAPI] started on port 8080 (localhost only)
[I][RestAPI] listening on http://localhost:8080
```

The debugger endpoints (trace, step, breakpoints, disassembler) need no extra
switch: `src/Config.h` defines `USE_DEBUGGER` for every `PLATFORM_LINUX` build,
which is what this server is compiled for. On the ESP32 boards the flag is not
defined, so the debug hooks sit neither in the instruction loop nor in RAM
there.

---

## Implemented Files

| File | Description |
|------|-------------|
| `src/RestAPI.h` | Header of the REST API class |
| `src/RestAPI.cpp` | Implementation of the HTTP server and all endpoints |
| `src/debug/Debugger.h` | Debugger: trace, step, breakpoints, disassembler, snapshots, REST bridge |
| `src/debug/Debugger.cpp` | Implementation of the debugger (desktop only) |
| `src/Snapshot.h` | Versioned binary snapshot of the machine state |
| `src/Snapshot.cpp` | Serialization, checksum, validation and restore |
| `src/Config.h` | `USE_DEBUGGER` and `USE_SNAPSHOT` for the desktop builds |
| `src/CPU6502.h` | Cycle counter, live status register for the debugger |
| `src/C64Sys.cpp` | Debug hooks in the instruction loop, `peekMem()` |
| `src/ExtCmd.h` | Extended with `SENDKEY` and `SENDJOY` commands |
| `src/C64Sys.h` | New `restJoyValue` atomic |
| `src/C64Sys.cpp` | Evaluation of `restJoyValue` in the keyboard joystick path |
| `src/ExternalCmds.cpp` | Processing of `SENDKEY` and `SENDJOY` |
| `src/VIC.h` | New `getBitmap()` getter |
| `src/c64linux.cpp` | Integration of the REST API startup, `-port` option |
