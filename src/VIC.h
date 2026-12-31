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
#ifndef VIC_H
#define VIC_H

#include "display/DisplayDriver.h"
#include <atomic>
#include <cstdint>

class VIC {
private:
  uint8_t *ram;
  uint8_t *bitmap;
  uint8_t spritespritecoll[320];
  bool spritedatacoll[320];
  uint8_t startbyte;
  uint8_t d011LineStart;
  bool vspApplied;
  bool vscrollLatched;
  uint8_t vscrollBaseRow;
  // Screen memory row currently displayed, advanced on every badline. Unlike
  // a row derived from the current YSCROLL it stays aligned when a program
  // changes YSCROLL in the middle of a frame (River Raid's status panel
  // split).
  uint8_t vcRow;
  bool vcRowValid;
  uint8_t vcRowPrev;
  bool vcRowValidPrev;
  uint8_t rc;
  uint8_t rcPrev;
  bool vcBadlineThisLine;
  bool vertborder;
  bool denbadline;
  uint8_t caccbadlinecnt;
  // Sprite DMA cycles the VIC stole in the rasterline that is being prepared
  // and in the one before it. The handler chain of a patched VSP delay loop
  // runs across such a stall, so the write reaches the VIC later than the
  // executed CPU cycles suggest; see writeD011().
  uint8_t lineSteal;
  uint8_t prevLineSteal;
  // Remaining fetch lines of an active sprite DMA. A sprite starts its
  // 21/42 line fetch when the raster counter matches its Y register and
  // keeps running even if a program changes Y in the middle of the frame.
  uint8_t spriteDmaRemaining[8];
  // Line the fetch started in. A sprite multiplexer rewrites $d001+n in the
  // middle of a running fetch to move the sprite to its next slot; that must
  // not shift or cut off the sprite that is currently on screen, so the fetch
  // keeps its start line until the next Y match starts a new one.
  uint8_t spriteDmaY[8];
  // The sprite data pointer as the VIC reads it: a p-access happens in every
  // rasterline (cycles 55-58) and the pointer applies to the data fetched for
  // the next line. Programs therefore change or blank a sprite in the middle
  // of its display (Super Mario Bros. 64 cuts the lower half of big Mario
  // that way), so it is read per line and not latched when the fetch starts.
  uint8_t spriteDmaPtr[8];
  // The same start line as it was in the rasterline that is drawn.
  // drawRasterline() renders one line behind the raster counter (see
  // drawSprites()), so it has to look at the previous line's fetch state.
  uint8_t spriteDmaYPrev[8];

  // doi
  uint8_t doitextmap[1000];
  int64_t doistarttime[2];
  int64_t doiduration[2];
  uint8_t doicol[2];
  uint8_t doibgcol[2];
  uint8_t doistartx[2];
  uint8_t doistarty[2];
  uint8_t doiw[2];
  uint8_t doih[2];

  // members to reduce repetition of code
  uint8_t line;
  uint16_t idx;
  uint8_t y;
  uint8_t row;
  uint16_t yidx;
  uint16_t xp;
  int8_t deltay;
  uint8_t deltax;

  // The pixel helpers work on local pointers (dst into the bitmap, coll into
  // the collision map) instead of the members idx and xp. A store through
  // bitmap[] or spritedatacoll[] may alias a member, so with the members the
  // compiler had to reload and store them for every single pixel - on the CYD
  // that made the rasteriser the most expensive part of the emulation.
  inline void drawByteStdData(uint8_t data, uint8_t col, uint8_t bgcol,
                              uint8_t dx, uint8_t *&dst, bool *&coll)
      __attribute__((always_inline));
  inline void drawByteMCData(uint8_t data, uint8_t *tftColArr,
                             const bool *collArr, uint8_t dx, uint8_t *&dst,
                             bool *&coll) __attribute__((always_inline));
  void drawemptyline();
  void drawidleline(uint8_t ghostbyte);
  inline bool shiftDy(uint8_t bgcol) __attribute__((always_inline));
  inline void shiftDx(uint8_t bgcol) __attribute__((always_inline));
  inline void drawOnly38ColsFrame(uint16_t tmpidx)
      __attribute__((always_inline));
  inline void drawStdCharModeInt(uint8_t *screenMap, uint8_t bgcol, uint8_t dx,
                                 uint16_t idxmap, uint8_t *&dst, bool *&coll)
      __attribute__((always_inline));
  void drawStdCharMode(uint8_t *screenMap, uint8_t bgColor);
  inline void drawExtBGColCharModeInt(uint8_t *screenMap, uint8_t *bgColArr,
                                      uint8_t dx, uint16_t idxmap,
                                      uint8_t *&dst, bool *&coll)
      __attribute__((always_inline));
  void drawExtBGColCharMode(uint8_t *screenMap, uint8_t *bgColArr);
  inline void drawMCCharModeInt(uint8_t *screenMap, uint8_t bgcol,
                                uint8_t *tftColArr, uint8_t dx, uint16_t idxmap,
                                uint8_t *&dst, bool *&coll)
      __attribute__((always_inline));
  void drawMCCharMode(uint8_t *screenMap, uint8_t bgColor1, uint8_t bgColor2,
                      uint8_t bgColor3);
  inline void drawMCBitmapModeInt(uint8_t *multicolorBitmap, uint8_t *colorMap1,
                                  uint8_t *tftColArr, uint16_t cidx,
                                  uint16_t mcidx, uint8_t dx, uint8_t *&dst,
                                  bool *&coll) __attribute__((always_inline));
  void drawMCBitmapMode(uint8_t *multicolorBitmap, uint8_t *colorMap1,
                        uint8_t backgroundColor);
  inline void drawStdBitmapModeInt(uint8_t *hiresBitmap, uint8_t *colorMap,
                                   uint16_t hiidx, uint16_t idxmap, uint8_t dx,
                                   uint8_t *&dst, bool *&coll)
      __attribute__((always_inline));
  void drawStdBitmapMode(uint8_t *hiresBitmap, uint8_t *colorMap);
  void drawSpriteDataSC(uint8_t bitnr, int16_t xpos, uint8_t ypos,
                        uint8_t *data, uint8_t color);
  void drawSpriteDataSCDS(uint8_t bitnr, int16_t xpos, uint8_t ypos,
                          uint8_t *data, uint8_t color);
  inline void drawSpriteDataMC2Bits(uint8_t idxc, uint16_t &spidx,
                                    int16_t &xpos, uint8_t bitnr,
                                    uint8_t *tftcolor)
      __attribute__((always_inline));
  void drawSpriteDataMC(uint8_t bitnr, int16_t xpos, uint8_t ypos,
                        uint8_t *data, uint8_t color10, uint8_t color01,
                        uint8_t color11);
  void drawSpriteDataMCDS(uint8_t bitnr, int16_t xpos, uint8_t ypos,
                          uint8_t *data, uint8_t color10, uint8_t color01,
                          uint8_t color11);
  void drawSprites(uint8_t raster);
  inline void checkFrameColor() __attribute__((always_inline));
  void dispOverlayInfoInt(uint8_t doiidx);
  void dispOverlayInfo();
  void drawOverlay(uint8_t doiidx);

public:
  // public only for CYD special logic
  DisplayDriver *display;

  /**
   * @brief Get the raw framebuffer bitmap (320x200 color indices).
   *
   * Each byte is a C64 color index (0-15). Used by the REST API for
   * screen capture endpoints.
   */
  uint8_t *getBitmap() { return bitmap; }

  // profiling info
  std::atomic<uint8_t> cntRefreshs;

  uint8_t *colormap;
  const uint8_t *charset;
  const uint8_t *chrom;

  uint8_t vicreg[0x40];
  uint8_t latchd011;
  uint8_t latchd012;
  uint16_t vicmem;
  uint16_t bitmapstart;
  uint16_t screenmemstart;
  uint16_t rasterline;

  // Horizontal character offset of the screen fetch, caused by VSP (DMA
  // delay). It is 0 unless a program creates a badline in the middle of a
  // rasterline; see writeD011().
  uint16_t vspShift;
  // Fetch offset of the previous frame, used to keep the offset stable when
  // the cycle of the $d011 write jumps (see writeD011()).
  uint16_t vspPrevShift;
  bool vspPrevValid;

  // Latched 4 bit vertical scroll value (YSCROLL plus bit 3) for the rest of
  // a frame. Games like 1942 write the play area's scroll position to $d011
  // with the display disabled in the middle of the frame and clear RSEL a few
  // lines later; the coarse bit has to survive that for the play area.
  uint8_t vscroll;

  bool verticalScrollLatched() const { return vscrollLatched; }

  bool doiactive[2];
  bool doienabled = true;

  /**
   * @brief The VIC state the CPU cannot see but which drives the next
   * rasterlines: raster position, badline and scroll counters, the VSP offset
   * and the sprite DMA latches.
   *
   * A snapshot has to save and restore it. Without it a restored machine
   * starts in a fresh counter state, so the first frames show the wrong
   * character row, the wrong charset base or a picture without sprites.
   */
  struct ResumeState {
    uint16_t rasterline;
    uint8_t d011LineStart;
    uint8_t scroll; // latched play area scroll, see vscroll
    uint8_t scrollBaseRow;
    uint8_t vcRow;
    uint8_t vcRowPrev;
    uint8_t rc;
    uint8_t rcPrev;
    uint8_t badlineCounter; // caccbadlinecnt
    uint16_t vspShift;
    uint16_t vspPrevShift;
    uint8_t lineSteal;
    uint8_t prevLineSteal;
    uint8_t spriteDmaRemaining[8];
    uint8_t spriteDmaY[8];
    uint8_t spriteDmaPtr[8];
    uint8_t spriteDmaYPrev[8];
    // Where charset points to: 0 = RAM at charsetOffset, 1 = character ROM,
    // 2 = character ROM, lower case.
    uint8_t charsetKind;
    uint16_t charsetOffset;
    bool scrollLatched;
    bool vcRowValid;
    bool vcRowValidPrev;
    bool badlineThisLine;
    bool vertborder;
    bool denbadline;
    bool vspApplied;
    bool vspPrevValid;
  };

  ResumeState getResumeState() const;
  void setResumeState(const ResumeState &state);

  /// Mode the VIC draws with, derived from $d011 and $d016. The debugger
  /// reports it so a client does not have to decode $d018 and the mode bits.
  const char *modeName() const;
  /// True while the character data comes from the character ROM (the video
  /// matrix points at $1000/$1800 and the I/O area is visible).
  bool charsetFromRom() const {
    return (charset == chrom) || (charset == chrom + 0x0800);
  }
  /// Address the character data is read from: a RAM address, or $1000/$1800
  /// for the two character sets of the ROM.
  uint16_t getCharsetBase() const;

  VIC();
  void initVarsAndRegs();
  /// Derives screenmemstart, bitmapstart and charset from $d018 and $d011.
  /// fromcia is set when the VIC bank ($dd00) changed, which changes every
  /// base address at once.
  void adaptBaseAddrs(bool fromcia);
  void init(uint8_t *ram, const uint8_t *charrom);
  /**
   * @brief Points the VIC at another character ROM.
   *
   * The display is set up before the ROMs are read (see C64Sys::init), so the
   * character generator that RomSet ends up with is handed over afterwards.
   */
  void setCharset(const uint8_t *charrom) { chrom = charrom; }
  /// Attaches RAM and the frame buffer without creating a display, which is
  /// what init() adds on top. Lets the host tests drive the rasteriser.
  void initMemory(uint8_t *ram, const uint8_t *charrom);
  void refresh();
  uint8_t nextRasterline();
  /// Handles a write to $d011 while the rasterline is running. A write that
  /// creates a badline in cycles 15..54 shifts the screen fetch (VSP/DMA
  /// delay); cycle 54 is a delay of 40, i.e. no visible shift. The cycle is
  /// the CPU cycle within the current rasterline.
  void writeD011(uint8_t oldval, uint8_t newval, uint8_t cycle);
  void drawRasterline();
  void drawDOIBox(uint8_t *box, uint8_t x, uint8_t y, uint8_t w, uint8_t h,
                  uint8_t fgcol, uint8_t bgcol, uint16_t duration,
                  uint8_t doiidx);
  /// Hides or shows the on screen notifications (volume, joystick mode, a
  /// loaded disk image, ...). Switching them off drops the ones that are
  /// visible, so a screenshot shows only what the C64 program draws.
  void setOsdEnabled(bool enabled);
  bool osdEnabled() const { return doienabled; }
};
#endif // VIC_H
