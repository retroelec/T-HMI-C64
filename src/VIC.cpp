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
#include "VIC.h"
#include "Config.h"
#include "display/DisplayFactory.h"
#include "platform/PlatformManager.h"
#include <cstring>
#ifdef USE_PSRAM
#include <esp32-hal-psram.h>
#endif
#include <stdexcept>

static const char *TAG = "VIC";

// In the multicolor modes the bit pairs 00 and 01 count as background for
// sprite priority and sprite/background collisions; only 10 and 11 are
// foreground (see the VIC-II documentation and VICE).
static bool collArr[4] = {false, false, true, true};

VIC::VIC() { bitmap = nullptr; }

VIC::ResumeState VIC::getResumeState() const {
  ResumeState state = {};
  state.rasterline = rasterline;
  state.d011LineStart = d011LineStart;
  state.scroll = vscroll;
  state.scrollBaseRow = vscrollBaseRow;
  state.vcRow = vcRow;
  state.vcRowPrev = vcRowPrev;
  state.rc = rc;
  state.rcPrev = rcPrev;
  state.badlineCounter = caccbadlinecnt;
  state.vspShift = vspShift;
  state.vspPrevShift = vspPrevShift;
  state.lineSteal = lineSteal;
  state.prevLineSteal = prevLineSteal;
  for (uint8_t i = 0; i < 8; i++) {
    state.spriteDmaRemaining[i] = spriteDmaRemaining[i];
    state.spriteDmaY[i] = spriteDmaY[i];
    state.spriteDmaPtr[i] = spriteDmaPtr[i];
    state.spriteDmaYPrev[i] = spriteDmaYPrev[i];
  }
  // charset points into the RAM or at one of the two character sets of the
  // ROM; storing the pointer itself would not survive a restart.
  if (charset == chrom + 0x0800) {
    state.charsetKind = 2;
  } else if (charset == chrom) {
    state.charsetKind = 1;
  } else {
    state.charsetKind = 0;
    state.charsetOffset = (uint16_t)(charset - ram);
  }
  state.scrollLatched = vscrollLatched;
  state.vcRowValid = vcRowValid;
  state.vcRowValidPrev = vcRowValidPrev;
  state.badlineThisLine = vcBadlineThisLine;
  state.vertborder = vertborder;
  state.denbadline = denbadline;
  state.vspApplied = vspApplied;
  state.vspPrevValid = vspPrevValid;
  return state;
}

void VIC::setResumeState(const ResumeState &state) {
  rasterline = state.rasterline;
  d011LineStart = state.d011LineStart;
  vscroll = state.scroll;
  vscrollBaseRow = state.scrollBaseRow;
  vcRow = state.vcRow;
  vcRowPrev = state.vcRowPrev;
  rc = state.rc;
  rcPrev = state.rcPrev;
  caccbadlinecnt = state.badlineCounter;
  vspShift = state.vspShift;
  vspPrevShift = state.vspPrevShift;
  lineSteal = state.lineSteal;
  prevLineSteal = state.prevLineSteal;
  for (uint8_t i = 0; i < 8; i++) {
    spriteDmaRemaining[i] = state.spriteDmaRemaining[i];
    spriteDmaY[i] = state.spriteDmaY[i];
    spriteDmaPtr[i] = state.spriteDmaPtr[i];
    spriteDmaYPrev[i] = state.spriteDmaYPrev[i];
  }
  if (state.charsetKind == 2) {
    charset = chrom + 0x0800;
  } else if (state.charsetKind == 1) {
    charset = chrom;
  } else {
    charset = ram + state.charsetOffset;
  }
  vscrollLatched = state.scrollLatched;
  vcRowValid = state.vcRowValid;
  vcRowValidPrev = state.vcRowValidPrev;
  vcBadlineThisLine = state.badlineThisLine;
  vertborder = state.vertborder;
  denbadline = state.denbadline;
  vspApplied = state.vspApplied;
  vspPrevValid = state.vspPrevValid;
}

const char *VIC::modeName() const {
  bool bmm = vicreg[0x11] & 32;
  bool ecm = vicreg[0x11] & 64;
  bool mcm = vicreg[0x16] & 16;
  if (ecm && (bmm || mcm)) {
    return "illegal";
  }
  if (bmm) {
    return mcm ? "multicolor_bitmap" : "bitmap";
  }
  if (ecm) {
    return "extended_color_text";
  }
  return mcm ? "multicolor_text" : "text";
}

uint16_t VIC::getCharsetBase() const {
  if (charset == chrom) {
    return 0x1000;
  }
  if (charset == chrom + 0x0800) {
    return 0x1800;
  }
  return (uint16_t)(charset - ram);
}

void VIC::drawemptyline() {
  memset(bitmap + idx, vicreg[0x20] & 15, 320);
  idx += 320;
}

bool VIC::shiftDy(uint8_t bgcol) {
  if ((line < deltay) || (deltay < line - 199)) {
    bool only38cols = !(vicreg[0x16] & 8);
    if (only38cols) {
      uint8_t framecol = vicreg[0x20] & 15;
      memset(bitmap + idx, framecol, 8);
      memset(bitmap + idx + 8, bgcol, 39 * 8 - 8);
      memset(bitmap + idx + 39 * 8, framecol, 8);
    } else {
      memset(bitmap + idx, bgcol, 320);
    }
    idx += 320;
    return true;
  }
  return false;
}

void VIC::shiftDx(uint8_t bgcol) {
  memset(bitmap + idx, bgcol, deltax);
  idx += deltax;
  xp += deltax;
}

void VIC::drawOnly38ColsFrame(uint16_t tmpidx) {
  bool only38cols = !(vicreg[0x16] & 8);
  if (only38cols) {
    uint8_t framecol = vicreg[0x20] & 15;
    for (uint8_t xpl = 0; xpl < 8; xpl++) {
      bitmap[tmpidx++] = framecol;
    }
  }
}

void VIC::drawByteStdData(uint8_t data, uint8_t col, uint8_t bgcol, uint8_t dx,
                          uint8_t *&dst, bool *&coll) {
  // Branchless: the glyph bits of a C64 screen are unpredictable, so a branch
  // per pixel is expensive (mispredictions on the desktop, pipeline flushes on
  // the boards). The mask is 0x00 or 0xff, which selects bgcol or col and is
  // also the collision value.
  uint8_t mix = col ^ bgcol;
  for (uint8_t i = 0; i < 8 - dx; i++) {
    uint8_t mask = (uint8_t)((int8_t)(data << i) >> 7);
    *dst++ = bgcol ^ (mask & mix);
    *coll++ = (mask & 1);
  }
}

void VIC::drawByteMCData(uint8_t data, uint8_t *tftColArr, const bool *collArr,
                         uint8_t dx, uint8_t *&dst, bool *&coll) {
  uint8_t bitshift = 6;
  for (uint8_t i = 0; i < (8 - dx) >> 1; i++) {
    uint8_t bitpair = (data >> bitshift) & 0x03;
    uint8_t tftcolor = tftColArr[bitpair];
    *dst++ = tftcolor;
    *dst++ = tftcolor;
    *coll++ = collArr[bitpair];
    *coll++ = collArr[bitpair];
    bitshift -= 2;
  }
}

void VIC::drawidleline(uint8_t ghostbyte) {
  uint8_t col = 0;
  uint8_t bgcol = vicreg[0x20] & 15;
  uint8_t *dst = bitmap + idx;
  bool *coll = spritedatacoll + xp;
  for (uint16_t i = 0; i < 40; i++) {
    drawByteStdData(ghostbyte, col, bgcol, 0, dst, coll);
  }
  idx = (uint16_t)(dst - bitmap);
  xp = (uint16_t)(coll - spritedatacoll);
}

void VIC::drawStdCharModeInt(uint8_t *screenMap, uint8_t bgcol, uint8_t dx,
                             uint16_t idxmap, uint8_t *&dst, bool *&coll) {
  uint16_t mi = idxmap & 0x3ff;
  uint8_t col = colormap[mi] & 15;
  uint8_t ch = screenMap[mi];
  uint8_t chardata = charset[((uint16_t)ch << 3) + row];
  drawByteStdData(chardata, col, bgcol, dx, dst, coll);
}

void VIC::drawStdCharMode(uint8_t *screenMap, uint8_t bgColor) {
  uint8_t bgcol = bgColor & 15;
  if (shiftDy(bgcol)) {
    return;
  }
  shiftDx(bgcol);
  uint8_t *dst = bitmap + idx;
  bool *coll = spritedatacoll + xp;
  drawStdCharModeInt(screenMap, bgcol, 0, yidx++, dst, coll);
  drawOnly38ColsFrame((uint16_t)(dst - bitmap) - 8 - deltax);
  for (uint8_t x = 1; x < 39; x++) {
    drawStdCharModeInt(screenMap, bgcol, 0, yidx++, dst, coll);
  }
  drawStdCharModeInt(screenMap, bgcol, deltax, yidx, dst, coll);
  drawOnly38ColsFrame((uint16_t)(dst - bitmap) - 8);
  idx = (uint16_t)(dst - bitmap);
  xp = (uint16_t)(coll - spritedatacoll);
}

void VIC::drawMCCharModeInt(uint8_t *screenMap, uint8_t bgcol,
                            uint8_t *tftColArr, uint8_t dx, uint16_t idxmap,
                            uint8_t *&dst, bool *&coll) {
  uint16_t mi = idxmap & 0x3ff;
  uint8_t colc64 = colormap[mi] & 15;
  uint8_t ch = screenMap[mi];
  uint8_t chardata = charset[((uint16_t)ch << 3) + row];
  if (colc64 & 8) {
    tftColArr[3] = colc64 & 7;
    drawByteMCData(chardata, tftColArr, collArr, dx, dst, coll);
  } else {
    drawByteStdData(chardata, colc64, bgcol, dx, dst, coll);
  }
}

void VIC::drawMCCharMode(uint8_t *screenMap, uint8_t bgColor, uint8_t color1,
                         uint8_t color2) {
  uint8_t bgcol = bgColor & 15;
  if (shiftDy(bgcol)) {
    return;
  }
  shiftDx(bgcol);
  uint8_t tftColArr[4];
  tftColArr[0] = bgcol;
  tftColArr[1] = color1 & 15;
  tftColArr[2] = color2 & 15;
  uint8_t *dst = bitmap + idx;
  bool *coll = spritedatacoll + xp;
  drawMCCharModeInt(screenMap, bgcol, tftColArr, 0, yidx++, dst, coll);
  drawOnly38ColsFrame((uint16_t)(dst - bitmap) - 8 - deltax);
  for (uint8_t x = 1; x < 39; x++) {
    drawMCCharModeInt(screenMap, bgcol, tftColArr, 0, yidx++, dst, coll);
  }
  drawMCCharModeInt(screenMap, bgcol, tftColArr, deltax, yidx, dst, coll);
  drawOnly38ColsFrame((uint16_t)(dst - bitmap) - 8);
  idx = (uint16_t)(dst - bitmap);
  xp = (uint16_t)(coll - spritedatacoll);
}

void VIC::drawExtBGColCharModeInt(uint8_t *screenMap, uint8_t *bgColArr,
                                  uint8_t dx, uint16_t idxmap, uint8_t *&dst,
                                  bool *&coll) {
  uint16_t mi = idxmap & 0x3ff;
  uint8_t col = colormap[mi] & 15;
  uint8_t ch = screenMap[mi];
  uint8_t ch6bits = ch & 0x3f;
  uint8_t bgcol = bgColArr[ch >> 6] & 15;
  uint8_t chardata = charset[((uint16_t)ch6bits << 3) + row];
  drawByteStdData(chardata, col, bgcol, dx, dst, coll);
}

void VIC::drawExtBGColCharMode(uint8_t *screenMap, uint8_t *bgColArr) {
  uint8_t bgcol0 = bgColArr[0];
  if (shiftDy(bgcol0)) {
    return;
  }
  shiftDx(bgcol0);
  uint8_t *dst = bitmap + idx;
  bool *coll = spritedatacoll + xp;
  drawExtBGColCharModeInt(screenMap, bgColArr, 0, yidx++, dst, coll);
  drawOnly38ColsFrame((uint16_t)(dst - bitmap) - 8 - deltax);
  for (uint8_t x = 1; x < 39; x++) {
    drawExtBGColCharModeInt(screenMap, bgColArr, 0, yidx++, dst, coll);
  }
  drawExtBGColCharModeInt(screenMap, bgColArr, deltax, yidx, dst, coll);
  drawOnly38ColsFrame((uint16_t)(dst - bitmap) - 8);
  idx = (uint16_t)(dst - bitmap);
  xp = (uint16_t)(coll - spritedatacoll);
}

void VIC::drawMCBitmapModeInt(uint8_t *multicolorBitmap, uint8_t *colorMap1,
                              uint8_t *tftColArr, uint16_t cidx, uint16_t mcidx,
                              uint8_t dx, uint8_t *&dst, bool *&coll) {
  uint16_t cmapidx = cidx & 0x3ff;
  uint8_t color1 = colorMap1[cmapidx];
  uint8_t color2 = colormap[cmapidx];
  tftColArr[1] = (color1 >> 4) & 0x0f;
  tftColArr[2] = color1 & 0x0f;
  tftColArr[3] = color2 & 0x0f;
  uint8_t data = multicolorBitmap[(mcidx + row) & 0x1fff];
  drawByteMCData(data, tftColArr, collArr, dx, dst, coll);
}

void VIC::drawMCBitmapMode(uint8_t *multicolorBitmap, uint8_t *colorMap1,
                           uint8_t backgroundColor) {
  uint8_t tftColArr[4];
  tftColArr[0] = backgroundColor & 0x0f;
  if (shiftDy(tftColArr[0])) {
    return;
  }
  shiftDx(tftColArr[0]);
  uint16_t mcidx = ((((uint16_t)y * 40) + vspShift) & 0x3ff) << 3;
  uint8_t *dst = bitmap + idx;
  bool *coll = spritedatacoll + xp;
  drawMCBitmapModeInt(multicolorBitmap, colorMap1, tftColArr, yidx++, mcidx, 0,
                      dst, coll);
  mcidx += 8;
  drawOnly38ColsFrame((uint16_t)(dst - bitmap) - 8 - deltax);
  for (uint8_t x = 1; x < 39; x++) {
    drawMCBitmapModeInt(multicolorBitmap, colorMap1, tftColArr, yidx++, mcidx,
                        0, dst, coll);
    mcidx += 8;
  }
  drawMCBitmapModeInt(multicolorBitmap, colorMap1, tftColArr, yidx, mcidx,
                      deltax, dst, coll);
  drawOnly38ColsFrame((uint16_t)(dst - bitmap) - 8);
  idx = (uint16_t)(dst - bitmap);
  xp = (uint16_t)(coll - spritedatacoll);
}

void VIC::drawStdBitmapModeInt(uint8_t *hiresBitmap, uint8_t *colorMap,
                               uint16_t hiidx, uint16_t idxmap, uint8_t dx,
                               uint8_t *&dst, bool *&coll) {
  uint8_t color = colorMap[idxmap & 0x3ff];
  uint8_t colorfg = (color & 0xf0) >> 4;
  uint8_t colorbg = color & 0x0f;
  uint8_t data = hiresBitmap[(hiidx + row) & 0x1fff];
  drawByteStdData(data, colorfg, colorbg, dx, dst, coll);
}

void VIC::drawStdBitmapMode(uint8_t *hiresBitmap, uint8_t *colorMap) {
  // todo: background color is specific for each "tile"
  if (shiftDy(0)) {
    return;
  }
  shiftDx(0);
  uint16_t hiidx = ((((uint16_t)y * 40) + vspShift) & 0x3ff) << 3;
  uint8_t *dst = bitmap + idx;
  bool *coll = spritedatacoll + xp;
  drawStdBitmapModeInt(hiresBitmap, colorMap, hiidx, yidx++, 0, dst, coll);
  hiidx += 8;
  drawOnly38ColsFrame((uint16_t)(dst - bitmap) - 8 - deltax);
  for (uint8_t x = 1; x < 39; x++) {
    drawStdBitmapModeInt(hiresBitmap, colorMap, hiidx, yidx++, 0, dst, coll);
    hiidx += 8;
  }
  drawStdBitmapModeInt(hiresBitmap, colorMap, hiidx, yidx, deltax, dst, coll);
  drawOnly38ColsFrame((uint16_t)(dst - bitmap) - 8);
  idx = (uint16_t)(dst - bitmap);
  xp = (uint16_t)(coll - spritedatacoll);
}

void VIC::drawSpriteDataSC(uint8_t bitnr, int16_t xpos, uint8_t ypos,
                           uint8_t *data, uint8_t color) {
  uint16_t spidx = xpos + ypos * 320;
  bool only38cols = !(vicreg[0x16] & 8);
  uint16_t low = only38cols ? 8 : 0;
  uint16_t high = only38cols ? 312 : 320;
  for (uint8_t x = 0; x < 3; x++) {
    uint8_t d = *data++;
    uint8_t bitval = 128;
    for (uint8_t i = 0; i < 8; i++) {
      if (xpos < low) {
        spidx++;
        xpos++;
        bitval >>= 1;
        continue;
      } else if (xpos >= high) {
        return;
      }
      if (d & bitval) {
        uint8_t bgspriteprio = vicreg[0x1b] & bitnr;
        if (spritedatacoll[xpos]) {
          // sprite - data collision
          vicreg[0x1f] |= bitnr;
        }
        if (bgspriteprio && spritedatacoll[xpos]) {
          // background prio
          spidx++;
        } else {
          bitmap[spidx++] = color;
        }
        uint8_t sprcoll = spritespritecoll[xpos];
        if (sprcoll != 0) {
          // sprite - sprite collision
          vicreg[0x1e] |= sprcoll | bitnr;
        }
        spritespritecoll[xpos++] = sprcoll | bitnr;
      } else {
        spidx++;
        xpos++;
      }
      bitval >>= 1;
    }
  }
}

void VIC::drawSpriteDataSCDS(uint8_t bitnr, int16_t xpos, uint8_t ypos,
                             uint8_t *data, uint8_t color) {
  uint16_t spidx = xpos + ypos * 320;
  bool only38cols = !(vicreg[0x16] & 8);
  uint16_t low = only38cols ? 8 : 0;
  uint16_t high = only38cols ? 312 : 320;
  for (uint8_t x = 0; x < 3; x++) {
    uint8_t d = *data++;
    uint8_t bitval = 128;
    for (uint8_t i = 0; i < 8; i++) {
      if (xpos < low) {
        spidx += 2;
        xpos += 2;
        bitval >>= 1;
        continue;
      } else if (xpos >= high) {
        return;
      }
      bool second = (xpos + 1) < high;
      if (d & bitval) {
        uint8_t bgspriteprio = vicreg[0x1b] & bitnr;
        if (spritedatacoll[xpos] || (second && spritedatacoll[xpos + 1])) {
          // sprite - data collision
          vicreg[0x1f] |= bitnr;
        }
        if (bgspriteprio && spritedatacoll[xpos]) {
          // background prio
          spidx++;
        } else {
          if (spidx < 320 * 200) {
            bitmap[spidx] = color;
          }
          spidx++;
        }
        if (!second) {
          spidx++; // clipped half still advances the bitmap position
        } else if (bgspriteprio && spritedatacoll[xpos + 1]) {
          // background prio
          spidx++;
        } else {
          if (spidx < 320 * 200) {
            bitmap[spidx] = color;
          }
          spidx++;
        }
        uint8_t sprcoll = spritespritecoll[xpos];
        if (sprcoll != 0) {
          // sprite - sprite collision
          vicreg[0x1e] |= sprcoll | bitnr;
        }
        spritespritecoll[xpos++] = sprcoll | bitnr;
      } else {
        spidx += 2;
        xpos += 2;
      }
      bitval >>= 1;
    }
  }
}

void VIC::drawSpriteDataMC2Bits(uint8_t idxc, uint16_t &spidx, int16_t &xpos,
                                uint8_t bitnr, uint8_t *tftcolor) {
  bool only38cols = !(vicreg[0x16] & 8);
  uint16_t low = only38cols ? 8 : 0;
  uint16_t high = only38cols ? 312 : 320;
  if (xpos < low) {
    spidx += 2;
    xpos += 2;
    return;
  } else if (xpos >= high) {
    return;
  }
  // A multicolor pixel covers xpos and xpos+1. At the right edge the second
  // half can be outside the window; do not read the collision maps or write
  // the bitmap past the last visible pixel in that case.
  bool second = (xpos + 1) < high;
  if (idxc) {
    uint8_t bgspriteprio = vicreg[0x1b] & bitnr;
    if (spritedatacoll[xpos] || (second && spritedatacoll[xpos + 1])) {
      // sprite - data collision
      vicreg[0x1f] |= bitnr;
    }
    if (bgspriteprio && spritedatacoll[xpos]) {
      // background prio
      spidx++;
    } else {
      if (spidx < 320 * 200) {
        bitmap[spidx] = tftcolor[idxc];
      }
      spidx++;
    }
    if (!second) {
      spidx++; // clipped half still advances the bitmap position
    } else if (bgspriteprio && spritedatacoll[xpos + 1]) {
      // background prio
      spidx++;
    } else {
      if (spidx < 320 * 200) {
        bitmap[spidx] = tftcolor[idxc];
      }
      spidx++;
    }
    uint8_t bitnrcollxpos0 = spritespritecoll[xpos];
    uint8_t bitnrcollxpos1 = second ? spritespritecoll[xpos + 1] : 0;
    if (bitnrcollxpos0 != 0) {
      // sprite - sprite collision
      vicreg[0x1e] |= bitnrcollxpos0 | bitnr;
    }
    if (second && (bitnrcollxpos1 != 0)) {
      // sprite - sprite collision
      vicreg[0x1e] |= bitnrcollxpos1 | bitnr;
    }
    spritespritecoll[xpos++] = bitnrcollxpos0 | bitnr;
    if (second) {
      spritespritecoll[xpos++] = bitnrcollxpos1 | bitnr;
    } else {
      xpos++; // clipped half, no collision cell outside the window
    }
  } else {
    spidx += 2;
    xpos += 2;
  }
}

void VIC::drawSpriteDataMC(uint8_t bitnr, int16_t xpos, uint8_t ypos,
                           uint8_t *data, uint8_t color10, uint8_t color01,
                           uint8_t color11) {
  uint8_t tftcolor[4] = {0, color01, color10, color11};
  uint16_t spidx = xpos + ypos * 320;
  for (uint8_t x = 0; x < 3; x++) {
    uint8_t d = *data++;
    uint8_t idxc = (d & 192) >> 6;
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
    idxc = (d & 48) >> 4;
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
    idxc = (d & 12) >> 2;
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
    idxc = (d & 3);
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
  }
}

void VIC::drawSpriteDataMCDS(uint8_t bitnr, int16_t xpos, uint8_t ypos,
                             uint8_t *data, uint8_t color10, uint8_t color01,
                             uint8_t color11) {
  uint8_t tftcolor[4] = {0, color01, color10, color11};
  uint16_t spidx = xpos + ypos * 320;
  for (uint8_t x = 0; x < 3; x++) {
    uint8_t d = *data++;
    uint8_t idxc = (d & 192) >> 6;
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
    xpos -= 2;
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
    idxc = (d & 48) >> 4;
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
    xpos -= 2;
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
    idxc = (d & 12) >> 2;
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
    xpos -= 2;
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
    idxc = (d & 3);
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
    xpos -= 2;
    drawSpriteDataMC2Bits(idxc, spidx, xpos, bitnr, tftcolor);
  }
}

void VIC::drawSprites(uint8_t raster) {
  uint8_t spritesenabled = vicreg[0x15];
  uint8_t spritesdoubley = vicreg[0x17];
  uint8_t spritesdoublex = vicreg[0x1d];
  uint8_t multicolorreg = vicreg[0x1c];
  uint8_t color01 = vicreg[0x25] & 0x0f;
  uint8_t color11 = vicreg[0x26] & 0x0f;
  memset(spritespritecoll, 0, sizeof(spritespritecoll));
  uint8_t bitval = 128;
  for (int8_t nr = 7; nr >= 0; nr--) {
    if (spritesenabled & bitval) {
      uint8_t facysize = (spritesdoubley & bitval) ? 2 : 1;
      // The fetch keeps the start line it began with: a multiplexer rewrites
      // $d001+n in the middle of a slot to place the next one, which must not
      // shift the sprite that is on screen. The data pointer on the other
      // hand is read per line (see nextRasterline()), so a program can still
      // switch or blank the sprite inside the slot.
      uint8_t spry = spriteDmaYPrev[nr];
      if ((raster >= spry) && (raster < (spry + 21 * facysize))) {
        int16_t x = vicreg[0x00 + nr * 2] - 24;
        if (vicreg[0x10] & bitval) {
          x += 256;
        }
        uint8_t ypos = raster - 50;
        uint16_t dataaddr = (uint16_t)spriteDmaPtr[nr] * 64;
        uint8_t *data =
            ram + vicmem + dataaddr + ((raster - spry) / facysize) * 3;
        uint8_t col = vicreg[0x27 + nr] & 0x0f;
        if (multicolorreg & bitval) {
          if (spritesdoublex & bitval) {
            drawSpriteDataMCDS(bitval, x, ypos, data, col, color01, color11);
          } else {
            drawSpriteDataMC(bitval, x, ypos, data, col, color01, color11);
          }
        } else {
          if (spritesdoublex & bitval) {
            drawSpriteDataSCDS(bitval, x, ypos, data, col);
          } else {
            drawSpriteDataSC(bitval, x, ypos, data, col);
          }
        }
      }
    }
    bitval >>= 1;
  }
  if (vicreg[0x1f] != 0) {
    if (vicreg[0x1a] & 2) {
      vicreg[0x19] |= 0x82;
    } else {
      vicreg[0x19] |= 0x02;
    }
  }
  if (vicreg[0x1e] != 0) {
    if (vicreg[0x1a] & 4) {
      vicreg[0x19] |= 0x84;
    } else {
      vicreg[0x19] |= 0x04;
    }
  }
}

// Derives the base addresses the rasteriser uses from $d018 and $d011. Called
// whenever a program writes one of those registers and when the VIC bank is
// switched, because the rasteriser works on decoded addresses, not on $d018.
void VIC::adaptBaseAddrs(bool fromcia) {
  uint8_t val = vicreg[0x18];
  bool bmm = vicreg[0x11] & 32;
  // screenmem is used for text mode and bitmap mode
  screenmemstart = vicmem + ((val & 0xf0) << 6);
  // in bitmap mode only bit 3 selects the bitmap bank ($0000 or $2000);
  // bits 1 and 2 belong to the character base address
  bitmapstart = vicmem + ((val & 0x08) << 10);
  if ((!bmm) || fromcia) {
    // charactermem
    uint16_t charmemstart = vicmem + ((val & 0x0e) << 10);
    if ((charmemstart == 0x1800) || (charmemstart == 0x9800)) {
      charset = chrom + 0x0800;
    } else if ((charmemstart == 0x1000) || (charmemstart == 0x9000)) {
      charset = chrom;
    } else {
      charset = ram + charmemstart;
    }
  }
}

void VIC::initVarsAndRegs() {
  for (uint8_t i = 0; i < 0x40; i++) {
    vicreg[i] = 0;
  }
  vicreg[0x11] = 0x1b;
  vicreg[0x16] = 0xc8;
  vicreg[0x18] = 0x15;
  vicreg[0x19] = 0x71;
  vicreg[0x1a] = 0xf0;

  cntRefreshs.store(0, std::memory_order_release);
  vicmem = 0;
  bitmapstart = 0x2000;
  screenmemstart = 1024;
  rasterline = 0;
  vspShift = 0;
  vspApplied = false;
  vspPrevShift = 0;
  vspPrevValid = false;
  vscroll = vicreg[0x11] & 7;
  vscrollLatched = false;
  vscrollBaseRow = 0;
  vcRow = 0;
  vcRowValid = false;
  vcRowPrev = 0;
  vcRowValidPrev = false;
  rc = 0;
  rcPrev = 0;
  vcBadlineThisLine = false;
  d011LineStart = vicreg[0x11];
  charset = chrom;
  vertborder = true;
  doiactive[0] = false;
  doiactive[1] = false;
  lineSteal = 0;
  prevLineSteal = 0;
  for (uint8_t i = 0; i < 8; i++) {
    spriteDmaRemaining[i] = 0;
    spriteDmaY[i] = 0;
    spriteDmaPtr[i] = 0;
    spriteDmaYPrev[i] = 0;
  }
}

void VIC::initMemory(uint8_t *ram, const uint8_t *charrom) {
  if (bitmap != nullptr) {
    // init methods must be called only once
    return;
  }
  this->ram = ram;
  this->chrom = charrom;

  // allocate bitmap memory to be transfered to LCD
#ifdef USE_PSRAM
  if (psramFound()) {
    PlatformManager::getInstance().log(LOG_INFO, TAG, "use PSRAM for bitmap");
    bitmap = (uint8_t *)ps_malloc(320 * 200);
  } else {
    PlatformManager::getInstance().log(LOG_WARN, TAG,
                                       "no PSRAM available, allocate SRAM");
    bitmap = new uint8_t[320 * 200];
  }
#else
  bitmap = new uint8_t[320 * 200];
#endif

  // div init
  colormap = new uint8_t[1024]();
  initVarsAndRegs();
}

void VIC::init(uint8_t *ram, const uint8_t *charrom) {
  initMemory(ram, charrom);

  // init display
  PlatformManager::getInstance().log(LOG_INFO, TAG, "init display");
  display = Display::create();
  display->init();
}

void VIC::refresh() {
  dispOverlayInfo();
  display->drawBitmap(bitmap, vicreg, this->ram);
  display->drawFrame(vicreg[0x20] & 15);
  cntRefreshs.fetch_add(1, std::memory_order_release);
}

void VIC::drawOverlay(uint8_t doiidx) {
  if (!doiactive[doiidx]) {
    return;
  }
  uint8_t cline = line >> 3;
  if ((cline < doistarty[doiidx]) ||
      (cline >= doistarty[doiidx] + doih[doiidx])) {
    return;
  }
  uint8_t crow = doistartx[doiidx];
  uint8_t bgcol = doibgcol[doiidx] & 15;
  uint8_t fgcol = doicol[doiidx] & 15;
  uint16_t idxdoi = line * 320 + crow * 8;
  uint16_t tidxdoi = crow + cline * 40;
  uint8_t rowdoi = line & 7;
  for (uint8_t x = 0; x < doiw[doiidx]; x++) {
    uint8_t ch = doitextmap[tidxdoi++];
    uint16_t idxch = ch << 3;
    uint8_t data = chrom[idxch + rowdoi];
    uint8_t bitval = 128;
    for (uint8_t i = 0; i < 8; i++) {
      if (data & bitval) {
        bitmap[idxdoi++] = fgcol;
      } else {
        bitmap[idxdoi++] = bgcol;
      }
      bitval >>= 1;
    }
  }
}

void VIC::writeD011(uint8_t oldval, uint8_t newval, uint8_t cycle) {
  // A write that clears the badline condition before this rasterline has been
  // drawn cancels the badline that nextRasterline() assumed at its start.
  // River Raid switches YSCROLL away from a matching line during the line.
  bool lineBadline = (newval & 0x10) && (rasterline >= 0x30) &&
                     (rasterline <= 0xf7) && ((newval & 7) == (rasterline & 7));
  if (vcBadlineThisLine && !lineBadline) {
    vcRow = vcRowPrev;
    vcRowValid = vcRowValidPrev;
    rc = (uint8_t)((rcPrev + 1) & 7);
    vcBadlineThisLine = false;
  }
  // VSP / DMA delay: a write to $d011 that creates a badline in the middle of
  // a visible rasterline shifts the screen fetch by one character per cycle
  // after cycle 14. The CPU cycle is the number of cycles it has already
  // executed in this rasterline.
  //
  // Before the VSP handling: games such as 1942 write the play area's scroll
  // position (YSCROLL plus bit 3 as the coarse step) with the display off in
  // the middle of the frame and clear RSEL again a few lines later. Keep that
  // 4 bit value for the play area of this frame; the later RSEL-only change
  // still belongs to the border, not to the scroll position.
  bool visible = (rasterline >= 0x40) && (rasterline <= 0xf7);
  bool displayOff = (newval & 0x10) == 0;
  bool yscrollChanged = (oldval & 7) != (newval & 7);
  uint8_t value = newval & 0x0f;
  if (visible && displayOff && yscrollChanged && (value >= 3) &&
      (value <= 10)) {
    // The play area starts at the row we are in now; the new scroll value
    // shifts its pixels, but it must not pull the HUD rows above it into the
    // play area again.
    int lineBefore = (int)rasterline - 51;
    int oldDeltay = (int)(d011LineStart & 7) - 3;
    int dlBefore = lineBefore - oldDeltay;
    if (dlBefore < 0) {
      dlBefore = 0;
    }
    vscrollBaseRow = (uint8_t)(dlBefore >> 3);
    if (vscrollBaseRow > 24) {
      vscrollBaseRow = 24;
    }
    vscroll = value;
    vscrollLatched = true;
  }
  if (vspApplied) {
    // The first delayed badline of the frame defines the screen position.
    // Later writes (e.g. restoring YSCROLL right after the VSP write) do not
    // add another shift in this rasterline based renderer.
    return;
  }
  if (!(newval & 0x10)) {
    return; // display disabled
  }
  if ((rasterline < 0x30) || (rasterline > 0xf7)) {
    return;
  }
  uint8_t lineLow = rasterline & 7;
  if (lineLow != (newval & 7)) {
    return; // not a badline for this rasterline
  }
  if (lineLow == (d011LineStart & 7)) {
    return; // the badline already existed at the start of the line
  }
  // The handler chain of a patched delay loop runs across the sprite DMA
  // stalls of the previous line, so the write reaches the VIC a few cycles
  // later than the executed CPU cycles alone suggest.
  if (prevLineSteal > 0) {
    cycle = (uint8_t)(cycle + prevLineSteal);
  }
  if (cycle < 15) {
    // Games patch their delay loop a few cycles shorter to compensate the
    // sprite DMA stealing (e.g. Super Mario Bros. 64 when a sprite reaches
    // the split line). If the rasterline based timing still pushes the write
    // just before the hardware's window, dropping the fetch offset would
    // move the complete picture. Keep the previous frame's offset for such a
    // near miss instead.
    if (vspPrevValid) {
      vspShift = vspPrevShift;
      vspApplied = true;
    }
    return; // outside the DMA delay window
  }
  if (cycle > 54) {
    return; // outside the DMA delay window
  }
  // The VSP delay moves the picture to the right by one character per cycle
  // after cycle 14. The screen fetch has to start that many characters
  // earlier in the video matrix, which is the complement in the 40 column
  // ring. cycle 54 is the delay of 40 characters, i.e. no visible shift.
  uint8_t delay = cycle - 14;
  uint8_t shift = (40 - delay) % 40;
  // A scrolling play area moves by at most one character per frame. Games
  // such as Super Mario Bros. 64 fine tune the write cycle with a patched
  // delay loop; if that compensation does not land exactly as on real
  // hardware, the computed offset would jump by several characters for a
  // single frame and the whole picture twitches. Keep the previous offset
  // for such a frame; one character steps and repositions after a frame
  // without VSP stay untouched.
  if (vspPrevValid) {
    int delta = (int)shift - (int)vspPrevShift;
    if (delta > 20) {
      delta -= 40;
    } else if (delta < -20) {
      delta += 40;
    }
    if ((delta > 1) || (delta < -1)) {
      shift = vspPrevShift;
    }
  }
  vspShift = shift;
  vspApplied = true;
}

uint8_t VIC::nextRasterline() {
  rasterline++;
  if (rasterline > 311) {
    rasterline = 0;
    // VSP only shifts the fetch for the frame it was triggered in. Remember
    // the offset of the frame that just ended so the next frame can be
    // compared against it (see writeD011()).
    vspPrevShift = vspShift;
    vspPrevValid = vspApplied;
    vspShift = 0;
    vspApplied = false;
    // The latched play area scroll of the previous frame is gone.
    vscroll = vicreg[0x11] & 7;
    vscrollLatched = false;
    vscrollBaseRow = 0;
    vcRow = 0;
    vcRowValid = false;
    vcRowPrev = 0;
    vcRowValidPrev = false;
    rc = 0;
    rcPrev = 0;
    vcBadlineThisLine = false;
  }
  uint8_t d011 = vicreg[0x11];
  d011LineStart = d011;
  // The sprite data pointer is a p-access that happens in every rasterline
  // (cycles 55-58) and it applies to the data fetched for the next line. At
  // this point, the start of the line, the video matrix holds what the
  // program left after the line before - exactly what that fetch used. So the
  // rasteriser sees the pointer of the line it draws, and a program can
  // change or blank a sprite in the middle of its display.
  for (uint8_t nr = 0; nr < 8; nr++) {
    spriteDmaPtr[nr] = ram[screenmemstart + 1016 + nr];
  }
  // Keep the start line of the fetch as it was in the rasterline that was
  // just emulated; drawSprites() renders one line behind the raster counter.
  memcpy(spriteDmaYPrev, spriteDmaY, sizeof(spriteDmaY));
  vcBadlineThisLine = false;
  if (rasterline == 49) {
    denbadline = (d011 & 0x10) ? true : false;
  }
  bool rsel = d011 & 8;
  if ((rasterline == 51) && rsel && denbadline) {
    vertborder = false;
  } else if ((rasterline == 55) && (!rsel) && denbadline) {
    vertborder = false;
  } else if ((rasterline == 247) && (!rsel)) {
    vertborder = true;
  } else if ((rasterline == 251) && rsel) {
    vertborder = true;
  }
  uint8_t raster8 = (rasterline >= 256) ? 0x80 : 0;
  uint8_t raster7 = (rasterline & 0xff);
  vicreg[0x12] = raster7;
  if ((latchd012 == raster7) && ((latchd011 & 0x80) == raster8)) {
    if (vicreg[0x1a] & 1) {
      vicreg[0x19] |= 0x81;
    } else {
      vicreg[0x19] |= 0x01;
    }
  }
  // calculate cycles used by VIC
  if (!denbadline) {
    prevLineSteal = lineSteal;
    lineSteal = 0;
    return 0;
  }
  uint8_t viccycles = 0;
  uint8_t spritecycles = 0;
  // badline?
  if (((vicreg[0x11] & 7) == (rasterline & 7)) && (rasterline >= 0x30) &&
      (rasterline <= 0xf7)) {
    viccycles = 40;
    caccbadlinecnt = 8;
    vcRowPrev = vcRow;
    vcRowValidPrev = vcRowValid;
    rcPrev = rc;
    if (!vcRowValid) {
      vcRow = 0;
      vcRowValid = true;
    } else {
      vcRow = (uint8_t)((vcRow + 1) % 25);
    }
    rc = 0;
    vcBadlineThisLine = true;
  } else {
    rc = (uint8_t)((rc + 1) & 7);
  }
  // active sprites?
  uint8_t spritesenabled = vicreg[0x15];
  uint8_t spritesdoubley = vicreg[0x17];
  uint8_t mask = 0x80;
  for (int nr = 7; nr >= 0; --nr, mask >>= 1) {
    if (!(spritesenabled & mask)) {
      spriteDmaRemaining[nr] = 0;
      continue;
    }
    uint8_t height = (spritesdoubley & mask) ? 42 : 21;
    uint8_t y = vicreg[0x01 + nr * 2];
    // Start the DMA when the raster counter reaches the sprite's Y
    // coordinate. The remaining lines are tracked so a Y write during the
    // frame neither starts a fetch in the middle of a sprite nor stops an
    // already running one. A multiplexer writes the next slot's Y while the
    // current one is still being fetched (Y never matches the running line
    // there), so the fetch latches its start line and keeps it until the next
    // Y match. The data pointer is not latched, see nextRasterline().
    if ((rasterline == y) && (spriteDmaRemaining[nr] == 0)) {
      spriteDmaY[nr] = y;
      spriteDmaRemaining[nr] = height;
    }
    if (spriteDmaRemaining[nr] > 0) {
      spritecycles += 2;
      spriteDmaRemaining[nr]--;
    }
  }
  viccycles += spritecycles;
  if (viccycles > 54) {
    viccycles = 54;
  }
  // Only the sprite DMA is remembered for the VSP timing: a badline stall is
  // 40 cycles, which would move the whole handler chain into the next
  // rasterline and cannot be modelled by shifting the write cycle.
  prevLineSteal = lineSteal;
  lineSteal = spritecycles;
  return viccycles;
}

void VIC::drawRasterline() {
  if ((rasterline >= 51) && (rasterline < 251)) {
    line = rasterline - 51;
    idx = line * 320;
    if (!vertborder) {
      uint8_t d011 = vicreg[0x11];
      // The play area may have latched its own 4 bit scroll position earlier
      // in the frame (1942-style split); the HUD above the split uses the
      // normal 3 bit YSCROLL of $d011.
      uint8_t scroll = vscrollLatched ? vscroll : (d011 & 7);
      deltay = (int8_t)scroll - 3;
      bool ecm = d011 & 64;
      // The collision map is per rasterline, including the idle lines that
      // drawidleline() renders. Without resetting it here, xp would carry over
      // from the previous line and the collision writes would run past the
      // arrays into the rest of the VIC.
      xp = 0;
      if ((caccbadlinecnt > 0) || (deltay < line - 199)) {
        caccbadlinecnt--;
        memset(spritedatacoll, false, sizeof(bool) * sizeof(spritedatacoll));
        uint8_t d016 = vicreg[0x16];
        deltax = d016 & 7;
        bool bmm = d011 & 32;
        bool mcm = d016 & 16;
        // variables for the draw* methods
        int16_t dl = (int16_t)line - deltay;
        if (dl < 0) {
          dl = 0;
        }
        row = dl & 7;
        if ((!vscrollLatched) && vcRowValid) {
          // The badline counters keep the character row and the fine row
          // aligned when YSCROLL is changed mid-frame; the current YSCROLL
          // only decides where the next badline starts.
          y = vcRow;
          row = rc;
        } else {
          y = dl >> 3;
          if (vscrollLatched && (y < vscrollBaseRow)) {
            y = vscrollBaseRow;
          }
        }
        yidx = ((uint16_t)y * 40 + vspShift) & 0x3ff;
        if (ecm && (bmm || mcm)) {
          // illegal VIC-II modes
          for (uint16_t i = 0; i < 320; i++) {
            bitmap[idx++] = 0;
          }
        } else if (bmm) {
          if (mcm) {
            drawMCBitmapMode(ram + bitmapstart, ram + screenmemstart,
                             vicreg[0x21]);
          } else {
            drawStdBitmapMode(ram + bitmapstart, ram + screenmemstart);
          }
        } else {
          if ((!ecm) && (!mcm)) {
            drawStdCharMode(ram + screenmemstart, vicreg[0x21]);
          } else if ((!ecm) && mcm) {
            drawMCCharMode(ram + screenmemstart, vicreg[0x21], vicreg[0x22],
                           vicreg[0x23]);
          } else if (ecm && (!mcm)) {
            uint8_t bgColArr[] = {vicreg[0x21], vicreg[0x22], vicreg[0x23],
                                  vicreg[0x24]};
            drawExtBGColCharMode(ram + screenmemstart, bgColArr);
          }
        }
      } else {
        uint8_t ghostbyte = ecm ? ram[vicmem + 0x39ff] : ram[vicmem + 0x3fff];
        drawidleline(ghostbyte);
      }
      drawSprites(rasterline - 1);
      // draw overlay
      drawOverlay(0);
      drawOverlay(1);
    } else {
      drawemptyline();
    }
  }
}

void VIC::setOsdEnabled(bool enabled) {
  doienabled = enabled;
  if (!enabled) {
    doiactive[0] = false;
    doiactive[1] = false;
  }
}

void VIC::drawDOIBox(uint8_t *box, uint8_t x, uint8_t y, uint8_t w, uint8_t h,
                     uint8_t fgcol, uint8_t bgcol, uint16_t duration,
                     uint8_t doiidx) {
  if (!doienabled) {
    return;
  }
  doistartx[doiidx] = x;
  doistarty[doiidx] = y;
  doiw[doiidx] = w;
  doih[doiidx] = h;
  doicol[doiidx] = fgcol;
  doibgcol[doiidx] = bgcol;
  doiduration[doiidx] = ((int64_t)duration) * 1000 * 1000;
  for (uint8_t yi = 0; yi < h; yi++) {
    const uint8_t *sourceLine = &box[yi * w];
    uint8_t *destLine = &doitextmap[(y + yi) * 40 + x];
    std::copy(sourceLine, sourceLine + w, destLine);
  }
  doistarttime[doiidx] = PlatformManager::getInstance().getTimeUS();
  doiactive[doiidx] = true;
}

void VIC::dispOverlayInfoInt(uint8_t doiidx) {
  if (!doiactive[doiidx]) {
    return;
  }
  int64_t acttime = PlatformManager::getInstance().getTimeUS();
  if (acttime - doistarttime[doiidx] >= doiduration[doiidx]) {
    doiactive[doiidx] = false;
    return;
  }
}

void VIC::dispOverlayInfo() {
  dispOverlayInfoInt(1);
  dispOverlayInfoInt(0);
}
