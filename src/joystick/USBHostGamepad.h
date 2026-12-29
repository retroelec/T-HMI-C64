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

#if !defined ESP_USB_HOST_GAMEPAD_H
#define ESP_USB_HOST_GAMEPAD_H

#include "Config.h"

#ifdef USE_USB_HOST_GAMEPAD

#include "../ExtCmdQueue.h"
#include "JoystickDriver.h"
#include "board/M5UnifiedBoard.h"

#define DEBUG_USH_GAMEPAD

class USBHostHIDGamepadDriver;
inline USBHostHIDGamepadDriver *gamepadDriverPtr = nullptr;


class USBHostHIDGamepadClass : public USBHostHIDGamepad {
private:
  static inline uint8_t counter = 0;
  uint8_t c64_joy_idx = 0;
  uint8_t c64_joy_mask = 0;
  uint8_t _last_report8[8];
  bool _has_report = false;

public:
  USBHostHIDGamepadClass();
  ~USBHostHIDGamepadClass();

  uint8_t idx();
  uint8_t mask();

  bool getLastReport(uint8_t report[8]);

  bool claim(uint8_t dev_addr, uint8_t idx, uint8_t protocol,
             const uint8_t *report_desc, uint16_t desc_len) override;

  void onUnmount(uint8_t dev_addr, uint8_t idx) override;

  void onReport(uint8_t dev_addr, uint8_t idx, const uint8_t *report, uint16_t len) override;
};



class USBHostHIDGamepadDriver : public JoystickDriver {
private:
  static const uint8_t C64JOYUP = 0;
  static const uint8_t C64JOYDOWN = 1;
  static const uint8_t C64JOYLEFT = 2;
  static const uint8_t C64JOYRIGHT = 3;
  static const uint8_t C64JOYFIRE = 4;

  bool inited = false;

public:
  USBHostHIDGamepadDriver();

  void init();

  void updateGamepad(uint8_t gamepad_idx);

  uint8_t getGamepadValue(uint8_t gamepad_idx);

  uint8_t getValue();
  bool getFire2();
  bool getJoyOnlyModeButton();
};

#endif

#endif
