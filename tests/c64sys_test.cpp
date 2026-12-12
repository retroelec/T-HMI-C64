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

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "C64Sys.h"
#include "TestPlatform.h"
#include "platform/PlatformManager.h"
#include "roms/basic.h"
#include "roms/charset.h"
#include "roms/kernal.h"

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

// A C64 with 64 KB of RAM and the real ROMs, set up the way reset does it.
struct Machine {
  uint8_t ram[65536];
  C64Sys cpu;

  Machine() {
    memset(ram, 0, sizeof(ram));
    cpu.init(ram, charset_rom);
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
    CHECK(m.cpu.getMem(0x0001) == mode.reg1, "mode %u: $01 read back as $%02x",
          mode.reg1, m.cpu.getMem(0x0001));

    uint8_t a000 = m.cpu.getMem(0xa000);
    if (mode.basic) {
      CHECK(a000 == basic_rom[0],
            "mode %u: $a000 is $%02x, want the BASIC ROM byte $%02x", mode.reg1,
            a000, basic_rom[0]);
    } else {
      CHECK(a000 == 0x11, "mode %u: $a000 is $%02x, want RAM $11", mode.reg1,
            a000);
    }

    uint8_t d000 = m.cpu.getMem(0xd000);
    if (mode.d000 == CHAR_ROM) {
      CHECK(d000 == charset_rom[0],
            "mode %u: $d000 is $%02x, want the character ROM byte $%02x",
            mode.reg1, d000, charset_rom[0]);
    } else if (mode.d000 == IO_REGISTERS) {
      CHECK(d000 == 0x44, "mode %u: $d000 is $%02x, want the VIC register $44",
            mode.reg1, d000);
    } else {
      CHECK(d000 == 0x22, "mode %u: $d000 is $%02x, want RAM $22", mode.reg1,
            d000);
    }

    uint8_t e000 = m.cpu.getMem(0xe000);
    if (mode.kernal) {
      CHECK(e000 == kernal_rom[0],
            "mode %u: $e000 is $%02x, want the KERNAL ROM byte $%02x",
            mode.reg1, e000, kernal_rom[0]);
    } else {
      CHECK(e000 == 0x33, "mode %u: $e000 is $%02x, want RAM $33", mode.reg1,
            e000);
    }
  }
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
  CHECK(m.cpu.getMem(0xa000) == basic_rom[0],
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

int main() {
  printf("C64 memory map\n");

  PlatformManager::initialize(new TestPlatform());

  testPlaTable();
  testRamUnderIo();
  testVicShadows();
  testColorRam();
  testSidRouting();
  testCiaRouting();
  testAtnLine();

  printf("\n%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
