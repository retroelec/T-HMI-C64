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
#ifndef KEYBOARDFACTORY_H
#define KEYBOARDFACTORY_H

#include "../Config.h"
#include "KeyboardDriver.h"
#if defined(USE_BLEWEB_KEYBOARD)
#include "BLEWebKB.h"
#elif defined(USE_BLE_KEYBOARD)
#include "BLEKB.h"
#elif defined(USE_SDL_KEYBOARD)
#include "SDLKB.h"
#elif defined(USE_WEB_KEYBOARD)
#include "WebKB.h"
#elif defined(USE_NOTCURSES_KEYBOARD)
#include "NotcursesKB.h"
#elif defined(USE_TERMINALTEXT_KEYBOARD)
#include "TerminalTextKB.h"
#elif defined USE_USBHID_KEYBOARD
#include "../joystick/USBHostGamepad.h"
#include "USBHostKbd/USBHostKbd.h"
#elif defined(USE_NO_KEYBOARD)
#include "NoKB.h"
#else
#error "no valid keyboard driver defined"
#endif

namespace Keyboard {
KeyboardDriver *create() {
#if defined(USE_BLEWEB_KEYBOARD)
  return new BLEWebKB();
#elif defined(USE_BLE_KEYBOARD)
  return new BLEKB();
#elif defined(USE_SDL_KEYBOARD)
  return new SDLKB();
#elif defined(USE_WEB_KEYBOARD)
  return new WebKB();
#elif defined(USE_NOTCURSES_KEYBOARD)
  return new NotcursesKB();
#elif defined(USE_TERMINALTEXT_KEYBOARD)
  return new TerminalTextKB();
#elif defined USE_USBHID_KEYBOARD
  return new ESPUSBHIDKeyboard();
#elif defined(USE_NO_KEYBOARD)
  return new NoKB();
#endif
}
} // namespace Keyboard

#endif // KEYBOARDFACTORY_H
