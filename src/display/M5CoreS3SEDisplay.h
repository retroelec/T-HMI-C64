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
#ifndef M5CORES3SEDISPLAY_H
#define M5CORES3SEDISPLAY_H

#include "../Config.h"
#ifdef USE_M5CORES3SE_DISPLAY
#include "BitmapUtils.h"
#include "DisplayDriver.h"
#include <M5Unified.h>

class M5CoreS3SEDisplay : public DisplayDriver {
private:
  static const uint16_t BORDERHEIGHT = (Config::LCDHEIGHT - 200) / 2;
  static const uint8_t BUFNUMLINES = 20;
  static const uint16_t BUFSIZE = 320 * BUFNUMLINES;

  static inline uint16_t transferBuffer[BUFSIZE] __attribute__((aligned(4)));
  uint8_t lastFrameColor = 0xff;

public:
  void init() override {
    M5.Display.setRotation(2); // landscape, ports B and C at the bottom
    M5.Display.setBrightness(128);
  }

  void drawFrame(uint8_t frameColor) override {
    if (frameColor == lastFrameColor) {
      return;
    }
    lastFrameColor = frameColor;
    uint16_t color = c64Colors[frameColor];
    M5.Display.fillRect(0, 0, 320, BORDERHEIGHT, color);
    M5.Display.fillRect(0, BORDERHEIGHT + 200, 320, BORDERHEIGHT, color);
  }

  void drawBitmap(const uint8_t *bitmap) override {
    M5.Display.startWrite();
    for (uint8_t i = 0; i < 200 / BUFNUMLINES; i++) {
      BitmapUtils::getBitmap(bitmap + (i * BUFSIZE), transferBuffer, c64Colors,
                             BUFSIZE);
      M5.Display.pushImage(0, BORDERHEIGHT + i * BUFNUMLINES, 320, BUFNUMLINES,
                           (const lgfx::rgb565_t *)transferBuffer);
    }
    M5.Display.endWrite();
  }
};
#endif

#endif // M5CORES3SEDISPLAY_H
