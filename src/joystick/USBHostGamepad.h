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
  static uint8_t counter;
  uint8_t c64_joy_idx = 0;

public:
  USBHostHIDGamepadClass();
  ~USBHostHIDGamepadClass();

  uint8_t getJoyIdx();

  bool claim(uint8_t dev_addr, uint8_t idx, uint8_t protocol,
             const uint8_t *report_desc, uint16_t desc_len) override;

  void onUnmount(uint8_t dev_addr, uint8_t idx) override;
};

class USBHostHIDGamepadDriver : public JoystickDriver {
private:
  static const uint8_t C64JOYUP = 0;
  static const uint8_t C64JOYDOWN = 1;
  static const uint8_t C64JOYLEFT = 2;
  static const uint8_t C64JOYRIGHT = 3;
  static const uint8_t C64JOYFIRE = 4;

  struct Gamepad_state_t {
    uint8_t valueUp = 0;
    uint8_t valueDown = 0;
    uint8_t valueLeft = 0;
    uint8_t valueRight = 0;
    uint8_t valueFire = 0;
    uint8_t value = 0xff;
  };

  Gamepad_state_t GamepadState1;
  Gamepad_state_t GamepadState2;

  Gamepad_state_t *Gamepads[2] = {&GamepadState1, &GamepadState2};

  bool inited = false;

  USBHostHIDGamepadClass Gamepad1;
  USBHostHIDGamepadClass Gamepad2;

public:
  USBHostHIDGamepadDriver();

  void init();

  void pollGamepads();

  void updateGamepad(USBHostHIDGamepadClass *GamepadPtr,
                     Gamepad_state_t *statePtr);

  uint8_t getGamepadValue(uint8_t gamepad_idx) {
    return Gamepads[gamepad_idx % 2]->value;
  }

  uint8_t getValue();
  bool getFire2();
  bool getJoyOnlyModeButton();
};

#endif

#endif
