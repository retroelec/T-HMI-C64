/*
 Copyright (C) 2024-2026 retroelec <retroelec42@gmail.com>

 This program is free software; you can redistribute it and/or modify it
 under the terms of the GNU General Public License as published by the
 Free Software Foundation; either version 3 of the License, or (at your
 option) any later version.

 This program is distributed in the hope that it will be useful, but
 WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
 for more details.

 For the complete text of the GNU General Public License see
 http://www.gnu.org/licenses/.
*/

/*
 Checks the C64 memory map and the way the CPU sees the hardware.

     make test

 C64Sys is the layer between the CPU and everything else: it decodes the
 bank switching register at $01 into the PLA configuration, answers reads
 from the ROMs, the I/O registers and the RAM underneath them, and routes
 writes to the VIC, the SID and the CIAs. Nothing here runs the CPU or a
 timer, so the whole file is deterministic.

 The PLA table is the one a real 6502/6510 in a C64 sees, not the one the
 implementation happens to produce: mode 24 to 31 of the C64 bank switching
 table, with CHAREN, HIRAM and LORAM in bits 2, 1 and 0 of $01.
*/

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "C64Sys.h"
#include "TestPlatform.h"
#include "platform/PlatformManager.h"
#include "roms/RomSet.h"

static int checks = 0;
static int failures = 0;

#define CHECK(cond, ...)                                                       \
  do {                                                                         \
    checks++;                                                                  \
    if (!(cond)) {                                                             \
      failures++;                                                              \
      printf("  FAIL %s:%d: ", __FILE__, __LINE__);                            \
      printf(__VA_ARGS__);                                                     \
      printf("\n");                                                            \
    }                                                                          \
  } while (0)

// A C64 with 64 KB of RAM and the ROMs from RomSet, set up the way reset does
// it.
struct Machine {
  uint8_t ram[65536];
  C64Sys cpu;

  Machine() {
    memset(ram, 0, sizeof(ram));
    cpu.init(ram);
  }
};

// What lives at $D000-$DFFF in a given PLA mode.
enum AtD000 { RAM_AT_D000, CHAR_ROM, IO_REGISTERS };

static void testPlaTable() {
  printf("c64sys: the PLA table of $01\n");

  struct Mode {
    uint8_t reg1;
    bool basic;  // $A000-$BFFF
    AtD000 d000; // $D000-$DFFF
    bool kernal; // $E000-$FFFF
  };
  // Modes 24 to 31 of the C64 bank switching table. Note that with HIRAM
  // clear the BASIC ROM stays out as well, even if LORAM is set.
  static const Mode modes[] = {
      {0, false, RAM_AT_D000, false},  // 24: 000, all RAM
      {1, false, CHAR_ROM, false},     // 25: 001
      {2, false, CHAR_ROM, true},      // 26: 010
      {3, true, CHAR_ROM, true},       // 27: 011
      {4, false, RAM_AT_D000, false},  // 28: 100, all RAM
      {5, false, IO_REGISTERS, false}, // 29: 101
      {6, false, IO_REGISTERS, true},  // 30: 110
      {7, true, IO_REGISTERS, true},   // 31: 111, the reset default
  };

  for (const Mode &mode : modes) {
    Machine m;
    // Distinguishable bytes in the RAM that lives underneath the ROMs.
    m.ram[0xa000] = 0x11;
    m.ram[0xd000] = 0x22;
    m.ram[0xe000] = 0x33;
    m.cpu.vic.vicreg[0x00] = 0x44; // what $d000 reads in I/O mode

    m.cpu.setMem(0x0001, mode.reg1);
    CHECK((m.cpu.getMem(0x0001) & 7) == mode.reg1, "mode %u: $01 reads $%02x",
          mode.reg1, m.cpu.getMem(0x0001));

    uint8_t a000 = m.cpu.getMem(0xa000);
    if (mode.basic) {
      CHECK(a000 == RomSet::get().basic()[0],
            "mode %u: $a000 is $%02x, want the BASIC ROM byte $%02x", mode.reg1,
            a000, RomSet::get().basic()[0]);
    } else {
      CHECK(a000 == 0x11, "mode %u: $a000 is $%02x, want RAM $11", mode.reg1,
            a000);
    }

    uint8_t d000 = m.cpu.getMem(0xd000);
    if (mode.d000 == CHAR_ROM) {
      CHECK(d000 == RomSet::get().charset()[0],
            "mode %u: $d000 is $%02x, want the character ROM byte $%02x",
            mode.reg1, d000, RomSet::get().charset()[0]);
    } else if (mode.d000 == IO_REGISTERS) {
      CHECK(d000 == 0x44, "mode %u: $d000 is $%02x, want the VIC register $44",
            mode.reg1, d000);
    } else {
      CHECK(d000 == 0x22, "mode %u: $d000 is $%02x, want RAM $22", mode.reg1,
            d000);
    }

    uint8_t e000 = m.cpu.getMem(0xe000);
    if (mode.kernal) {
      CHECK(e000 == RomSet::get().kernal()[0],
            "mode %u: $e000 is $%02x, want the KERNAL ROM byte $%02x",
            mode.reg1, e000, RomSet::get().kernal()[0]);
    } else {
      CHECK(e000 == 0x33, "mode %u: $e000 is $%02x, want RAM $33", mode.reg1,
            e000);
    }
  }
}

// The 6510 port at $00/$01: the latch keeps every bit as written, the
// direction register in $00 decides which of them reach the pins and the input
// bits are left high. Loaders and copy protection use that to reach the RAM
// under the ROMs while the I/O area stays visible - Buggy Boy writes
// $01 = $34 and then $00 = $22, which leaves mode 5.
static void testCpuPortDdr() {
  printf("c64sys: the 6510 port only passes the bits $00 exposes\n");

  Machine m;
  m.ram[0xa000] = 0x11;
  m.ram[0xe000] = 0x33;
  m.cpu.vic.vicreg[0x00] = 0x44; // what $d000 reads in I/O mode

  // Reset state, the values the KERNAL leaves behind: $01 = $37 on the latch,
  // $00 = $2f as direction, so the three input bits read high.
  CHECK(m.cpu.getMem(0x0000) == 0x2f, "$00 is $%02x, want $2f",
        m.cpu.getMem(0x0000));
  CHECK(m.cpu.getMem(0x0001) == 0xf7, "$01 is $%02x, want $f7",
        m.cpu.getMem(0x0001));
  CHECK(m.cpu.getMem(0xe000) == RomSet::get().kernal()[0],
        "the reset state does not show the KERNAL ROM");

  // The order the game uses: first the latch, then the direction register.
  m.cpu.setMem(0x0001, 0x34);
  CHECK((m.cpu.getMem(0x0001) & 7) == 4,
        "with LORAM still driven the bank is %u, want 4",
        m.cpu.getMem(0x0001) & 7);
  CHECK(m.cpu.getMem(0xe000) == 0x33, "$e000 is $%02x, want RAM $33",
        m.cpu.getMem(0xe000));

  // LORAM and CHAREN become inputs and go high again: mode 5, that is I/O plus
  // the RAM under the ROMs.
  m.cpu.setMem(0x0000, 0x22);
  CHECK((m.cpu.getMem(0x0001) & 7) == 5,
        "after the direction write the bank is %u, want 5",
        m.cpu.getMem(0x0001) & 7);
  CHECK(m.cpu.getMem(0xd000) == 0x44, "$d000 is $%02x, want the VIC register",
        m.cpu.getMem(0xd000));
  CHECK(m.cpu.getMem(0xe000) == 0x33, "$e000 is $%02x, want RAM $33",
        m.cpu.getMem(0xe000));

  // With every bit driven the latch goes through unchanged.
  m.cpu.setMem(0x0000, 0xff);
  m.cpu.setMem(0x0001, 0x34);
  CHECK(m.cpu.getMem(0x0001) == 0x34, "$01 is $%02x, want $34",
        m.cpu.getMem(0x0001));
  CHECK(m.cpu.getMem(0xe000) == 0x33, "mode 4 still has RAM at $e000");
  m.cpu.setMem(0x0001, 0x37);
  CHECK(m.cpu.getMem(0xe000) == RomSet::get().kernal()[0],
        "mode 7 does not bring the KERNAL ROM back");
}

// The emulator answers the IEC routines of the KERNAL itself instead of
// waiting for a serial bus: it intercepts the call before the instruction at
// the entry point runs, and continues where the KERNAL routine would have
// returned to.
static void testFloppyHooks() {
  printf("c64sys: the emulator answers the IEC routines of the KERNAL\n");
  if (!RomSet::get().floppyHooksUsable()) {
    printf("  (no original KERNAL in roms/, the hooks are not armed)\n");
    return;
  }
  Machine m;
  m.cpu.setMem(0x0001, 7); // KERNAL visible, the reset default

  m.cpu.setPC(0xed40); // IECOUT
  m.cpu.executeInstruction();
  CHECK(m.cpu.getPC() == 0xee82, "IECOUT continued at $%04x, want $ee82",
        m.cpu.getPC());

  m.cpu.setPC(0xedcc); // WaitForClock, the wait for the drive is skipped
  m.cpu.executeInstruction();
  CHECK(m.cpu.getPC() == 0xeddb, "WaitForClock continued at $%04x, want $eddb",
        m.cpu.getPC());

  m.cpu.setPC(0xee13); // IECIN
  m.cpu.executeInstruction();
  CHECK(m.cpu.getPC() == 0xee82, "IECIN continued at $%04x, want $ee82",
        m.cpu.getPC());

  // The same address is ordinary RAM while the KERNAL is banked out, and then
  // it has to be executed like any other instruction.
  m.cpu.setMem(0x0001, 0); // all RAM
  m.ram[0xed40] = 0xea;    // nop
  m.cpu.setPC(0xed40);
  m.cpu.executeInstruction();
  CHECK(m.cpu.getPC() == 0xed41,
        "with the KERNAL banked out $ed40 continued at $%04x, want $ed41",
        m.cpu.getPC());
}

static void testRamUnderIo() {
  printf("c64sys: RAM stays under the I/O registers and the ROMs\n");
  Machine m;

  // Write through the I/O window, then look at the RAM underneath.
  m.cpu.setMem(0x0001, 7); // I/O visible
  m.cpu.setMem(0xd020, 0x99);
  CHECK(m.cpu.vic.vicreg[0x20] == 0x99, "the border register got $%02x",
        m.cpu.vic.vicreg[0x20]);
  CHECK(m.ram[0xd020] == 0x00,
        "the I/O write reached the RAM underneath: $%02x", m.ram[0xd020]);

  // With the character ROM banked in, a write goes to the RAM below it.
  m.cpu.setMem(0x0001, 3);
  m.cpu.setMem(0xd020, 0x44);
  CHECK(m.ram[0xd020] == 0x44, "the write did not reach the RAM");

  // All RAM: the same cell is visible again.
  m.cpu.setMem(0x0001, 4);
  CHECK(m.cpu.getMem(0xd020) == 0x44, "$d020 reads $%02x, want $44",
        m.cpu.getMem(0xd020));

  // A write to the RAM under the BASIC ROM shows up once it is banked out.
  m.cpu.setMem(0x0001, 7); // BASIC visible
  m.cpu.setMem(0xa000, 0x77);
  CHECK(m.cpu.getMem(0xa000) == RomSet::get().basic()[0],
        "the write reached the BASIC ROM");
  m.cpu.setMem(0x0001, 0); // all RAM
  CHECK(m.cpu.getMem(0xa000) == 0x77, "$a000 reads $%02x, want the RAM $77",
        m.cpu.getMem(0xa000));
}

static void testVicShadows() {
  printf("c64sys: reads and writes of the VIC registers\n");
  Machine m;
  m.cpu.setMem(0x0001, 7);

  // $d011: bit 7 is latched for the raster compare, the rest is the register,
  // and a read puts the raster line's bit 8 back.
  m.cpu.setMem(0xd011, 0x9b);
  CHECK(m.cpu.vic.latchd011 == 0x9b, "the $d011 latch holds $%02x",
        m.cpu.vic.latchd011);
  CHECK(m.cpu.vic.vicreg[0x11] == 0x1b, "the $d011 register holds $%02x",
        m.cpu.vic.vicreg[0x11]);

  m.cpu.vic.rasterline = 0;
  CHECK(m.cpu.getMem(0xd011) == 0x1b, "$d011 read as $%02x, want $1b",
        m.cpu.getMem(0xd011));
  m.cpu.vic.rasterline = 300;
  CHECK(m.cpu.getMem(0xd011) == 0x9b,
        "$d011 read as $%02x, want $9b with the raster bit set",
        m.cpu.getMem(0xd011));

  // A $d011 write that creates a badline late in a rasterline reaches the VSP
  // logic together with the cycle it was written in.
  m.cpu.vic.rasterline = 48;
  m.cpu.vic.vicreg[0x11] = 0x1a; // DEN, RSEL, YSCROLL 2
  m.cpu.vic.nextRasterline();    // 49: sample DEN
  m.cpu.vic.nextRasterline();    // 50
  m.cpu.vic.nextRasterline();    // 51: first visible line
  m.cpu.numofcycles = 14;        // plus the 6 cycles of DEC $d011
  m.cpu.setMem(0xd011, 0x1b);    // delay 6, fetch window 34
  CHECK(m.cpu.vic.vspShift == 34, "the VSP fetch window is %u, want 34",
        m.cpu.vic.vspShift);

  // A DEN-off play area scroll write (1942-style) is latched for the frame.
  m.cpu.vic.rasterline = 68;
  m.cpu.vic.vicreg[0x11] = 0x1b;
  m.cpu.setMem(0xd011, 0x0a); // YSCROLL 2 plus the coarse bit
  CHECK(m.cpu.vic.vscroll == 0x0a, "the latched scroll is %u, want 10",
        m.cpu.vic.vscroll);
  CHECK(m.cpu.vic.verticalScrollLatched(),
        "the vertical scroll is not latched");

  // $d012 is only latched, the value itself comes from the raster counter.
  m.cpu.setMem(0xd012, 0x64);
  CHECK(m.cpu.vic.latchd012 == 0x64, "the $d012 latch holds $%02x",
        m.cpu.vic.latchd012);
  m.cpu.vic.rasterline = 0x42;
  m.cpu.vic.vicreg[0x12] = 0x42;
  CHECK(m.cpu.getMem(0xd012) == 0x42, "$d012 read as $%02x",
        m.cpu.getMem(0xd012));

  // $d019 clears on a write.
  m.cpu.vic.vicreg[0x19] = 0xff;
  m.cpu.setMem(0xd019, 0x01);
  CHECK(m.cpu.vic.vicreg[0x19] == 0x00, "a write to $d019 left $%02x, want 0",
        m.cpu.vic.vicreg[0x19]);

  // $d01e and $d01f clear when they are read.
  m.cpu.vic.vicreg[0x1e] = 0x03;
  CHECK(m.cpu.getMem(0xd01e) == 0x03, "$d01e read as $%02x",
        m.cpu.getMem(0xd01e));
  CHECK(m.cpu.vic.vicreg[0x1e] == 0, "reading $d01e did not clear it");
  m.cpu.vic.vicreg[0x1f] = 0x81;
  CHECK(m.cpu.getMem(0xd01f) == 0x81, "$d01f read as $%02x",
        m.cpu.getMem(0xd01f));
  CHECK(m.cpu.vic.vicreg[0x1f] == 0, "reading $d01f did not clear it");

  // $d018 reaches the VIC and moves the base addresses.
  m.cpu.setMem(0xd018, 0x1c);
  CHECK(m.cpu.vic.vicreg[0x18] == 0x1c, "the $d018 register holds $%02x",
        m.cpu.vic.vicreg[0x18]);
  CHECK(m.cpu.vic.screenmemstart == 0x0400,
        "the screen memory starts at $%04x, want $0400",
        m.cpu.vic.screenmemstart);
  CHECK(m.cpu.vic.bitmapstart == 0x2000,
        "the bitmap starts at $%04x, want $2000", m.cpu.vic.bitmapstart);
}

static void testColorRam() {
  printf("c64sys: the colour RAM is separate from the RAM\n");
  Machine m;
  m.cpu.setMem(0x0001, 7);

  m.cpu.setMem(0xd800, 0x0a);
  CHECK(m.cpu.vic.colormap[0] == 0x0a, "the colour RAM holds $%02x",
        m.cpu.vic.colormap[0]);
  CHECK(m.ram[0xd800] == 0x00, "the colour write reached the RAM: $%02x",
        m.ram[0xd800]);
  CHECK(m.cpu.getMem(0xd800) == 0x0a, "$d800 reads $%02x, want $0a",
        m.cpu.getMem(0xd800));

  // The colour RAM is 1000 bytes, the last one is at $dbe7.
  m.cpu.setMem(0xdbe7, 0x0b);
  CHECK(m.cpu.vic.colormap[999] == 0x0b, "the last colour cell holds $%02x",
        m.cpu.vic.colormap[999]);
}

static void testSidRouting() {
  printf("c64sys: writes reach the SID\n");
  Machine m;
  m.cpu.setMem(0x0001, 7);

  m.cpu.setMem(0xd400, 0x34); // voice 1 frequency low
  m.cpu.setMem(0xd401, 0x12); // voice 1 frequency high
  CHECK(m.cpu.sid.sidreg[0x00] == 0x34 && m.cpu.sid.sidreg[0x01] == 0x12,
        "the SID registers hold $%02x $%02x", m.cpu.sid.sidreg[0x00],
        m.cpu.sid.sidreg[0x01]);
  CHECK(m.cpu.getMem(0xd400) == 0x34, "$d400 reads $%02x",
        m.cpu.getMem(0xd400));

  m.cpu.setMem(0xd418, 0x0f); // volume and filter mode
  CHECK(std::fabs(m.cpu.sid.c64Volume - 1.0f) < 1e-6f,
        "the volume is %f after a write of $0f", m.cpu.sid.c64Volume);
  m.cpu.setMem(0xd418, 0x08);
  CHECK(std::fabs(m.cpu.sid.c64Volume - 8.0f / 15.0f) < 1e-6f,
        "the volume is %f after a write of $08", m.cpu.sid.c64Volume);
}

static void testCiaRouting() {
  printf("c64sys: writes reach the CIAs\n");
  Machine m;
  m.cpu.setMem(0x0001, 7);

  // CIA 1 timer A latch, read back while the timer is stopped.
  m.cpu.setMem(0xdc04, 0x34);
  m.cpu.setMem(0xdc05, 0x12);
  CHECK(m.cpu.getMem(0xdc04) == 0x34, "$dc04 reads $%02x",
        m.cpu.getMem(0xdc04));
  CHECK(m.cpu.getMem(0xdc05) == 0x12, "$dc05 reads $%02x",
        m.cpu.getMem(0xdc05));

  // $dc0d is the interrupt control register on a write and the pending
  // interrupt flags on a read, which clear themselves.
  m.cpu.cia1.latchdc0d = 0x81;
  CHECK(m.cpu.getMem(0xdc0d) == 0x81, "$dc0d reads $%02x",
        m.cpu.getMem(0xdc0d));
  CHECK(m.cpu.getMem(0xdc0d) == 0x00, "the second read of $dc0d is not clear");

  // CIA 2 port A, whose low two bits also select the VIC bank. The upper
  // bits read back as ones, the low two carry the bank.
  m.cpu.setMem(0xdd02, 0x3f); // all pins as outputs
  m.cpu.setMem(0xdd00, 0x00);
  CHECK((m.cpu.getMem(0xdd00) & 3) == 0, "$dd00 reads $%02x",
        m.cpu.getMem(0xdd00));
  CHECK(m.cpu.vic.vicmem == 0xc000, "bank 0 puts the VIC at $%04x",
        m.cpu.vic.vicmem);
  m.cpu.setMem(0xdd00, 0x03);
  CHECK((m.cpu.getMem(0xdd00) & 3) == 3, "$dd00 reads $%02x",
        m.cpu.getMem(0xdd00));
  CHECK(m.cpu.vic.vicmem == 0x0000, "bank 3 puts the VIC at $%04x",
        m.cpu.vic.vicmem);
}

// The CIA 1 keyboard ports only drive the matrix low on pins configured as
// outputs; input pins float high. River Raid's F1 title key depends on this.
struct FakeKeyboard : KeyboardDriver {
  uint8_t dc00 = 0xff;
  uint8_t dc01 = 0xff;
  void init() override {}
  void scanKeyboard() override {}
  uint8_t getKBCodeDC01() override { return dc01; }
  uint8_t getKBCodeDC00() override { return dc00; }
  uint8_t getShiftctrlcode() override { return 0; }
};

static void testKeyboardMatrixDdr() {
  printf("c64sys: keyboard matrix scans honour the CIA 1 DDR registers\n");
  Machine m;
  m.cpu.setMem(0x0001, 7); // I/O visible

  FakeKeyboard kb;
  kb.dc00 = 0xfe; // column 0 low
  kb.dc01 = 0xef; // row 4 low
  m.cpu.keyboard = &kb;

  // Port A drives the columns, port B reads the rows.
  m.cpu.setMem(0xdc02, 0xff);
  m.cpu.setMem(0xdc03, 0x00);
  m.cpu.setMem(0xdc00, 0xfe);
  CHECK(m.cpu.getMem(0xdc01) == 0xef, "$dc01 reads $%02x, want $ef",
        m.cpu.getMem(0xdc01));
  m.cpu.setMem(0xdc00, 0xfd);
  CHECK(m.cpu.getMem(0xdc01) == 0xff, "$dc01 reads $%02x, want $ff",
        m.cpu.getMem(0xdc01));

  // Reverse direction: port B drives the rows, port A reads the columns.
  m.cpu.setMem(0xdc02, 0x00);
  m.cpu.setMem(0xdc03, 0xff);
  m.cpu.setMem(0xdc01, 0xef);
  CHECK(m.cpu.getMem(0xdc00) == 0xfe, "$dc00 reads $%02x, want $fe",
        m.cpu.getMem(0xdc00));
  m.cpu.setMem(0xdc01, 0xdf);
  CHECK(m.cpu.getMem(0xdc00) == 0xff, "$dc00 reads $%02x, want $ff",
        m.cpu.getMem(0xdc00));

  // A port configured as input must not pull a line low even when its output
  // latch still holds a low value.
  m.cpu.setMem(0xdc02, 0x00);
  m.cpu.setMem(0xdc03, 0x00);
  m.cpu.setMem(0xdc00, 0xfe);
  CHECK(m.cpu.getMem(0xdc01) == 0xff, "$dc01 reads $%02x, want $ff",
        m.cpu.getMem(0xdc01));

  m.cpu.setMem(0xdc02, 0xff);
  m.cpu.setMem(0xdc03, 0x00);
  m.cpu.setMem(0xdc00, 0xff);
  m.cpu.setMem(0xdc01, 0xef);
  CHECK(m.cpu.getMem(0xdc00) == 0xff, "$dc00 reads $%02x, want $ff",
        m.cpu.getMem(0xdc00));
}

// The drive has to tell the serial bus addressing bytes from the data bytes.
// The KERNAL sends LISTEN, TALK, SECOND and UNLISTEN with bit 3 of $dd00 set
// and releases the line (bit 3 clear) for filenames, command texts and the
// bytes of a file that is written.
static void testAtnLine() {
  printf("c64sys: $dd00 bit 3 drives the ATN line\n");

  Machine m;
  m.cpu.setMem(0xdd00, 0x04); // bit 3 clear: ATN released
  CHECK(!m.cpu.floppy.atnAsserted, "a clear bit 3 did not release ATN");
  m.cpu.setMem(0xdd00, 0x0c); // bit 3 set: ATN asserted
  CHECK(m.cpu.floppy.atnAsserted, "a set bit 3 did not assert ATN");
  m.cpu.setMem(0xdd00, 0x0f); // bank 3 stays
  CHECK((m.cpu.getMem(0xdd00) & 3) == 3,
        "the ATN write changed the VIC bank: $dd00 reads $%02x",
        m.cpu.getMem(0xdd00));
}

// The debugger is desktop only (USE_DEBUGGER): disassembler, instruction
// trace, single step, breakpoints and the request/response channel that the
// REST API uses.
#ifdef USE_DEBUGGER
// Runs a debugger request the way the REST API does: from a second thread,
// while this thread plays the emulator thread.
struct DebugReply {
  bool ok = false;
  std::string json;
  std::string data;
  std::string error;
};

static DebugReply dbgCallFull(C64Sys &cpu, const std::string &op,
                              const std::string &args) {
  std::atomic<bool> finished{false};
  DebugReply result;
  std::thread worker([&]() {
    Debugger::Reply reply = cpu.dbg.call(op, args);
    result.ok = reply.ok;
    result.json = reply.json;
    result.data = reply.data;
    result.error = reply.error;
    finished.store(true, std::memory_order_release);
  });
  while (!finished.load(std::memory_order_acquire)) {
    cpu.dbg.pollEmulatorSide();
    std::this_thread::yield();
  }
  worker.join();
  return result;
}

static std::string dbgCall(C64Sys &cpu, const std::string &op,
                           const std::string &args) {
  DebugReply reply = dbgCallFull(cpu, op, args);
  return reply.ok ? reply.json : "ERROR: " + reply.error;
}

// Drives the instruction loop of run() until the debugger stops the cpu.
static bool runUntilStopped(C64Sys &cpu, int maxInstructions) {
  for (int i = 0; i < maxInstructions; i++) {
    if (!cpu.dbg.beforeInstruction(cpu.getPC())) {
      return true;
    }
    cpu.executeInstruction();
  }
  return false;
}

static void testDebugger() {
  printf("c64sys: debugger\n");

  Machine m;
  C64Sys &cpu = m.cpu;
  cpu.setMem(0x0001, 0x37); // all ROMs plus I/O, the reset default

  // lda #$01 / sta $02 / lda $02 / jmp $c000
  cpu.setMem(0xc000, 0xa9);
  cpu.setMem(0xc001, 0x01);
  cpu.setMem(0xc002, 0x85);
  cpu.setMem(0xc003, 0x02);
  cpu.setMem(0xc004, 0xa5);
  cpu.setMem(0xc005, 0x02);
  cpu.setMem(0xc006, 0x4c);
  cpu.setMem(0xc007, 0x00);
  cpu.setMem(0xc008, 0xc0);

  // --- disassembler ---
  CHECK(cpu.dbg.disassemble(0xc000) == "$C000  A9 01    LDA #$01",
        "disassembly is '%s'", cpu.dbg.disassemble(0xc000).c_str());
  CHECK(cpu.dbg.disassemble(0xc002) == "$C002  85 02    STA $02",
        "disassembly is '%s'", cpu.dbg.disassemble(0xc002).c_str());
  CHECK(cpu.dbg.disassemble(0xc006) == "$C006  4C 00 C0 JMP $C000",
        "disassembly is '%s'", cpu.dbg.disassemble(0xc006).c_str());

  // A relative branch has a one byte operand that belongs to the instruction,
  // and its target is relative to the address behind it. Make sure the
  // operand is not taken for an instruction of its own.
  cpu.setMem(0xc020, 0xd0); // bne $c01e
  cpu.setMem(0xc021, 0xfc);
  cpu.setMem(0xc022, 0x30); // bmi $c026
  cpu.setMem(0xc023, 0x02);
  CHECK(cpu.dbg.disassemble(0xc020) == "$C020  D0 FC    BNE $C01E",
        "backward branch is '%s'", cpu.dbg.disassemble(0xc020).c_str());
  CHECK(cpu.dbg.disassemble(0xc022) == "$C022  30 02    BMI $C026",
        "forward branch is '%s'", cpu.dbg.disassemble(0xc022).c_str());

  // --- peekMem must not change emulator state ---
  cpu.vic.vicreg[0x1e] = 0x81;
  CHECK(cpu.peekMem(0xd01e) == 0x81, "peekMem returned $%02x",
        cpu.peekMem(0xd01e));
  CHECK(cpu.vic.vicreg[0x1e] == 0x81, "peekMem cleared the collision register");
  CHECK(cpu.getMem(0xd01e) == 0x81, "getMem returned $%02x",
        cpu.getMem(0xd01e));
  CHECK(cpu.vic.vicreg[0x1e] == 0x00,
        "getMem did not clear the collision register");

  // --- single step ---
  cpu.dbg.reset();
  cpu.setPC(0xc000);
  CHECK(dbgCall(cpu, "debug.step", "{\"count\":4}").find("\"ok\":true") !=
            std::string::npos,
        "debug.step was not accepted");
  CHECK(runUntilStopped(cpu, 16), "the cpu did not stop after four steps");
  // The fourth instruction is the jump back to the start of the program.
  CHECK(cpu.getPC() == 0xc000, "the cpu stopped at %04x", cpu.getPC());
  CHECK(cpu.getA() == 0x01, "the accumulator ended up as $%02x", cpu.getA());
  CHECK(cpu.getCyclesTotal() == 2 + 3 + 3 + 3,
        "four instructions took %u cycles", cpu.getCyclesTotal());

  // --- trace ---
  std::string trace = dbgCall(cpu, "trace.read", "{\"count\":4}");
  CHECK(trace.find("\"total\":4") != std::string::npos, "the trace holds %s",
        trace.c_str());
  CHECK(trace.find("LDA #$01") != std::string::npos,
        "the trace is missing the first instruction: %s", trace.c_str());
  CHECK(trace.find("STA $02") != std::string::npos,
        "the trace is missing the store: %s", trace.c_str());
  CHECK(trace.find("JMP $C000") != std::string::npos,
        "the trace is missing the jump: %s", trace.c_str());

  // --- state ---
  std::string state = dbgCall(cpu, "state", "{}");
  CHECK(state.find("\"halted\":true") != std::string::npos,
        "state does not report the halt: %s", state.c_str());
  CHECK(state.find("\"haltReason\":\"step\"") != std::string::npos,
        "state reports the wrong halt reason: %s", state.c_str());
  CHECK(state.find("$C000  A9 01") != std::string::npos,
        "state does not disassemble the next instruction: %s", state.c_str());
  CHECK(state.find("\"flags\"") != std::string::npos,
        "state does not contain the flags: %s", state.c_str());

  // --- pc breakpoint ---
  CHECK(dbgCall(cpu, "bp.add", "{\"type\":\"pc\",\"value\":49154}")
                .find("\"id\":1") != std::string::npos,
        "the pc breakpoint was not accepted");
  dbgCall(cpu, "debug.run", "{}");
  cpu.setPC(0xc000);
  CHECK(runUntilStopped(cpu, 16), "the pc breakpoint did not stop the cpu");
  CHECK(cpu.getPC() == 0xc002, "the pc breakpoint stopped at %04x",
        cpu.getPC());
  dbgCall(cpu, "bp.clear", "{}");

  // --- write watchpoint ---
  CHECK(dbgCall(cpu, "bp.add", "{\"type\":\"write\",\"value\":2}")
                .find("\"ok\":true") != std::string::npos,
        "the write watchpoint was not accepted");
  dbgCall(cpu, "debug.run", "{}");
  cpu.setPC(0xc000);
  CHECK(runUntilStopped(cpu, 16), "the write watchpoint did not stop the cpu");
  CHECK(cpu.getPC() == 0xc004, "the write watchpoint stopped at %04x",
        cpu.getPC());
  CHECK(cpu.peekMem(0x0002) == 0x01, "$02 holds $%02x", cpu.peekMem(0x0002));
  dbgCall(cpu, "bp.clear", "{}");

  // --- set registers ---
  cpu.dbg.reset();
  cpu.setPC(0xc000);
  std::string regs =
      dbgCall(cpu, "registers.set",
              "{\"pc\":49170,\"a\":66,\"x\":3,\"y\":4,\"sp\":250,"
              "\"p\":241}");
  CHECK(regs.find("\"pc\":49170") != std::string::npos,
        "registers.set reports the pc as %s", regs.c_str());
  CHECK(regs.find("\"a\":66") != std::string::npos,
        "registers.set reports the accumulator as %s", regs.c_str());
  CHECK(cpu.getPC() == 0xc012, "the pc is %04x", cpu.getPC());
  CHECK(cpu.getA() == 66, "the accumulator is %02x", cpu.getA());
  CHECK(cpu.getX() == 3, "the x register is %02x", cpu.getX());
  CHECK(cpu.getY() == 4, "the y register is %02x", cpu.getY());
  CHECK(cpu.getSP() == 250, "the stack pointer is %02x", cpu.getSP());
  CHECK(cpu.getLiveStatus() == 241, "the status register is %02x",
        cpu.getLiveStatus());
  // Only the registers that are given are touched.
  dbgCall(cpu, "registers.set", "{\"y\":9}");
  CHECK(cpu.getY() == 9, "the y register is %02x", cpu.getY());
  CHECK(cpu.getA() == 66, "an omitted register changed the accumulator");
  CHECK(dbgCall(cpu, "registers.set", "{\"pc\":70000}").find("out of range") !=
            std::string::npos,
        "an address out of range was accepted");

  // --- run a number of frames ---
  cpu.dbg.reset();
  cpu.setPC(0xc000);
  cpu.vic.rasterline = 300;
  CHECK(dbgCall(cpu, "debug.frames", "{\"count\":2}").find("\"ok\":true") !=
            std::string::npos,
        "debug.frames was not accepted");
  // The frame length itself is not needed: the request counts the wraps of
  // the rasterline, so the test simulates them instead of running 39000
  // cycles.
  bool frameStop = false;
  for (int i = 0; i < 64; i++) {
    if (!cpu.dbg.beforeInstruction(cpu.getPC())) {
      frameStop = true;
      break;
    }
    cpu.executeInstruction();
    cpu.vic.rasterline = ((i % 8) < 4) ? 305 : 2;
  }
  CHECK(frameStop, "the frame run did not stop the cpu");
  std::string frameState = dbgCall(cpu, "state", "{}");
  CHECK(frameState.find("\"haltReason\":\"frames\"") != std::string::npos,
        "the frame run reported %s", frameState.c_str());
  cpu.dbg.reset();

  // --- memory access through the channel ---
  CHECK(dbgCall(cpu, "mem.write", "{\"addr\":49168,\"data\":[66,67]}")
                .find("\"ok\":true") != std::string::npos,
        "mem.write failed");
  CHECK(dbgCall(cpu, "mem.read", "{\"addr\":49168,\"len\":2}")
                .find("\"data\":[66,67]") != std::string::npos,
        "mem.read did not return what was written");
  CHECK(cpu.getMem(0xc010) == 66, "the write did not reach the bus");
  CHECK(dbgCall(cpu, "mem.read", "{\"addr\":49168,\"len\":2,\"raw\":true}")
                .find("\"data\":[66,67]") != std::string::npos,
        "mem.read with raw=1 did not return what was written");

  // --- snapshot round trip ---
  uint16_t pcBefore = cpu.getPC();
  uint8_t aBefore = cpu.getA();
  uint8_t ramBefore = cpu.peekMem(0xc010);
  VIC::ResumeState vicBefore = cpu.vic.getResumeState();
  uint8_t frameBefore = cpu.vic.getBitmap()[3 * 320 + 7];
  DebugReply saved = dbgCallFull(cpu, "snapshot.save", "{}");
  CHECK(saved.ok, "snapshot.save failed: %s", saved.error.c_str());
  CHECK(saved.data.size() > 130000, "the snapshot is %zu bytes",
        saved.data.size());
  CHECK(std::memcmp(saved.data.data(), "C64SNAP3", 8) == 0,
        "the snapshot magic is wrong");

  cpu.setPC(0x1234);
  cpu.setA(0x77);
  cpu.setMem(0xc010, 0x99);
  // Scratch the parts of the VIC that the CPU cannot reach: the raster
  // position, the badline counters and the sprite DMA latches.
  VIC::ResumeState scratch = vicBefore;
  scratch.rasterline = 123;
  scratch.rc = 5;
  scratch.vcRow = 17;
  scratch.spriteDmaY[2] = 200;
  scratch.spriteDmaPtr[2] = 0x42;
  cpu.vic.setResumeState(scratch);
  cpu.vic.getBitmap()[3 * 320 + 7] = 0x0f;
  DebugReply restored = dbgCallFull(cpu, "snapshot.load", saved.data);
  CHECK(restored.ok, "snapshot.load failed: %s", restored.error.c_str());
  CHECK(cpu.getPC() == pcBefore, "pc after the restore is %04x", cpu.getPC());
  CHECK(cpu.getA() == aBefore, "a after the restore is %02x", cpu.getA());
  CHECK(cpu.peekMem(0xc010) == ramBefore, "ram after the restore is %02x",
        cpu.peekMem(0xc010));
  VIC::ResumeState vicAfter = cpu.vic.getResumeState();
  CHECK(cpu.vic.rasterline == vicBefore.rasterline,
        "the rasterline after the restore is %u, want %u", cpu.vic.rasterline,
        vicBefore.rasterline);
  CHECK(vicAfter.rc == vicBefore.rc && vicAfter.vcRow == vicBefore.vcRow,
        "the badline counters after the restore are %u/%u, want %u/%u",
        vicAfter.vcRow, vicAfter.rc, vicBefore.vcRow, vicBefore.rc);
  CHECK(vicAfter.spriteDmaY[2] == vicBefore.spriteDmaY[2],
        "the sprite DMA line after the restore is %u, want %u",
        vicAfter.spriteDmaY[2], vicBefore.spriteDmaY[2]);
  CHECK(vicAfter.spriteDmaPtr[2] == vicBefore.spriteDmaPtr[2],
        "the sprite pointer after the restore is $%02x, want $%02x",
        vicAfter.spriteDmaPtr[2], vicBefore.spriteDmaPtr[2]);
  CHECK(vicAfter.charsetKind == vicBefore.charsetKind &&
            vicAfter.charsetOffset == vicBefore.charsetOffset,
        "the character base after the restore is kind %u/$%04x, want %u/$%04x",
        vicAfter.charsetKind, vicAfter.charsetOffset, vicBefore.charsetKind,
        vicBefore.charsetOffset);
  CHECK(cpu.vic.getBitmap()[3 * 320 + 7] == frameBefore,
        "the last frame is %u after the restore, want %u",
        cpu.vic.getBitmap()[3 * 320 + 7], frameBefore);

  // A corrupted blob must be rejected before anything is restored.
  std::string corrupted = saved.data;
  corrupted[200] = static_cast<char>(corrupted[200] ^ 0x5a);
  cpu.setMem(0xc010, 0x99);
  DebugReply rejected = dbgCallFull(cpu, "snapshot.load", corrupted);
  CHECK(!rejected.ok, "a corrupted snapshot was accepted");
  CHECK(cpu.peekMem(0xc010) == 0x99, "a corrupted snapshot changed the ram");
  DebugReply tooShort = dbgCallFull(cpu, "snapshot.load", "C64SNAP3");
  CHECK(!tooShort.ok, "a truncated snapshot was accepted");
}
#endif // USE_DEBUGGER

int main() {
  printf("C64 memory map\n");
  PlatformManager::initialize(new TestPlatform());
  // the tests run in their own directory, the ROMs (if the user provided some)
  // are one level up
  RomSet::get().setDirectory("../roms/");

  testPlaTable();
  testCpuPortDdr();
  testRamUnderIo();
  testFloppyHooks();
  testVicShadows();
  testColorRam();
  testSidRouting();
  testCiaRouting();
  testKeyboardMatrixDdr();
  testAtnLine();
#ifdef USE_DEBUGGER
  testDebugger();
#endif

  printf("\n%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
