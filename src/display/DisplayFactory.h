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
#ifndef DISPLAYFACTORY_H
#define DISPLAYFACTORY_H

#include "../Config.h"
#include "DisplayDriver.h"
#if defined(USE_ST7789V)
#include "ST7789V.h"
#elif defined(USE_RM67162)
#include "RM67162.h"
#elif defined(USE_ILI9341)
#include "ILI9341.h"
#elif defined(USE_ST7789VSERIAL)
#include "ST7789VSerial.h"
#elif defined(USE_SDL_DISPLAY)
#include "SDLDisplay.h"
#elif defined(USE_LEDMATRIXDISPLAY)
#include "LEDMatrixDisplay.h"
#elif defined(USE_RPILED_DISPLAY)
#include "RPiLEDMatrixDisplay.h"
#elif defined(USE_NOTCURSES_DISPLAY)
#include "NotcursesDisplay.h"
#elif defined(USE_TERMINALTEXT_DISPLAY)
#include "TerminalTextDisplay.h"
#elif defined(USE_M5GFX)
#include "M5Display.h"
#elif defined(USE_M5CORES3SE_DISPLAY)
#include "M5CoreS3SEDisplay.h"
#elif defined(USE_NODISPLAY)
#include "NoDisplay.h"
#else
#error "no valid display driver defined"
#endif

namespace Display {
DisplayDriver *create() {
#if defined(USE_ST7789V)
  return new ST7789V();
#elif defined(USE_RM67162)
  return new RM67162();
#elif defined(USE_ILI9341)
  return new ILI9341();
#elif defined(USE_ST7789VSERIAL)
  return new ST7789VSerial();
#elif defined(USE_SDL_DISPLAY)
  return new SDLDisplay();
#elif defined(USE_LEDMATRIXDISPLAY)
  return new LEDMatrixDisplay();
#elif defined(USE_RPILED_DISPLAY)
  return new RPiLEDMatrixDisplay();
#elif defined(USE_NOTCURSES_DISPLAY)
  return new NotcursesDisplay();
#elif defined(USE_TERMINALTEXT_DISPLAY)
  return new TerminalTextDisplay();
#elif defined(USE_M5GFX)
  return new M5AnyDisplay();
#elif defined(USE_M5CORES3SE_DISPLAY)
  return new M5CoreS3SEDisplay();
#elif defined(USE_NODISPLAY)
  return new NoDisplay();
#endif
}
} // namespace Display

#endif // DISPLAYFACTORY_H
