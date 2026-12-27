/*\

  MIT License

  Copyright (c) 2027-now tobozo

  Permission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to permit persons to whom the Software is
  furnished to do so, subject to the following conditions:

  The above copyright notice and this permission notice shall be included in all
  copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  SOFTWARE.

\*/

#ifndef M5TAB5_DISPLAY_H
#define M5TAB5_DISPLAY_H

#include "../Config.h"

#include "DisplayDriver.h"
#include <cstdint>

#if defined ARDUINO_M5STACK_TAB5

#include <M5Unified.h> // https://github.com/M5Stack/M5Unified
// Load M5FX pixel processing accelerator (ppa) tools for ESP32P4
#include <LGFX_PPA.hpp> // https://github.com/tobozo/LGFX_PPA

class M5AnyDisplay : public DisplayDriver {
private:
  uint8_t lastFrameColor = c64Colors[0];

  M5Canvas canvas;
  PPA_Sprite ppa_sprite;
  PPASrm *ppa_srm = nullptr;

  int xoffset; // xposition for C64 magnified window
  int yoffset; // yposition for C64 magnified window
  int zoomFactor =
      3; // Zoom factor for emulator to M5Tab5 display [320x200]*3 = [960x600]

  void loadPaletteColors(M5Canvas *canvas) {
    assert(canvas);
    // Used for ppa native color conversion when copied to ppa_sprite
    canvas->setPaletteColor(0, c64_black);
    canvas->setPaletteColor(1, c64_white);
    canvas->setPaletteColor(2, c64_red);
    canvas->setPaletteColor(3, c64_turquoise);
    canvas->setPaletteColor(4, c64_purple);
    canvas->setPaletteColor(5, c64_green);
    canvas->setPaletteColor(6, c64_blue);
    canvas->setPaletteColor(7, c64_yellow);
    canvas->setPaletteColor(8, c64_orange);
    canvas->setPaletteColor(9, c64_brown);
    canvas->setPaletteColor(10, c64_lightred);
    canvas->setPaletteColor(11, c64_grey1);
    canvas->setPaletteColor(12, c64_grey2);
    canvas->setPaletteColor(13, c64_lightgreen);
    canvas->setPaletteColor(14, c64_lightblue);
    canvas->setPaletteColor(15, c64_grey3);
  }

public:
  void init() override {
    M5.Display.setRotation(1);    // landscape
    M5.Display.setBrightness(50); // adjust as needed

    canvas.setColorDepth(lgfx::v1::palette_8bit);
    canvas.createPalette();
    canvas.createSprite(320, 200);

    canvas.setPivot(160, 100);

    loadPaletteColors(&canvas);

    xoffset = M5.Display.width() / 2 - (canvas.width() / 2 * zoomFactor);
    yoffset = M5.Display.height() / 2 - (canvas.height() / 2 * zoomFactor);

    if (!ppa_srm) {
      ppa_srm = new PPASrm(&M5.Display, false);
      ppa_sprite.createSprite(canvas.width(), canvas.height());
    }
  }
  void drawFrame(uint8_t frameColor) override {
    if (frameColor == lastFrameColor) {
      return;
    }
    lastFrameColor = frameColor;
    auto color16 = c64Colors[frameColor];

    // TODO: preselect default orientation on display init to match scan
    // direction when rendering the frame.
    // NOTE: if that ascii drawing doesn't make sense, it's probably because
    // clang-format ruined it.
    //
    // clang-format off
    //                    Landscape mode                                          Portrait mode
    //     ________________________________________________     ________________________________________________
    //     |                    1                         |     |    |               3                    |    |
    //     |______________________________________________|     |    |____________________________________|    |
    //     |    |                                    |    |     |    |                                    |    |
    //     |    |                                    |    |     |    |                                    |    |
    //     |    |       |                            |    |     |    |      ---------------->             |    |
    //     |    |       |                            |    |     |    |                                    |    |
    //     |  2 |       | Scan direction             |  3 |     |  1 |       Scan direction               |  4 |
    //     |    |       |                            |    |     |    |                                    |    |
    //     |    |       V                            |    |     |    |                                    |    |
    //     |    |                                    |    |     |    |                                    |    |
    //     |    |____________________________________|    |     |    |____________________________________|    |
    //     |    |               4                    |    |     |    |               2                    |    |
    //     |____|____________________________________|____|     |____|____________________________________|____|
    //
    // clang-format on

    // Landscape mode
    M5.Display.fillRect(0, 0, M5.Display.width(), yoffset, color16);
    M5.Display.fillRect(0, yoffset, xoffset, M5.Display.height() - yoffset,
                        color16);
    M5.Display.fillRect(M5.Display.width() - xoffset, yoffset, xoffset,
                        M5.Display.height() - yoffset, color16);
    M5.Display.fillRect(xoffset, M5.Display.height() - yoffset,
                        M5.Display.width() - 2 * xoffset, yoffset, color16);
    // TODO: implement portrait mode
  }

  void drawBitmap(const uint8_t *bitmap) override {
    canvas.setBuffer((uint8_t *)bitmap, 320, 200, 8);
    canvas.pushSprite(&ppa_sprite, 0, 0); // 8bpp -> 16bpp
    ppa_srm->setRotation(0); // ppa operations use native orientation, which is
                             // portrait on M5Tab5
    // TODO: track errors, ppa_srm->pushSRM() returns bool()
    ppa_srm->pushSRM(&ppa_sprite, xoffset, yoffset, zoomFactor,
                     zoomFactor); // magnify & push
  }
  void reconfigureSPI() override {
    /* TODO: deinit display before BoardManager calls M5.Power.powerOff() */
  };
};
#endif
#endif // M5TAB5_DISPLAY_H
