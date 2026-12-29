# Host side 6502 tests

These tests build the 6502 core (`src/CPU6502.cpp`), the CIAs (`src/CIA.cpp`)
and the VIC (`src/VIC.cpp`) for the host and run them against well known test
suites, without any of the emulator's hardware (display, keyboard, C64 memory
banking) attached.

The tests run with whatever ROMs are in `roms/` one level up. If the C64 ROMs
are not there (see [../roms/README.md](../roms/README.md)), the emulator falls
back to its free replacement, and the checks that need the real images report
that they are skipped: the drive ROM at `$c000` and the drive code the
emulator runs from it. Everything else passes either way.

```bash
make test                    # from the project root
make -C tests run            # same thing
make -C tests klaus          # only the documented opcodes
make -C tests undocumented   # only the undocumented opcode cases
make -C tests documented     # only the documented opcode cases
make -C tests cia            # only the CIA tests
make -C tests vic            # only the VIC tests
make -C tests sid            # only the SID tests
make -C tests floppy         # only the 1541 tests
make -C tests c64sys         # only the memory map tests
make -C tests joystick       # only the joystick axis mapping
```

## Results: Klaus Dormann's functional test suite

`6502_functional_test.bin` is Klaus Dormann's
[6502 functional test suite](https://github.com/Klaus2m5/6502_65C02_functional_tests),
a 64 KB image that exercises every documented 6502 instruction and addressing
mode, the flag behaviour of each, and decimal mode arithmetic.

| Detail       | Value                                                    |
| ------------ | -------------------------------------------------------- |
| Load address | `$0000`                                                  |
| Entry point  | `$0400`                                                  |
| Success trap | `$3469` &ndash; the suite spins on a jump to itself here  |
| Failure      | the suite also spins on a jump to itself, at another address |

The test counts a run as passed when the CPU ends up in a self-jump at
`$3469`, and reports the trap address otherwise. That address can be looked up
in `6502_functional_test.lst` from the suite's repository to see which test
failed.

## Single step tests: SingleStepTests/65x02

[SingleStepTests/65x02](https://github.com/SingleStepTests/65x02) has one JSON
file per opcode with 10000 single-step cases each: the state before, the state
after, the bus cycles in between and the cycle count. `cpu_65x02_test` runs any
corpus built from it, and `make test` uses two:

| Corpus                   | Opcodes | What it adds                                                        |
| ------------------------ | ------- | ------------------------------------------------------------------- |
| `65x02_undocumented.bin` | 105     | the undocumented opcodes, JAM/HLT and the NOPs, which nothing else covers |
| `65x02_documented.bin`   | 151     | instruction timing for the documented opcodes, which Dormann never checks |

C64 software, and the fast loaders in particular, lean on the undocumented
opcodes: `SBX`, `LAX`, `SAX`, `SLO`, `RLA`, `SRE`, `RRA`, `DCP`, `ISB`, `ANC`,
`ALR`, `ARR` and the unstable store group. Dormann's suite never touches them.

The documented opcodes are included because of the cycle counts. Their results
are already covered exhaustively by Klaus Dormann's suite, but that suite says
nothing at all about how long an instruction takes, and that is where the fast
loaders and the raster code are sensitive.

The full 6502 set is about 1 GB, so `tools/gen_65x02_subset.py` samples 200
cases per opcode with a deterministic stride and packs them into about 2.3 MB
of binary (checked in). The tests therefore need neither network access nor a
JSON parser.

Rebuild a corpus only to refresh or resize it:

```bash
tests/tools/gen_65x02_subset.py                          # undocumented, 200 cases each
tests/tools/gen_65x02_subset.py --opcodes documented     # the documented opcodes
tests/tools/gen_65x02_subset.py --opcodes all --cases 500  # everything, more of it
```

What each case compares: `pc`, `sp`, `a`, `x`, `y`, the status register with
the break and unused bits masked out (`& $cf`), every byte the test says is
touched, the cycle count of the instruction, and for the JAM opcodes that the
core reports `cpuhalted`. Every case must match, including decimal mode.

The cycle count is the length of 65x02's `cycles` list. The list itself is not
stored, because the core models how many cycles an instruction takes rather
than the exact bus activity on every cycle (it performs no dummy reads or
double writes). JAM opcodes are exempt: they spend their cycles reading the bus
forever, while the core stops and reports `cpuhalted`.

The two places where emulators traditionally differ are handled explicitly:
`ARR` in decimal mode follows the NMOS analysis that Clock Signal and 65x02
use, and `ANE`/`XAA`/`LXA` use the `$ee` "magic constant" model.

## The CIAs: 6526 timers, interrupts and time of day

`cia_test` covers the parts of the two 6526s that are pure logic:

- Timer A and B: countdown, reload from the latch, one-shot versus continuous,
  the force load strobe, the CNT/PB6 modes that do not count the system clock,
  and Timer B counting Timer A underflows.
- Interrupt latches: which bit an underflow sets, the IRQ bit only when that
  bit is enabled in the mask, and the clear-on-read of the control register.
- Time of day: BCD counting, the hours running 01-12 with the AM/PM flag in
  bit 7, the latch that is taken when the hours register is read and released
  by reading tenths, the alarm, and the serial shift register.

No hardware and no wall clock is needed: the timers are advanced by handing
them a delta (`checkTimerA(deltaT)`, `checkTimerB(deltaT)`) and the clock by
calling `updateTOD()` once per tenth of a second, so every expectation is
deterministic.

## The VIC: what it puts on the screen

`vic_test` renders frames the way the emulator does, one `nextRasterline()` and
one `drawRasterline()` per line, and asserts the pixels in the 320x200 frame
buffer that `getBitmap()` exposes. It compares colour indices, not RGB values,
so a palette change cannot make a correct renderer look broken.

Covered:

- text mode, including the character's own colour and the background;
- the border: without DEN every row is border colour, and a 24 row screen keeps
  four border lines at the top and bottom;
- 38 column mode, where the VIC still fetches 40 characters but the border
  covers the first and the last one;
- horizontal scroll;
- VSP/DMA delay: a `$d011` write that creates a badline in the middle of a
  rasterline shifts the fetched screen and colour cells;
- a latched 1942-style play area scroll: the 4 bit `$d011` value survives a
  later RSEL-only clear and stays in effect for the frame;
- hires bitmap (two colours per cell from the screen RAM) and multicolor
  bitmap (two colours from the screen RAM plus one from the colour RAM);
- multicolor text, switched per character by bit 3 of the colour RAM;
- extended background colour, taken from the top two bits of the character;
- sprites: position and ninth x bit, own colour, multicolor, x and y
  expansion, sprite/sprite and sprite/graphics collisions, and the priority
  bit that lets the graphics win;
- the raster compare flag and its IRQ bit, the raster counter wrapping at 312,
  and the cycles a badline or a sprite takes away from the CPU.

The test uses `VIC::initMemory()` instead of `init()`: the latter also creates
a display, which is not wanted on the host. It is built with
`-DLINUX_NODISPLAY`, a headless variant of the platform defines in `Config.h`
(no display, keyboard or sound), so it needs neither SDL nor a window.

## The SID: oscillators, envelope and output stage

`sid_test` drives the voice API directly and reads the produced samples back
instead of playing them. The output stage goes through `fillBuffer()`, the same
call the emulator makes once per raster line, and `getSamples()` exposes the
result.

The expectations are measured from the samples themselves: period, duty cycle
and envelope timing. A 6581 is analog and no two chips sound alike, so the
honest properties are the ones the samples have to satisfy, not a stored
recording.

Covered:

- oscillator frequency (440 Hz and three times that, on the sawtooth and the
  triangle), the sawtooth ramp, the triangle symmetry and the pulse duty cycle
  for three pulse widths;
- the envelope: attack time from the rate table, monotonic decay to the
  sustain level, the sustain holding, and the release back to zero;
- the gate resetting the envelope, and the TEST bit holding the oscillator and
  letting it run again when cleared;
- the noise source: in range, changing, and repeatable from a fresh voice;
- the output stage: silence at volume 0 and the DC step a volume write
  produces (the "digi" effect), which the DC blocker then removes;
- bit 7 of `$d418` muting the third voice, and the emulator volume round trip.

## The 1541: disk images, directory and files

`floppy_test` checks the drive emulation. It builds its own disk images, so the
expected directory and file contents are known byte for byte: a BAM with the
free sector bits, a directory sector with entries, and file sector chains with
their track/sector links.

Covered:

- the 1541 memory map: RAM below $0800, the hole up to $bfff, and the ROM at
  $c000, where writes are ignored;
- `rmPrgFromFilename`;
- `load()`/`save()` of `.prg` files on the host, including the two byte load
  address and the end address `load()` returns;
- `attach()` and `detach()`: 35 and 40 track images, a missing file, a file too
  small to hold a BAM, and an image without a directory pointer. Files are
  written on the 35 standard tracks of a 40 track image as well, so the disk
  name and ID that follow the standard BAM entries survive;
- the block API: a `#` channel as a buffer, `U1`/`U2` (whole blocks), and
  `B-R`/`B-P`/`B-W`. `B-R` puts the block into the buffer and starts the
  pointer at 1; `B-P` moves it; `B-W` writes the whole buffer as the block
  with the pointer in its first byte, which is how a reader knows the valid
  bytes, also when the pointer wrapped around;
- the BAM commands `B-A`/`B-F`, where a second `B-A` reports `65,NO BLOCK`
  with the next free block and the free block count in the listing follows;
- the full buffer pool: all five buffers of a 1541 are available, `#4` is
  buffer 4 at `$0700`, five channels get one each and a sixth reports
  `70,NO CHANNEL`. The command channel takes the highest free buffer, so the
  low numbers that programs ask for by name (`#0` and so on) stay free even
  while channel 15 holds one, which is what a game that never sends CLOSE 15
  depends on. The BAM copy lives in emulator state instead of in one of the
  buffers, so no channel can clobber it;
- data bytes from the C64: with ATN released, bytes sent to an open `#`
  channel land in its buffer at the pointer, which is what a program needs
  before it writes the block back with `U2`. The pointer is eight bits wide,
  so more than 256 bytes wrap around to the start of the buffer instead of
  being lost, and a pointer set near the end wraps in the middle of the data
  (`B-P`). The ATN line is bit 3 of `$dd00`
  and the KERNAL asserts it (bit set) for LISTEN, TALK, SECOND and UNLISTEN
  and releases it for the command text and data bytes, so the addressing
  bytes are never mistaken for data. A command on channel 15 still works while
  a buffer channel like `#0` is open, which is the sequence "The Dallas Quest"
  uses (`OPEN 8,8,8,"#0"`, then `U1` and `M-R $0300`); reading one of those
  ATN bytes as data would swallow the whole command and hand the program the
  previous buffer contents instead of the sector;
- `M-W` and `M-R` for the drive's memory, and `26,WRITE PROTECT ON` for a
  read-only image, which keeps working for reads. The data of a memory read
  ends with end-of-data once its count is used up, even while a file is open,
  instead of handing out a byte from behind the buffer or the next block of
  that file;
- the user commands: `U3` to `U8` (`UC` to `UH`) jump into the user buffer at
  $0500 plus three bytes each, which is where uploaded drive code lives, and
  `U9`/`UI`/`U:`/`UJ` reset the drive and report the power-on message
  `73,CBM DOS V2.6 1541,00,00` while keeping the disk inserted. `U+`/`U-`
  (also written `UI+`/`UI-`) switch the serial bus speed and are accepted
  without doing anything. Executed user
  code gets a budget of five million instructions, because it runs inside the
  C64's own execution and a routine that waits for something the drive side
  cannot produce would otherwise hang the emulator. As soon as the code
  touches the drive's own hardware, VIA1 at $1800 (the disk controller) or
  VIA2 at $1c00 (the serial bus), it is stopped at once: those chips are not
  emulated, so a fast loader or a copy protection routine cannot work here.
  Both cases report `74,DRIVE NOT READY,00,00` and log the address and the
  program counter, so software can fall back and the developer can see why;
- `31,SYNTAX ERROR` for unknown and incomplete commands;
- the directory listing, driven over the serial protocol the way the KERNAL
  does it (LISTEN, SECOND, "$", end of name, TALK): the disk name, each file
  with its type, and the free block count decoded from the BAM, which drops by
  21 when a track is marked full. The listing is a BASIC program: its line
  links are followed the way LIST does, the free line carries the count as its
  line number and ends at the program's 00 00 marker;
- `S:` scratches every file that matches one or more comma separated patterns:
  the chain goes back to the BAM, the directory entry is cleared and both are
  written back, and the status reports `01,FILES SCRATCHED,<count>,00` (zero
  for a pattern that matches nothing). `V:` rebuilds the BAM from the actual
  disk contents: the BAM sector and the directory chain count as used, so do
  the blocks of every file chain, and all other blocks are free again; the
  per-track free counts follow, and the disk name and ID in the BAM sector
  are left alone. Both answer `26,WRITE PROTECT ON` on a read-only image;
- `N:` creates a new filesystem. With an ID it does a low level format and
  clears the data area as well; without one only the BAM, the empty first
  directory sector and the name are rewritten and the data stays (a quick
  format). The disk name may contain spaces. `I:` reads the metadata from the
  medium again, so a change made behind the drive's back is picked up; it also
  works on a read-only image and answers `74,DRIVE NOT READY` without a disk;
- reading a file: a single sector, a two sector chain that ends with the byte
  count in its link field, the status $42 and the "62,FILE NOT FOUND,00,00"
  message on the error channel for a name that is not on the disk (messages
  are in the CBM DOS format: code, text, track and sector, without a space
  after the code and 00,00 where no block is involved). The status text ends
  with a carriage return and EOI on it, which is what INPUT# waits for; the
  end of a command or filename and a CLOSE leave the transfer status at zero,
  so the next CHRIN reads the drive instead of returning an empty carriage
  return. The read position is
  part of the channel, so two files can be open and read alternately, the same
  file can be open twice with independent positions, and a directory listing
  keeps its own scan position and line state across other Opens;
- writing a file the way the KERNAL does it (`SAVE`, secondary address 1):
  the name creates the file, the listening data phase fills 254 byte blocks,
  and CLOSE finishes the last block, adds the directory entry and writes the
  BAM back. The chain is checked inside the raw image and read back through
  the drive; 300 bytes take two blocks. Saving over an existing name answers
  `63,FILE EXISTS` and leaves the old file alone, like a real drive; with the
  `@` prefix in the name (`SAVE"@0:NAME",8`) it replaces the entry and frees
  the old chain. A read-only image answers `26,WRITE PROTECT ON`;
- OPEN with the CBM DOS name suffixes: `,P`, `,S` and `,U` select the file
  type, `,R` reads, `,W` writes and `,A` appends at the end of the existing
  chain, on any data channel (`OPEN 2,8,2,"DATA,P,W"`). The suffix is cut
  before the name is looked up; appending past a block boundary allocates the
  next block and the entry keeps its block count. REL files are not modelled
  and answer `31,SYNTAX ERROR`;
- `listnextentry()`, which lists the host directory `Config::PATH` points at;
- without an image the drive reads `.prg` files from that directory. A SAVE
  now writes the same kind of file instead of refusing with DRIVE NOT READY:
  the name is lowercased like on the load side, the load address that the
  KERNAL sends is the first two bytes, and a name that cannot be created
  answers `25,WRITE ERROR`.

The test writes its images and `.prg` files into `c64prgs/` (the directory the
emulator uses) and removes them again at the end.

## The machine: memory map and I/O routing

`c64sys_test` checks the layer between the CPU and everything else. It sets a
whole `C64Sys` up once per test (with the ROMs from `RomSet` and a do-nothing
platform) and inspects what the CPU would see, without running a single
instruction.

Covered:

- the **PLA table** of `$01`: modes 24 to 31 of the C64 bank switching table,
  that is BASIC, KERNAL and character ROM against I/O and the RAM underneath,
  for all eight combinations of CHAREN, HIRAM and LORAM. Note the rule that
  the BASIC ROM stays out when HIRAM is clear, even if LORAM is set;
- the RAM that lives under the I/O window and under the ROMs: a write through
  the window reaches the register, a write with the ROM banked in reaches the
  RAM, and the RAM shows up again once it is banked out;
- the VIC shadows: `$d011` keeps bit 7 in the latch and puts the raster line's
  bit 8 back on a read, `$d012` is only latched, `$d019` clears on a write,
  `$d01e`/`$d01f` clear when they are read, and `$d018` moves the base
  addresses;
- the colour RAM as a 1000 byte area of its own, separate from the RAM;
- writes reaching the SID (registers, volume) and both CIAs (timer latch,
  interrupt flags, the port whose low bits select the VIC bank);
- the ATN line: bit 3 of `$dd00` reaches the drive, set while the KERNAL sends
  the serial bus addressing bytes and clear while data flows. The drive uses
  it to tell a command or filename from a data byte, so the polarity matters:
  with it inverted the second byte of every command is taken for data, the
  command never runs and a block channel keeps the wrong contents;
- the **debugger** (desktop builds only, see `USE_DEBUGGER`): the
  disassembler, the instruction trace with the register state after each
  instruction, single step, pc breakpoints, read/write watchpoints, and the
  request/response channel the REST API uses (it is driven from a second thread
  here, exactly like the HTTP server does it). Also that `peekMem()` leaves the
  collision registers alone where `getMem()` clears them.

The expectations come from the C64 documentation, not from the implementation:
the bank switching table and the register behaviour are the ones a real
machine shows.

## The harness

`tests/TestCpu.h` is a `CPU6502` subclass with 64 KB of flat RAM that runs a
single instruction per call (`step()`), plus accessors for the registers and
flags. It reports the cycles of the last instruction (`cyclesOfLastStep()`),
which is what the 65x02 corpora check.

The CIA needs no harness at all: `checkTimerA()`/`checkTimerB()` take the
elapsed cycles as a parameter and `updateTOD()` is called once per tenth of a
second, so the tests drive the time forward by hand.

## Licence

- `6502_functional_test.bin`: Copyright (C) 2012-2015 Klaus Dormann, GNU
  General Public License version 3 or later.
- `65x02_undocumented.bin`, `65x02_documented.bin`: derived from
  SingleStepTests/65x02, Copyright (c) 2024 Thomas Harte et al, MIT licence.
