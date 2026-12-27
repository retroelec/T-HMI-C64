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

#ifndef M5UNIFIED_BOARD_H
#define M5UNIFIED_BOARD_H

#include "Config.h"

#ifdef ARDUINO_M5STACK_TAB5

#include "BoardDriver.h"

#include <M5Unified.h>

#if defined USE_USBHID_KEYBOARD || defined USE_USB_HOST_GAMEPAD
#include <Arduino.h>
#include <USBHost.h>
#endif

#if defined USE_USBHID_KEYBOARD
#include <USBHostHIDKeyboard.h>
#endif

#if defined USE_USB_HOST_GAMEPAD
#include <USBHostHIDGamepad.h>
#endif

#if defined USE_USBHID_KEYBOARD || defined USE_USB_HOST_GAMEPAD
// shared pointer for USB Host HID devices
class M5UnifiedBoard;
inline M5UnifiedBoard *boardPtr = nullptr;
#endif

class M5UnifiedBoard : public BoardDriver {
public:
  void init() override;
  void update() override;

  uint16_t getBatteryVoltage() override { return 4000; }

  void powerOff() override;
};

#endif
#endif // M5UNIFIED_BOARD_H
