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
 Checks what the VIC actually renders into its 320x200 frame buffer.

     make test

 Every other check of the picture compares one build with another, which can
 only say that something changed. These tests set the machine up by hand and
 assert the pixels that follow from the VIC's own rules: text mode, the
 bitmap modes, multicolor, extended background colour, scrolling, sprites,
 the collision registers and the border.

 They assert colour indices, not RGB values, so a palette change cannot make a
 correct renderer look broken.

 The frame is produced the way the emulator drives it: one nextRasterline()
 and one drawRasterline() per line, so the border timing, the badline bursts
 and the sprite DMA cycles are all exercised.
*/

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "TestPlatform.h"
#include "VIC.h"
#include "platform/PlatformManager.h"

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

// Register shortcuts.
static const uint8_t D011 = 0x11; // control 1: RSEL, DEN, BMM, ECM
static const uint8_t D016 = 0x16; // control 2: CSEL, MCM, scroll x
static const uint8_t D018 = 0x18; // memory pointers: screen and bitmap base
static const uint8_t D020 = 0x20; // border colour
static const uint8_t D021 = 0x21; // background colour 0
static const uint8_t D022 = 0x22; // background colour 1 / MC colour
static const uint8_t D023 = 0x23; // background colour 2 / MC colour
static const uint8_t D024 = 0x24; // background colour 3

static const uint16_t SCREEN = 0x0400;      // screen RAM start
static const uint16_t BITMAP = 0x2000;      // bitmap start
static const uint16_t SPRITE_PTRS = 0x07f8; // start of the 8 sprite pointers

// A headless VIC with 64 KB of RAM and a synthetic character generator. Only
// initMemory() is used, so no display is created.
struct Machine {
  VIC vic;
  uint8_t ram[65536];
  uint8_t charset[4096];

  Machine() {
    memset(ram, 0, sizeof(ram));
    memset(charset, 0, sizeof(charset));
    vic.initMemory(ram, charset);
    vic.charset = charset;
    vic.chrom = charset;
    vic.bitmapstart = BITMAP;
    vic.screenmemstart = SCREEN;
    vic.vicmem = 0;
  }

  // Renders one complete frame the way the emulator does.
  void renderFrame() {
    vic.rasterline = 0;
    for (int i = 0; i < 312; i++) {
      vic.nextRasterline();
      vic.drawRasterline();
    }
  }

  uint8_t px(int x, int y) { return vic.getBitmap()[y * 320 + x]; }

  // Compares one screen row of eight pixels with the expected colours.
  void expectGlyph(int x, int y, const uint8_t *want, const char *what) {
    for (int i = 0; i < 8; i++) {
      CHECK(px(x + i, y) == want[i], "%s: pixel (%d,%d) is %u, want %u", what,
            x + i, y, px(x + i, y), want[i]);
    }
  }
};

static void testTextMode() {
  printf("vic: text mode draws the glyph with its own colours\n");
  Machine m;

  // Character 1 has bit 7 and bit 0 set on its first row.
  m.charset[8 * 1 + 0] = 0x81;
  m.ram[SCREEN] = 1;
  m.vic.colormap[0] = 2;
  m.vic.vicreg[D021] = 6;

  m.renderFrame();

  const uint8_t want[8] = {2, 6, 6, 6, 6, 6, 6, 2};
  m.expectGlyph(0, 0, want, "character 1, row 0");

  // The rest of the row is background.
  CHECK(m.px(8, 0) == 6, "the second cell is %u, want the background 6",
        m.px(8, 0));
  CHECK(m.px(319, 0) == 6, "the last pixel is %u, want the background 6",
        m.px(319, 0));

  // Row 1 belongs to the second character row, which is empty.
  CHECK(m.px(0, 8) == 6, "row 8 is %u, want the background 6", m.px(0, 8));
}

static void testBorderFillsTheFrame() {
  printf("vic: without DEN every row is filled with the border colour\n");
  Machine m;

  m.vic.vicreg[D011] = 0x0b; // DEN clear
  m.vic.vicreg[D020] = 9;
  m.vic.vicreg[D021] = 6;
  m.renderFrame();

  for (int y = 0; y < 200; y += 17) {
    for (int x = 0; x < 320; x += 37) {
      CHECK(m.px(x, y) == 9, "pixel (%d,%d) is %u, want the border 9", x, y,
            m.px(x, y));
    }
  }
}

static void testThirtyEightColumns() {
  printf("vic: with CSEL clear the sides show the border\n");
  Machine m;

  m.vic.vicreg[D016] = 0xc0; // CSEL clear: 38 columns
  m.vic.vicreg[D020] = 9;
  m.vic.vicreg[D021] = 6;
  // In 38 column mode the VIC still fetches 40 characters, but the border
  // covers the first and the last one.
  m.charset[8 * 1 + 0] = 0xff; // a solid block
  for (int cell = 0; cell < 40; cell++) {
    m.ram[SCREEN + cell] = 1;
    m.vic.colormap[cell] = 2;
  }
  m.renderFrame();

  CHECK(m.px(0, 0) == 9, "the left border is %u, want 9", m.px(0, 0));
  CHECK(m.px(7, 0) == 9, "the left border is %u at x=7, want 9", m.px(7, 0));
  CHECK(m.px(8, 0) == 2, "the first display pixel is %u, want 2", m.px(8, 0));
  CHECK(m.px(311, 0) == 2, "the last display pixel is %u, want 2",
        m.px(311, 0));
  CHECK(m.px(312, 0) == 9, "the right border is %u, want 9", m.px(312, 0));
  CHECK(m.px(319, 0) == 9, "the right border is %u at x=319, want 9",
        m.px(319, 0));
}

static void testHorizontalScroll() {
  printf("vic: the horizontal scroll shifts the picture to the right\n");
  Machine m;

  m.vic.vicreg[D016] = 0xc8 | 3; // 40 columns, scroll 3
  m.charset[8 * 1 + 0] = 0x81;
  m.ram[SCREEN] = 1;
  m.vic.colormap[0] = 2;
  m.vic.vicreg[D021] = 6;
  m.renderFrame();

  CHECK(m.px(0, 0) == 6, "the first pixel is %u, want the background 6",
        m.px(0, 0));
  CHECK(m.px(2, 0) == 6, "pixel 2 is %u, want the background 6", m.px(2, 0));
  CHECK(m.px(3, 0) == 2, "the glyph starts at 3, pixel 3 is %u", m.px(3, 0));
  CHECK(m.px(10, 0) == 2, "the glyph ends at 10, pixel 10 is %u", m.px(10, 0));
}

// VSP (DMA delay): a $d011 write that starts a badline in the middle of a
// rasterline shifts the screen fetch by one character per cycle after cycle
// 14. The screen then shows the video matrix from a different starting point;
// the content moves to the right, the fetch window to the left.
static void testVsp() {
  printf("vic: a mid-line $d011 write shifts the screen fetch (VSP)\n");
  Machine m;

  m.vic.vicreg[D016] = 0x18; // 40 columns, standard text
  m.vic.vicreg[D021] = 0;
  m.charset[8 * 1 + 0] = 0xff;
  m.charset[8 * 1 + 1] = 0xff;
  m.charset[8 * 1 + 2] = 0xff;
  m.charset[8 * 1 + 3] = 0xff;
  m.charset[8 * 1 + 4] = 0xff;
  m.charset[8 * 1 + 5] = 0xff;
  m.charset[8 * 1 + 6] = 0xff;
  m.charset[8 * 1 + 7] = 0xff;
  // Fetch window starts at cell 34 after a delay of 6 characters. Cell 34 is
  // visible at x=0, the wrapped cell 73 (row 1, column 33) at the right edge.
  m.ram[SCREEN + 34] = 1;
  m.vic.colormap[34] = 2;
  m.ram[SCREEN + 73] = 1;
  m.vic.colormap[73] = 4;

  // Walk to the first visible rasterline (51, 25 row mode) with YSCROLL 2 so
  // that the write to YSCROLL 3 creates a new badline on that line.
  m.vic.rasterline = 48;
  m.vic.vicreg[D011] = 0x1a;       // DEN, RSEL, YSCROLL 2
  m.vic.nextRasterline();          // 49: sample DEN
  m.vic.nextRasterline();          // 50
  m.vic.nextRasterline();          // 51: display starts, lineStart is YSCROLL 2
  m.vic.writeD011(0x1a, 0x1b, 20); // delay 6, window 34
  m.vic.vicreg[D011] = 0x1b;
  CHECK(m.vic.vspShift == 34, "the VSP shift is %u, want 34", m.vic.vspShift);
  m.vic.drawRasterline();

  CHECK(m.px(0, 0) == 2, "cell 34 is at x=0, pixel is %u, want 2", m.px(0, 0));
  CHECK(m.px(8, 0) == 0, "cell 35 is empty, pixel is %u, want 0", m.px(8, 0));
  CHECK(m.px(312, 0) == 4, "the fetch wraps into row 1, pixel is %u, want 4",
        m.px(312, 0));
  CHECK(m.px(319, 0) == 4, "the wrapped cell fills x=319, pixel is %u, want 4",
        m.px(319, 0));

  // A write outside the DMA delay window or a write that does not create a
  // new badline must not move the screen.
  Machine n;
  n.vic.vicreg[D016] = 0x18;
  n.vic.rasterline = 48;
  n.vic.vicreg[D011] = 0x1a;
  n.vic.nextRasterline();
  n.vic.nextRasterline();
  n.vic.nextRasterline();          // 51
  n.vic.writeD011(0x1a, 0x1b, 10); // too early
  CHECK(n.vic.vspShift == 0, "an early write shifts by %u, want 0",
        n.vic.vspShift);
  n.vic.writeD011(0x1a, 0x1b, 60); // too late
  CHECK(n.vic.vspShift == 0, "a late write shifts by %u, want 0",
        n.vic.vspShift);

  // VSP lasts for one frame.
  m.vic.rasterline = 311;
  m.vic.nextRasterline(); // wraps to 0
  CHECK(m.vic.vspShift == 0, "the shift is %u after the frame, want 0",
        m.vic.vspShift);
}

// The VSP fetch offset must not jump when the cycle of the $d011 write jumps:
// games patch their delay loop to compensate the sprite DMA cycle stealing,
// and the rasterline based emulation can push that write just before the
// hardware's delay window. The offset of the previous frame is kept then;
// one character steps stay untouched, and a program that repositions the
// screen after a frame without VSP is not restricted.
static void testVspTimingCorrections() {
  printf("vic: the VSP offset stays stable when the write timing jumps\n");
  Machine m;
  m.vic.vicreg[D016] = 0x18;

  auto walk = [&m](uint8_t cycle) {
    // Raster 51 (YSCROLL 3) is not a badline at the start of the line
    // (YSCROLL 0), so the write creates it. Line 50 is no badline either.
    m.vic.rasterline = 48;
    m.vic.vicreg[D011] = 0x18; // DEN, RSEL, YSCROLL 0
    m.vic.nextRasterline();    // 49: sample DEN
    m.vic.nextRasterline();    // 50
    m.vic.nextRasterline();    // 51: lineStart is YSCROLL 0
    m.vic.writeD011(0x18, 0x1b, cycle);
  };
  auto nextFrame = [&m]() {
    m.vic.rasterline = 311;
    m.vic.nextRasterline(); // wraps to 0
  };

  // cycle 16 gives a delay of 2, i.e. an offset of 38.
  walk(16);
  CHECK(m.vic.vspShift == 38, "the first frame shifts by %u, want 38",
        m.vic.vspShift);
  nextFrame();

  // cycle 13 would give 1 (37 characters away); that is a timing glitch and
  // must not move the picture.
  walk(13);
  CHECK(m.vic.vspShift == 38, "a 37 character jump shifts by %u, want 38",
        m.vic.vspShift);
  nextFrame();

  // One character further is a normal scroll step and is kept.
  walk(15);
  CHECK(m.vic.vspShift == 39, "a one character step shifts by %u, want 39",
        m.vic.vspShift);
  nextFrame();

  // A write just before the window (cycle 12) is the patched delay loop
  // landing early; the previous offset is kept instead of dropping it.
  walk(12);
  CHECK(m.vic.vspShift == 39, "an early write keeps %u, want 39",
        m.vic.vspShift);
  m.vic.writeD011(0x1b, 0x18, 18); // restore YSCROLL: no second shift
  CHECK(m.vic.vspShift == 39, "the restoring write shifts by %u, want 39",
        m.vic.vspShift);

  // A frame without VSP clears the reference, so a repositioning afterwards
  // is not restricted.
  nextFrame(); // remembers 39
  nextFrame(); // frame without a write
  walk(12);    // early write, but nothing to keep
  CHECK(m.vic.vspShift == 0, "a fresh early write shifts by %u, want 0",
        m.vic.vspShift);

  // The VIC cycle counter keeps running while the CPU is stalled by a sprite
  // in the previous line. The handler chain runs across that stall, so the
  // write reaches the VIC two cycles later (cycle 13 becomes 15 -> offset
  // 39 instead of being rejected or clamped).
  Machine s;
  s.vic.vicreg[D016] = 0x18;
  s.vic.rasterline = 48;
  s.vic.vicreg[D011] = 0x18;
  s.vic.nextRasterline();          // 49
  s.vic.nextRasterline();          // 50
  s.vic.nextRasterline();          // 51
  s.vic.writeD011(0x18, 0x1b, 16); // first frame: 38
  s.vic.rasterline = 311;
  s.vic.nextRasterline();
  s.vic.vicreg[0x15] = 0x01; // sprite 0 enabled
  s.vic.vicreg[0x01] = 49;   // starts at raster 49 and is active for 21 lines
  s.vic.rasterline = 48;
  s.vic.vicreg[D011] = 0x18;
  s.vic.nextRasterline();          // 49: sprite active, steal 2
  s.vic.nextRasterline();          // 50: sprite active, steal 2
  s.vic.nextRasterline();          // 51: previous line stole 2
  s.vic.writeD011(0x18, 0x1b, 13); // 13 + 2 = 15, delay 1, offset 39
  CHECK(s.vic.vspShift == 39, "the sprite stall shifts by %u, want 39",
        s.vic.vspShift);
}

// A game can write the play area's 4 bit vertical scroll position (YSCROLL
// plus bit 3 as the coarse step) to $d011 in the middle of the frame with the
// display off, and clear RSEL a few lines later. The coarse bit has to stay in
// effect for the play area; only the border follows the later RSEL change.
static void testVerticalScrollLatch() {
  printf("vic: a play area $d011 scroll is latched for the frame\n");
  Machine m;

  m.vic.vicreg[D016] = 0x18; // 40 columns, standard text
  m.vic.vicreg[D021] = 0;
  for (int row = 0; row < 8; row++) {
    m.charset[8 * 1 + row] = 0xff; // solid block, screen code 1
  }
  m.ram[SCREEN + 0 * 40] = 1; // row 0, used before the split
  m.vic.colormap[0 * 40] = 4;
  m.ram[SCREEN + 1 * 40] = 1; // row 1: HUD row, must not enter the play area
  m.vic.colormap[1 * 40] = 1;
  m.ram[SCREEN + 2 * 40] = 1; // row 2: latched scroll 10 -> deltay 7
  m.vic.colormap[2 * 40] = 2;
  m.ram[SCREEN + 3 * 40] = 1; // row 3: without the latch / d011 2
  m.vic.colormap[3 * 40] = 3;
  m.ram[SCREEN + 4 * 40] = 1; // row 4: not used by the latched scroll
  m.vic.colormap[4 * 40] = 5;

  // Walk to the first visible line with the normal $1b value.
  m.vic.rasterline = 48;
  m.vic.vicreg[D011] = 0x1b; // DEN, RSEL, YSCROLL 3
  m.vic.nextRasterline();    // 49
  m.vic.nextRasterline();    // 50
  m.vic.nextRasterline();    // 51
  m.vic.drawRasterline();
  CHECK(m.px(0, 0) == 4, "before the split row 0 is visible, pixel is %u",
        m.px(0, 0));

  // The play area write at line 68: YSCROLL 2 and bit 3 set, display off.
  m.vic.rasterline = 68;
  m.vic.writeD011(0x1b, 0x0a, 20);
  m.vic.vicreg[D011] = 0x0a;
  CHECK(m.vic.vscroll == 0x0a, "the latched scroll is %u, want 10",
        m.vic.vscroll);
  CHECK(m.vic.verticalScrollLatched(), "the vertical scroll is not latched");

  // The first play rasterline is one row below the HUD even though the fine
  // scroll would pull screen row 1 in.
  m.vic.rasterline = 68;
  m.vic.drawRasterline();
  CHECK(m.px(0, 17) == 2, "the play area starts at row 2, pixel is %u",
        m.px(0, 17));

  // At line 76 the game clears RSEL only. The latched scroll must survive,
  // so row 2 is still displayed at y=25 (deltay 7).
  m.vic.writeD011(0x0a, 0x02, 20);
  m.vic.vicreg[D011] = 0x02;
  CHECK(m.vic.vscroll == 0x0a, "the RSEL clear changed the scroll to %u",
        m.vic.vscroll);
  m.vic.rasterline = 76;
  m.vic.drawRasterline();
  CHECK(m.px(0, 25) == 2, "the latched play area shows row 2, pixel is %u",
        m.px(0, 25));

  m.vic.rasterline = 84;
  m.vic.drawRasterline();
  CHECK(m.px(0, 33) == 3, "row 3 follows at y=33, pixel is %u", m.px(0, 33));

  // A DEN-on write (SMB64's VSP) must not latch a vertical scroll.
  Machine n;
  n.vic.rasterline = 48;
  n.vic.vicreg[D011] = 0x1b;
  n.vic.nextRasterline();
  n.vic.nextRasterline();
  n.vic.nextRasterline(); // 51
  n.vic.rasterline = 68;
  n.vic.writeD011(0x1b, 0x1a, 20); // DEN on, YSCROLL 2
  CHECK(!n.vic.verticalScrollLatched(),
        "a DEN-on write latched the vertical scroll");
  CHECK(n.vic.vscroll == 3, "a DEN-on write changed vscroll to %u",
        n.vic.vscroll);

  // The latch lasts one frame.
  m.vic.rasterline = 311;
  m.vic.nextRasterline();
  CHECK(!m.vic.verticalScrollLatched(), "the latch survived the frame");
}

// Idle rasterlines (badlines suppressed, e.g. by FLD) draw the ghost byte
// through drawByteStdData(), which advances the collision map's xp. It has to
// start at 0 for every rasterline; otherwise it walks through the rest of the
// VIC object and overwrites the display/colormap pointers.
static void testIdleLinesKeepCollisionBufferInBounds() {
  printf("vic: idle rasterlines reset the collision map position\n");
  Machine m;
  m.vic.vicreg[D016] = 0x18;
  m.vic.vicreg[D021] = 0;

  m.vic.rasterline = 48;
  m.vic.vicreg[D011] = 0x1b;
  m.vic.nextRasterline(); // 49: sample DEN
  m.vic.nextRasterline(); // 50
  m.vic.nextRasterline(); // 51: badline
  m.vic.drawRasterline();

  uint8_t *colormap = m.vic.colormap;
  DisplayDriver *display = m.vic.display;

  // Keep YSCROLL out of step with every following rasterline, so no new
  // badline starts. After the badline burst runs out, the VIC draws idle
  // lines.
  for (int r = 52; r < 90; r++) {
    m.vic.vicreg[D011] = 0x18 | ((r + 1) & 7); // DEN, RSEL, wrong YSCROLL
    m.vic.rasterline = r - 1;
    m.vic.nextRasterline();
    m.vic.drawRasterline();
  }

  CHECK(m.vic.colormap == colormap, "the idle lines overwrote colormap (%p)",
        (void *)m.vic.colormap);
  CHECK(m.vic.display == display, "the idle lines overwrote display (%p)",
        (void *)m.vic.display);
}

// $d018 chooses the screen base with bits 4-7, the character base with bits
// 1-3 but the bitmap base with bit 3 alone. Games like Dallas Quest set bits 1
// and 2 as well, so a decoder that mixes them up reads the bitmap 8 KB off.
static void testBaseAddressesFollowD018() {
  printf("vic: $d018 selects the bitmap bank by bit 3 only\n");
  Machine m;

  // $1c: screen $0400, bitmap $2000, bits 1 and 2 of $d018 also set.
  m.vic.vicreg[D018] = 0x1c;
  m.vic.adaptBaseAddrs(false);
  CHECK(m.vic.screenmemstart == 0x0400, "screen start is %04x, want 0400",
        m.vic.screenmemstart);
  CHECK(m.vic.bitmapstart == 0x2000, "bitmap start is %04x, want 2000",
        m.vic.bitmapstart);

  // The decoded base has to be in place before BMM is switched on: Ghosts'n
  // Goblins writes $d018 in text mode and only sets $d011 later.
  m.vic.vicreg[D011] = 0x3b; // BMM, DEN, RSEL
  m.ram[BITMAP] = 0xf0;
  m.ram[SCREEN] = 0x21; // foreground 2, background 1
  m.renderFrame();

  const uint8_t want[8] = {2, 2, 2, 2, 1, 1, 1, 1};
  m.expectGlyph(0, 0, want, "bitmap at $2000 after switching to BMM");

  // $12: screen $0400 but bitmap $0000 - bit 3 is clear, bit 1 is not.
  m.vic.vicreg[D018] = 0x12;
  m.vic.adaptBaseAddrs(false);
  CHECK(m.vic.screenmemstart == 0x0400, "screen start is %04x, want 0400",
        m.vic.screenmemstart);
  CHECK(m.vic.bitmapstart == 0x0000, "bitmap start is %04x, want 0000",
        m.vic.bitmapstart);
}

static void testStandardBitmapMode() {
  printf("vic: hires bitmap takes its two colours from the screen RAM\n");
  Machine m;

  m.vic.vicreg[D011] = 0x3b; // BMM set
  m.vic.vicreg[D016] = 0xc8; // hires, 40 columns
  m.ram[BITMAP] = 0xf0;      // first four pixels set
  m.ram[SCREEN] = 0x21;      // foreground 2, background 1
  m.renderFrame();

  const uint8_t want[8] = {2, 2, 2, 2, 1, 1, 1, 1};
  m.expectGlyph(0, 0, want, "hires bitmap");

  // The second cell has its own colour byte and eight bitmap bytes.
  m.ram[BITMAP + 8] = 0xff;
  m.ram[SCREEN + 1] = 0x60;
  m.renderFrame();
  CHECK(m.px(8, 0) == 6, "the second cell is %u, want its foreground 6",
        m.px(8, 0));
}

static void testMulticolorBitmapMode() {
  printf("vic: multicolor bitmap maps each bit pair to one of four colours\n");
  Machine m;

  m.vic.vicreg[D011] = 0x3b; // BMM set
  m.vic.vicreg[D016] = 0xd8; // MCM set, 40 columns
  m.ram[BITMAP] = 0x1b;      // pairs 00 01 10 11
  m.ram[SCREEN] = 0x2a;      // pair colours: 2 and $a
  m.vic.colormap[0] = 0x03;  // pair colour 3
  m.vic.vicreg[D021] = 1;
  m.renderFrame();

  const uint8_t want[8] = {1, 1, 2, 2, 10, 10, 3, 3};
  m.expectGlyph(0, 0, want, "multicolor bitmap");
}

static void testMulticolorTextMode() {
  printf("vic: multicolor text uses the colour RAM's low three bits\n");
  Machine m;

  m.vic.vicreg[D016] = 0xd8; // MCM set, 40 columns
  m.charset[8 * 1 + 0] = 0x1b;
  m.ram[SCREEN] = 1;
  m.vic.colormap[0] = 0x08 | 3; // bit 3 set: this character is multicolor
  m.vic.vicreg[D021] = 1;
  m.vic.vicreg[D022] = 2;
  m.vic.vicreg[D023] = 4;
  m.renderFrame();

  const uint8_t want[8] = {1, 1, 2, 2, 4, 4, 3, 3};
  m.expectGlyph(0, 0, want, "multicolor text");

  // Without bit 3 the same character is a normal hires glyph.
  m.vic.colormap[0] = 5;
  m.renderFrame();
  const uint8_t hires[8] = {1, 1, 1, 5, 5, 1, 5, 5};
  m.expectGlyph(0, 0, hires, "hires text with MCM enabled");
}

static void testExtendedBackgroundColour() {
  printf("vic: extended background colour takes it from the character index\n");
  Machine m;

  m.vic.vicreg[D011] = 0x5b; // ECM set
  m.vic.vicreg[D016] = 0xc8;
  m.charset[8 * 0 + 0] = 0x80; // character index 0 after masking
  m.ram[SCREEN] = 0x40;        // 01xxxxxx: background colour 1
  m.vic.colormap[0] = 2;
  m.vic.vicreg[D021] = 1;
  m.vic.vicreg[D022] = 4;
  m.vic.vicreg[D023] = 5;
  m.vic.vicreg[D024] = 6;
  m.renderFrame();

  const uint8_t want[8] = {2, 4, 4, 4, 4, 4, 4, 4};
  m.expectGlyph(0, 0, want, "extended background colour");
}

static void testSprite() {
  printf("vic: a sprite is drawn at its position with its own colour\n");
  Machine m;

  m.vic.vicreg[0x15] = 0x01; // enable sprite 0
  m.vic.vicreg[0x00] = 24;   // x = 24 - 24 = 0
  m.vic.vicreg[0x01] = 50;   // y = 50, the first bitmap row
  m.vic.vicreg[0x27] = 3;    // sprite 0 colour
  m.ram[SPRITE_PTRS] = 1;    // sprite data at $0040
  for (int i = 0; i < 3; i++) {
    m.ram[0x40 + i] = 0xff; // the first data row is a solid block
  }
  m.ram[SCREEN] = 0x20; // spaces behind it
  m.vic.vicreg[D021] = 6;
  m.renderFrame();

  for (int x = 0; x < 24; x++) {
    CHECK(m.px(x, 0) == 3, "sprite pixel (%d,0) is %u, want 3", x, m.px(x, 0));
  }
  CHECK(m.px(24, 0) == 6, "the pixel behind the sprite is %u, want 6",
        m.px(24, 0));
  CHECK(m.px(0, 1) == 6, "sprite row 1 is %u, want the background 6",
        m.px(0, 1));
  // The second data row is empty.
  CHECK(m.px(0, 21) == 6, "the row after the sprite is %u, want 6",
        m.px(0, 21));
}

static void testSpriteCollisions() {
  printf("vic: sprite collisions set the collision registers\n");
  Machine m;

  // Two sprites at the same place collide with each other.
  m.vic.vicreg[0x15] = 0x03;
  m.vic.vicreg[0x00] = 24;
  m.vic.vicreg[0x01] = 50;
  m.vic.vicreg[0x02] = 24;
  m.vic.vicreg[0x03] = 50;
  m.ram[SPRITE_PTRS] = 1;
  m.ram[SPRITE_PTRS + 1] = 2;
  for (int i = 0; i < 3; i++) {
    m.ram[0x40 + i] = 0xff;
    m.ram[0x80 + i] = 0xff;
  }
  m.renderFrame();
  CHECK((m.vic.vicreg[0x1e] & 0x03) == 0x03,
        "the sprite collisions are $%02x, want bits 0 and 1",
        m.vic.vicreg[0x1e]);

  // A sprite over a foreground pixel collides with the graphics.
  Machine g;
  g.vic.vicreg[0x15] = 0x01;
  g.vic.vicreg[0x00] = 24;
  g.vic.vicreg[0x01] = 50;
  g.vic.vicreg[0x27] = 3;
  g.ram[SPRITE_PTRS] = 1;
  for (int i = 0; i < 3; i++) {
    g.ram[0x40 + i] = 0xff;
  }
  g.charset[1 * 8 + 0] = 0xff; // a solid block behind the sprite
  g.ram[SCREEN] = 1;
  g.vic.colormap[0] = 2;
  g.vic.vicreg[D021] = 6;
  g.renderFrame();
  CHECK((g.vic.vicreg[0x1f] & 0x01) != 0,
        "the sprite/background collision is $%02x, want bit 0",
        g.vic.vicreg[0x1f]);
}

static void testMulticolorCollisionIgnoresPair01() {
  printf("vic: multicolor 01 counts as background for collisions\n");
  // In the multicolor modes only the bit pairs 10 and 11 are foreground.
  // 01 ($D022) is background like 00 ($D021): it paints, but neither the
  // sprite priority nor the sprite/background collision sees it.
  struct Case {
    uint8_t glyph;
    bool foreground;
    uint8_t colour;
  };
  static const Case cases[] = {
      {0x40, false, 2}, // pair 01 -> $D022
      {0x80, true, 3},  // pair 10 -> $D023
      {0xc0, true, 1},  // pair 11 -> colour RAM
      {0x00, false, 6}, // pair 00 -> $D021
  };
  for (const Case &c : cases) {
    Machine m;
    m.vic.vicreg[0x15] = 0x01;
    m.vic.vicreg[0x00] = 24; // screen x = 0
    m.vic.vicreg[0x01] = 50; // first row
    m.vic.vicreg[0x27] = 3;
    m.ram[SPRITE_PTRS] = 1;
    m.ram[0x40] = 0x80; // only the leftmost sprite pixel, over pixel 0
    m.charset[8 * 1 + 0] = c.glyph;
    m.ram[SCREEN] = 1;
    m.vic.colormap[0] = 0x09; // bit 3 set -> multicolor, colour 1
    m.vic.vicreg[D011] = 0x1b;
    m.vic.vicreg[D016] = 0x18; // multicolor text, 40 columns, no scroll
    m.vic.vicreg[D021] = 6;
    m.vic.vicreg[D022] = 2;
    m.vic.vicreg[D023] = 3;
    m.renderFrame();
    // The sprite pixel sits on pixel 0; pixel 1 still shows the glyph.
    CHECK(m.px(1, 0) == c.colour, "glyph $%02x pixel is %u, want %u", c.glyph,
          m.px(1, 0), c.colour);
    if (c.foreground) {
      CHECK((m.vic.vicreg[0x1f] & 0x01) != 0,
            "glyph $%02x did not collide with the sprite", c.glyph);
    } else {
      CHECK((m.vic.vicreg[0x1f] & 0x01) == 0,
            "background glyph $%02x collided, $%02x", c.glyph,
            m.vic.vicreg[0x1f]);
    }
  }

  // The same rule in multicolor bitmap mode.
  static const uint8_t bitmapData[] = {0x40, 0xc0};
  static const bool bitmapForeground[] = {false, true};
  for (int i = 0; i < 2; i++) {
    Machine m;
    m.vic.vicreg[0x15] = 0x01;
    m.vic.vicreg[0x00] = 24;
    m.vic.vicreg[0x01] = 50;
    m.vic.vicreg[0x27] = 3;
    m.ram[SPRITE_PTRS] = 1;
    m.ram[0x40] = 0x80;
    m.ram[BITMAP] = bitmapData[i];
    m.ram[SCREEN] = 0x20; // multicolor bitmap colour 1 = 2
    m.vic.colormap[0] = 1;
    m.vic.vicreg[D011] = 0x3b; // bitmap mode
    m.vic.vicreg[D016] = 0x18; // multicolor, 40 columns, no scroll
    m.vic.vicreg[D021] = 6;
    m.renderFrame();
    if (bitmapForeground[i]) {
      CHECK((m.vic.vicreg[0x1f] & 0x01) != 0,
            "bitmap byte $%02x did not collide", bitmapData[i]);
    } else {
      CHECK((m.vic.vicreg[0x1f] & 0x01) == 0,
            "background bitmap byte $%02x collided, $%02x", bitmapData[i],
            m.vic.vicreg[0x1f]);
    }
  }
}

static void testSpriteBackgroundPriority() {
  printf("vic: with the priority bit set the background wins\n");
  Machine m;

  m.vic.vicreg[0x15] = 0x01; // sprite 0 on
  m.vic.vicreg[0x00] = 24;
  m.vic.vicreg[0x01] = 50;
  m.vic.vicreg[0x1b] = 0x01; // sprite 0 behind the graphics
  m.vic.vicreg[0x27] = 3;
  m.ram[SPRITE_PTRS] = 1;
  for (int i = 0; i < 3; i++) {
    m.ram[0x40 + i] = 0xff;
  }
  m.charset[1 * 8 + 0] = 0xff;
  m.ram[SCREEN] = 1;
  m.vic.colormap[0] = 2;
  m.vic.vicreg[D021] = 6;
  m.renderFrame();

  // Where the graphics has a foreground pixel it wins; where it only has the
  // background colour the sprite shows through.
  CHECK(m.px(0, 0) == 2, "the pixel is %u, want the graphics colour 2",
        m.px(0, 0));
  CHECK(m.px(7, 0) == 2, "the pixel is %u, want the graphics colour 2",
        m.px(7, 0));
  CHECK(m.px(8, 0) == 3, "the pixel is %u, want the sprite colour 3",
        m.px(8, 0));
}

static void testTwentyFourRows() {
  printf("vic: 24 row mode leaves four border lines at top and bottom\n");
  Machine m;

  m.vic.vicreg[D011] = 0x13; // DEN on, RSEL clear: 24 rows
  m.vic.vicreg[D020] = 9;
  m.vic.vicreg[D021] = 6;
  for (int row = 0; row < 8; row++) {
    m.charset[8 * 1 + row] = 0xff; // a solid block on every row
  }
  for (int cell = 0; cell < 1000; cell++) {
    m.ram[SCREEN + cell] = 1;
    m.vic.colormap[cell] = 2;
  }
  m.renderFrame();

  CHECK(m.px(0, 0) == 9, "row 0 is %u, want the border 9", m.px(0, 0));
  CHECK(m.px(0, 3) == 9, "row 3 is %u, want the border 9", m.px(0, 3));
  CHECK(m.px(0, 4) == 2, "row 4 is %u, want the first display row", m.px(0, 4));
  CHECK(m.px(0, 195) == 2, "row 195 is %u, want the last display row",
        m.px(0, 195));
  CHECK(m.px(0, 196) == 9, "row 196 is %u, want the border 9", m.px(0, 196));
  CHECK(m.px(0, 199) == 9, "row 199 is %u, want the border 9", m.px(0, 199));
}

static void testMidFrameScrollKeepsRows() {
  printf("vic: changing YSCROLL mid-frame keeps the badline row aligned\n");
  // River Raid's status panel split: the play area starts with YSCROLL 4 in
  // 24 row mode and switches to YSCROLL 3 / 25 rows at rasterline 212. The
  // write cancels the badline that line 212 would have had with the old
  // YSCROLL, so row 21 must still be displayed at y = 176..183.
  for (int afterDraw = 0; afterDraw < 2; afterDraw++) {
    Machine m;
    for (int r = 0; r < 8; r++) {
      m.charset[8 * 1 + r] = 0xff;
    }
    m.ram[SCREEN + 21 * 40] = 1;
    m.vic.colormap[21 * 40] = 2;
    m.vic.vicreg[D021] = 6;
    m.vic.vicreg[D011] = 0x14; // DEN, 24 rows, YSCROLL 4
    m.vic.rasterline = 0;
    for (int i = 0; i < 312; i++) {
      m.vic.nextRasterline();
      bool atSplit = (m.vic.rasterline == 212);
      if (atSplit && !afterDraw) {
        m.vic.writeD011(0x14, 0x1b, 18);
        m.vic.vicreg[D011] = 0x1b;
      }
      m.vic.drawRasterline();
      if (atSplit && afterDraw) {
        m.vic.writeD011(0x14, 0x1b, 18);
        m.vic.vicreg[D011] = 0x1b;
      }
    }
    CHECK(m.px(0, 176) == 2 && m.px(0, 183) == 2,
          "row 21 is not at y = 176..183 (pixel is %u, %u)", m.px(0, 176),
          m.px(0, 183));
    CHECK(m.px(0, 168) == 6 && m.px(0, 175) == 6,
          "row 21 leaked into y = 168..175 (pixel is %u, %u)", m.px(0, 168),
          m.px(0, 175));
  }
}

static void testMulticolorSprite() {
  printf("vic: a multicolor sprite takes its colours from three registers\n");
  Machine m;

  m.vic.vicreg[0x15] = 0x01; // sprite 0 on
  m.vic.vicreg[0x1c] = 0x01; // multicolor
  m.vic.vicreg[0x00] = 24;   // x = 0
  m.vic.vicreg[0x01] = 50;   // first row
  m.vic.vicreg[0x25] = 5;    // pair 01
  m.vic.vicreg[0x26] = 6;    // pair 11
  m.vic.vicreg[0x27] = 3;    // pair 10 and the sprite colour
  m.ram[SPRITE_PTRS] = 1;
  m.ram[0x40] = 0x63; // 01 10 00 11
  m.vic.vicreg[D021] = 1;
  m.renderFrame();

  const uint8_t want[8] = {5, 5, 3, 3, 1, 1, 6, 6};
  m.expectGlyph(0, 0, want, "multicolor sprite");
}

// A multicolor sprite at the right edge has only the first half of its last
// pixel pair inside the window. That half must not access the collision maps
// or the bitmap one past their end; the second half (and double width copies)
// are clipped.
static void testSpriteAtRightEdge() {
  printf("vic: a sprite at the right edge is clipped\n");
  for (bool doubleX : {false, true}) {
    Machine m;
    m.vic.vicreg[0x15] = 0x01; // sprite 0 on
    m.vic.vicreg[0x1c] = 0x01; // multicolor
    m.vic.vicreg[0x10] = 0x01; // ninth x bit
    m.vic.vicreg[0x00] = 87;   // x = 87 + 256 - 24 = 319
    m.vic.vicreg[0x01] = 50;   // first row
    if (doubleX) {
      m.vic.vicreg[0x1d] = 0x01;
    }
    m.vic.vicreg[0x25] = 5;
    m.vic.vicreg[0x26] = 6;
    m.vic.vicreg[0x27] = 3;
    m.ram[SPRITE_PTRS] = 1;
    m.ram[0x40] = 0xff; // the first pixel pair is 11 (colour 6)
    m.vic.vicreg[D021] = 1;
    m.renderFrame();

    CHECK(m.px(319, 0) == 6, "doubleX=%d: the visible pixel is %u, want 6",
          doubleX, m.px(319, 0));
    CHECK(m.px(318, 0) == 1, "doubleX=%d: the pixel before it is %u, want 1",
          doubleX, m.px(318, 0));
  }
}

static void testSpriteExpansion() {
  printf("vic: sprites can be doubled in x and y\n");

  // Double width: every data bit covers two pixels.
  {
    Machine m;
    m.vic.vicreg[0x15] = 0x01;
    m.vic.vicreg[0x1d] = 0x01; // double x
    m.vic.vicreg[0x00] = 24;
    m.vic.vicreg[0x01] = 50;
    m.vic.vicreg[0x27] = 3;
    m.ram[SPRITE_PTRS] = 1;
    m.ram[0x40] = 0x80; // only bit 7 set
    m.vic.vicreg[D021] = 1;
    m.renderFrame();

    CHECK(m.px(0, 0) == 3, "doubled pixel 0 is %u, want 3", m.px(0, 0));
    CHECK(m.px(1, 0) == 3, "doubled pixel 1 is %u, want 3", m.px(1, 0));
    CHECK(m.px(2, 0) == 1, "doubled pixel 2 is %u, want the background 1",
          m.px(2, 0));
    CHECK(m.px(3, 0) == 1, "doubled pixel 3 is %u, want the background 1",
          m.px(3, 0));
  }

  // Double height: every data row covers two lines.
  {
    Machine m;
    m.vic.vicreg[0x15] = 0x01;
    m.vic.vicreg[0x17] = 0x01; // double y
    m.vic.vicreg[0x00] = 24;
    m.vic.vicreg[0x01] = 50;
    m.vic.vicreg[0x27] = 3;
    m.ram[SPRITE_PTRS] = 1;
    for (int i = 0; i < 3; i++) {
      m.ram[0x40 + i] = 0xff; // first data row
    }
    m.vic.vicreg[D021] = 1;
    m.renderFrame();

    CHECK(m.px(0, 0) == 3, "doubled row 0 is %u, want 3", m.px(0, 0));
    CHECK(m.px(0, 1) == 3, "doubled row 1 is %u, want 3", m.px(0, 1));
    CHECK(m.px(0, 2) == 1, "doubled row 2 is %u, want the background 1",
          m.px(0, 2));
    CHECK(m.px(0, 41) == 1, "the row after the sprite is %u, want 1",
          m.px(0, 41));
  }

  // The ninth bit of the x position is bit 0 of $d010.
  {
    Machine m;
    m.vic.vicreg[0x15] = 0x01;
    m.vic.vicreg[0x00] = 24;
    m.vic.vicreg[0x01] = 50;
    m.vic.vicreg[0x10] = 0x01; // x = 0 + 256
    m.vic.vicreg[0x27] = 3;
    m.ram[SPRITE_PTRS] = 1;
    for (int i = 0; i < 3; i++) {
      m.ram[0x40 + i] = 0xff;
    }
    m.vic.vicreg[D021] = 1;
    m.renderFrame();

    CHECK(m.px(255, 0) == 1, "pixel 255 is %u, want the background 1",
          m.px(255, 0));
    CHECK(m.px(256, 0) == 3, "pixel 256 is %u, want the sprite colour 3",
          m.px(256, 0));
    CHECK(m.px(279, 0) == 3, "the last sprite pixel is %u, want 3",
          m.px(279, 0));
  }
}

static void testRasterCompare() {
  printf("vic: the raster compare sets bit 0 of the interrupt register\n");
  Machine m;

  m.vic.vicreg[0x19] = 0;
  m.vic.vicreg[0x1a] = 0; // mask the IRQ
  m.vic.latchd012 = 100;
  m.vic.latchd011 = 0x00;
  m.vic.rasterline = 99;
  m.vic.nextRasterline();
  CHECK(m.vic.rasterline == 100, "the raster line is %u, want 100",
        m.vic.rasterline);
  CHECK(m.vic.vicreg[0x12] == 100, "the raster register is %u, want 100",
        m.vic.vicreg[0x12]);
  CHECK((m.vic.vicreg[0x19] & 0x01) != 0, "the compare flag was not set");
  CHECK((m.vic.vicreg[0x19] & 0x80) == 0,
        "the IRQ bit was set although the mask was clear");

  // With the mask enabled the IRQ bit comes too.
  m.vic.vicreg[0x19] = 0;
  m.vic.vicreg[0x1a] = 0x01;
  m.vic.rasterline = 99;
  m.vic.nextRasterline();
  CHECK((m.vic.vicreg[0x19] & 0x81) == 0x81,
        "the interrupt register is $%02x, want $81", m.vic.vicreg[0x19]);
}

static void testRasterWrap() {
  printf("vic: the raster counter wraps at the end of the frame\n");
  Machine m;

  m.vic.vicreg[0x11] = 0x1b;
  m.vic.rasterline = 311;
  m.vic.nextRasterline();
  CHECK(m.vic.rasterline == 0, "the raster line is %u after 311, want 0",
        m.vic.rasterline);
  CHECK(m.vic.vicreg[0x12] == 0, "the raster register is %u, want 0",
        m.vic.vicreg[0x12]);
}

static void testCycleStealing() {
  printf("vic: badlines and sprites take cycles away from the CPU\n");
  Machine m;

  m.vic.vicreg[0x11] = 0x1b; // DEN on, RC = 3

  // DEN is sampled at raster line 49, so walk through it first.
  m.vic.rasterline = 48;
  m.vic.nextRasterline();                  // 49
  m.vic.nextRasterline();                  // 50
  uint8_t cycles = m.vic.nextRasterline(); // 51 is the badline
  CHECK(cycles == 40, "the badline took %u cycles, want 40", cycles);

  // The line after a badline is not a badline.
  m.vic.vicreg[0x15] = 0;
  cycles = m.vic.nextRasterline(); // 52
  CHECK(cycles == 0, "the plain line took %u cycles, want 0", cycles);

  // A sprite that covers the line costs two more.
  m.vic.vicreg[0x15] = 0x01;
  m.vic.vicreg[0x01] = 52;
  m.vic.rasterline = 51;
  cycles = m.vic.nextRasterline(); // 52
  CHECK(cycles == 2, "the sprite line took %u cycles, want 2", cycles);
}

static void testSpriteDmaState() {
  printf("vic: sprite DMA follows its Y trigger across mid-frame writes\n");
  // A sprite that started at line 60 keeps fetching for 21 lines even when a
  // program moves its Y register to a line that has already passed.
  Machine m;
  m.vic.vicreg[D011] = 0x1b; // DEN on, YSCROLL 3 -> badline when r&7 == 3
  m.vic.rasterline = 48;
  m.vic.nextRasterline(); // 49
  m.vic.nextRasterline(); // 50
  m.vic.vicreg[0x15] = 0x01;
  m.vic.vicreg[0x01] = 60;
  for (int r = 51; r <= 85; r++) {
    if (r == 65) {
      m.vic.vicreg[0x01] = 20;
    }
    uint8_t got = m.vic.nextRasterline();
    bool badline = ((r & 7) == 3);
    bool active = (r >= 60) && (r <= 80);
    uint8_t want = (badline ? 40 : 0) + (active ? 2 : 0);
    CHECK(got == want, "line %d stole %u cycles, want %u", r, got, want);
  }
  // A Y register written after its line has passed must not start a sprite
  // fetch in the middle of the frame; it starts on the next frame's line 30.
  Machine n;
  n.vic.vicreg[D011] = 0x1b;
  n.vic.rasterline = 48;
  n.vic.nextRasterline();    // 49
  n.vic.nextRasterline();    // 50
  n.vic.vicreg[0x15] = 0x02; // sprite 1
  n.vic.vicreg[0x03] = 30;   // line 30 already passed
  for (int r = 51; r <= 311; r++) {
    uint8_t got = n.vic.nextRasterline();
    bool badline = (r <= 247) && ((r & 7) == 3);
    uint8_t want = badline ? 40 : 0;
    CHECK(got == want, "late Y line %d stole %u cycles, want %u", r, got, want);
  }
  for (int r = 0; r <= 30; r++) {
    uint8_t got = n.vic.nextRasterline();
    bool active = (r == 30);
    uint8_t want = active ? 2 : 0;
    CHECK(got == want, "wrapped line %d stole %u cycles, want %u", r, got,
          want);
  }
}

static void testOverlaySwitch() {
  printf("vic: the on screen notifications can be switched off\n");
  Machine m;

  m.vic.vicreg[D011] = 0x1b; // text mode, 25 rows, display on
  m.vic.vicreg[D020] = 9;
  m.vic.vicreg[D021] = 6;
  static uint8_t box[] = {1, 1}; // two characters of the notification

  // The notifications are drawn by drawRasterline while they are active, so
  // this test never renders with one active - that path needs the platform
  // clock, which the pixel tests here do without.
  m.vic.drawDOIBox(box, 10, 10, 2, 1, 2, 0, 1000, 1);
  CHECK(m.vic.doiactive[1], "the notification is not active after drawDOIBox");

  m.vic.setOsdEnabled(false);
  CHECK(!m.vic.doiactive[1], "a visible notification survived the switch");
  m.renderFrame();
  CHECK(m.px(80, 80) == 6, "the notification is still drawn, pixel is %u",
        m.px(80, 80));

  m.vic.drawDOIBox(box, 10, 10, 2, 1, 2, 0, 1000, 1);
  CHECK(!m.vic.doiactive[1], "drawDOIBox ignored the switch");

  m.vic.setOsdEnabled(true);
  CHECK(m.vic.osdEnabled(), "setOsdEnabled(true) did not stick");
  m.vic.drawDOIBox(box, 10, 10, 2, 1, 2, 0, 1000, 1);
  CHECK(m.vic.doiactive[1], "the notification does not come back");
}

static void testCollisionFollowsFineScroll() {
  printf("vic: a sprite collision follows the fine scroll\n");
  // Fine scroll 3 moves the solid block of cell 0 to x = 3..10. A sprite with
  // pixels at x = 0..2 touches only background and must not collide, one at
  // x = 3..5 must. With the collision map `deltax` pixels off the first case
  // was reported as a collision.
  for (int over = 0; over < 2; over++) {
    Machine m;
    m.vic.vicreg[0x15] = 0x01; // sprite 0 on
    m.vic.vicreg[0x00] = 24;   // x = 24 - 24 = 0
    m.vic.vicreg[0x01] = 50;   // y = 50, the first bitmap row
    m.vic.vicreg[0x27] = 3;
    m.ram[SPRITE_PTRS] = 1; // sprite data at $0040
    // first data row: three pixels at x = 0..2 or at x = 3..5
    m.ram[0x40] = over ? 0x1c : 0xe0;
    m.charset[8 * 1 + 0] = 0xff; // screen code 1 is a solid block
    m.ram[SCREEN] = 1;
    m.vic.colormap[0] = 2;
    m.vic.vicreg[D021] = 6;
    m.vic.vicreg[D016] = 0xc8 | 3; // 40 columns, scroll 3
    m.renderFrame();
    // the block really is at x = 3..10
    CHECK(m.px(10, 0) == 2, "the shifted block ends at 10, pixel 10 is %u",
          m.px(10, 0));
    CHECK(m.px(11, 0) == 6, "pixel 11 is %u, want the background 6",
          m.px(11, 0));
    if (over) {
      CHECK((m.vic.vicreg[0x1f] & 0x01) != 0,
            "the sprite over the shifted block did not collide");
    } else {
      CHECK((m.vic.vicreg[0x1f] & 0x01) == 0,
            "a sprite beside the shifted block collided, $%02x",
            m.vic.vicreg[0x1f]);
    }
  }
}

static void testCollisionFollowsFineScrollInMCBitmap() {
  printf("vic: multicolor bitmap collisions follow the fine scroll\n");
  // drawMCBitmapMode kept its own pixel counter, so the fine scroll was lost
  // there even when the text modes were right.
  for (int over = 0; over < 2; over++) {
    Machine m;
    m.vic.vicreg[0x15] = 0x01;
    m.vic.vicreg[0x00] = 24;
    m.vic.vicreg[0x01] = 50;
    m.vic.vicreg[0x27] = 3;
    m.ram[SPRITE_PTRS] = 1;
    m.ram[0x40] = over ? 0x1c : 0xe0;
    m.vic.vicreg[D011] = 0x3b;     // BMM set
    m.vic.vicreg[D016] = 0xd8 | 3; // MCM set, 40 columns, scroll 3
    m.ram[BITMAP] = 0xf0;          // pairs 11 11 00 00, all foreground
    m.vic.colormap[0] = 0x03;
    m.vic.vicreg[D021] = 1;
    m.renderFrame();
    if (over) {
      CHECK((m.vic.vicreg[0x1f] & 0x01) != 0,
            "the sprite over the shifted bitmap did not collide");
    } else {
      CHECK((m.vic.vicreg[0x1f] & 0x01) == 0,
            "a sprite beside the shifted bitmap collided, $%02x",
            m.vic.vicreg[0x1f]);
    }
  }
}

static void testSpriteMultiplexer() {
  printf("vic: a sprite multiplexer keeps the running slot intact\n");
  // A multiplexer writes the next slot's Y while the current one is still
  // being fetched (one sprite slot of 21 lines after the other). The running
  // slot has to finish with the line it started at, otherwise every slot is
  // cut off where the Y register changes and the column is broken into pieces
  // with black gaps (Lemmings' level graphics do this).
  Machine m;
  m.vic.vicreg[D011] = 0x1b; // DEN on, badline when r&7 == 3
  m.vic.vicreg[0x15] = 0x01; // sprite 0
  m.vic.vicreg[0x00] = 24;   // left edge of the visible area
  m.vic.vicreg[0x01] = 60;   // first slot starts at line 60
  m.vic.vicreg[0x27] = 3;    // sprite colour
  m.ram[SPRITE_PTRS] = 2;    // slot data at $0080
  // Row k of the sprite lights pixel k, so a row taken from the wrong
  // address is visible.
  for (int row = 0; row < 21; row++) {
    m.ram[0x80 + row * 3 + row / 8] = (uint8_t)(0x80 >> (row % 8));
  }

  m.vic.rasterline = 0;
  for (int r = 1; r < 312; r++) {
    if (r == 65) {
      // Five lines into the running slot the multiplexer moves the sprite to
      // the next slot. The slot that is on screen must still finish.
      m.vic.vicreg[0x01] = 81;
    }
    m.vic.nextRasterline();
    m.vic.drawRasterline();
  }

  // The first slot covers rasterlines 61..81, i.e. pixel rows 10..30, and
  // every row still shows the row of the data it started with.
  for (int row = 0; row < 21; row++) {
    int y = 10 + row;
    if (m.px(row, y) != 3) {
      CHECK(false,
            "slot 0 row %d (pixel (%d,%d)) is %u, want the sprite "
            "colour 3",
            row, row, y, m.px(row, y));
      break;
    }
  }
  // The next slot started at line 81 and shows row 0 of the same data again.
  CHECK(m.px(0, 31) == 3, "the second slot starts with row 0, pixel is %u",
        m.px(0, 31));
}

static void testSpritePointerPerLine() {
  printf("vic: the sprite pointer is read in every rasterline\n");
  // The VIC fetches the pointer byte from the video matrix in every line
  // (cycles 55-58) and uses it for the data of the next line. A program can
  // therefore change or blank a sprite in the middle of its display: Super
  // Mario Bros. 64 draws big Mario with two slots and cuts the lower half by
  // pointing the sprite at an empty block.
  Machine m;
  m.vic.vicreg[D011] = 0x1b; // DEN on
  m.vic.vicreg[0x15] = 0x01; // sprite 0
  m.vic.vicreg[0x00] = 24;   // left edge of the visible area
  m.vic.vicreg[0x01] = 60;   // the fetch starts at line 60
  m.vic.vicreg[0x27] = 3;    // sprite colour
  m.ram[SPRITE_PTRS] = 2;    // data at $0080 first
  // Rows 0..20 light pixel 0 in the first block and pixel 1 in the second.
  for (int row = 0; row < 21; row++) {
    m.ram[0x80 + row * 3] = 0x80;
    m.ram[0xc0 + row * 3] = 0x40;
  }

  m.vic.rasterline = 0;
  for (int r = 1; r < 312; r++) {
    m.vic.nextRasterline();
    if (r == 70) {
      // Ten lines into the slot the program switches to the other block;
      // the rows from the next line on come from there.
      m.ram[SPRITE_PTRS] = 3;
    }
    if (r == 76) {
      // And from here on the sprite is blanked with an empty block.
      m.ram[SPRITE_PTRS] = 4;
    }
    m.vic.drawRasterline();
  }

  // Rasterlines 61..70 show rows 0..9 of the first block, 71..76 rows 10..15
  // of the second block, and 77..81 nothing.
  CHECK(m.px(0, 10) == 3, "row 0 is %u at (0,10), want 3", m.px(0, 10));
  CHECK(m.px(0, 19) == 3, "row 9 is %u at (0,19), want 3", m.px(0, 19));
  CHECK(m.px(1, 20) == 3, "row 10 is %u at (1,20), want the second block",
        m.px(1, 20));
  CHECK(m.px(0, 20) == 0, "the first block still draws at (0,20): %u",
        m.px(0, 20));
  CHECK(m.px(1, 25) == 3, "row 15 is %u at (1,25), want the second block",
        m.px(1, 25));
  CHECK(m.px(1, 26) == 0, "row 16 is %u at (1,26), want blank", m.px(1, 26));
  CHECK(m.px(0, 30) == 0, "row 20 is %u at (0,30), want blank", m.px(0, 30));
}

int main() {
  printf("VIC-II\n");
  // The notifications ask the platform for the time, even when nothing is
  // drawn, so the pixel tests need a platform instance as well.
  PlatformManager::initialize(new TestPlatform());

  testTextMode();
  testBorderFillsTheFrame();
  testThirtyEightColumns();
  testHorizontalScroll();
  testVsp();
  testVspTimingCorrections();
  testVerticalScrollLatch();
  testIdleLinesKeepCollisionBufferInBounds();
  testBaseAddressesFollowD018();
  testStandardBitmapMode();
  testMulticolorBitmapMode();
  testMulticolorTextMode();
  testExtendedBackgroundColour();
  testSprite();
  testSpriteCollisions();
  testMulticolorCollisionIgnoresPair01();
  testCollisionFollowsFineScroll();
  testCollisionFollowsFineScrollInMCBitmap();
  testSpriteBackgroundPriority();
  testTwentyFourRows();
  testMidFrameScrollKeepsRows();
  testMulticolorSprite();
  testSpriteAtRightEdge();
  testSpriteExpansion();
  testRasterCompare();
  testRasterWrap();
  testCycleStealing();
  testSpriteDmaState();
  testSpriteMultiplexer();
  testSpritePointerPerLine();
  testOverlaySwitch();

  printf("\n%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
