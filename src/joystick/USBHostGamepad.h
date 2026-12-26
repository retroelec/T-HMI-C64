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

#include "../Config.h"
#include "../ExtCmdQueue.h"
#include "platform/PlatformManager.h"

#ifdef USE_USB_HOST_GAMEPAD

#include <Arduino.h>
#include <USBHost.h>
#include <USBHostHIDGamepad.h>

class USBHostHIDGamepadClass : public USBHostHIDGamepad {
public:
  // Fires on attach (runs in TinyUSB worker task; return true to claim the
  // interface)
  bool claim(uint8_t dev_addr, uint8_t idx, uint8_t protocol,
             const uint8_t *report_desc, uint16_t desc_len) override {

    bool claimable = USBHostHIDGamepad::claim(dev_addr, idx, protocol,
                                              report_desc, desc_len);

    if (claimable) { // is gamepad
      printf("A gamepad was plugged in");
      // TODO: trigger a joystick setup or load existing config
      ExtCmdQueue::ExternalCmd extcmd;
      extcmd.cmd = ExtCmd::JOYSTICKMODE2;
      ExtCmdQueue::getInstance().push(extcmd);
      return true;
    }
    return false;
  }

  // Fires on detach (TinyUSB worker context)
  void onUnmount(uint8_t dev_addr, uint8_t idx) override {
    printf("A gamepad was unplugged");
    ExtCmdQueue::ExternalCmd extcmd;
    extcmd.cmd = ExtCmd::JOYSTICKMODEOFF;
    ExtCmdQueue::getInstance().push(extcmd);
    USBHostHIDGamepad::onUnmount(dev_addr, idx);
  }
};

class USBHostHIDGamepadDriver : public JoystickDriver {
private:
  static const uint8_t C64JOYUP = 0;
  static const uint8_t C64JOYDOWN = 1;
  static const uint8_t C64JOYLEFT = 2;
  static const uint8_t C64JOYRIGHT = 3;
  static const uint8_t C64JOYFIRE = 4;

  uint8_t valueUp = 0;
  uint8_t valueDown = 0;
  uint8_t valueLeft = 0;
  uint8_t valueRight = 0;
  uint8_t valueFire = 0;
  uint8_t value = 0xff;

  bool inited = false;

  USBHostHIDGamepadClass Gamepad;

public:
  void init() {
    if (inited)
      return;

    Gamepad.registerWithHost();
    Gamepad.setNotifyOnChangeOnly(true);

    if (!USBHost.begin()) {
      PlatformManager::getInstance().log(LOG_INFO, "m5gfx",
                                         "USBHost.begin() failed");
      return;
    }

    inited = true;
  };

  uint8_t scanGamepad() {

    USBHost.task(); // TODO: time this

    if (!Gamepad.mounted())
      return 0xff;

    if (!Gamepad.available())
      return value; // return last value, nothing changed since last polling

    uint16_t n = Gamepad.reportLength();
    printf("[poll] len=%u hex:", (unsigned)n);
    for (uint16_t i = 0; i < n && i < 24; i++) {
      printf(" %02x", (unsigned)Gamepad.reportData()[i]);
    }
    printf(" | btn16=0x%04x", (unsigned)Gamepad.getButtons16());

    int8_t lx, ly, rx, ry;
    Gamepad.getSticks8(&lx, &ly, &rx, &ry, false);
    printf(" | L(%d,%d) R(%d,%d)", (int)lx, (int)ly, (int)rx, (int)ry);

    printf("\n");

    {
      // clang-format off
      // SNES gamepad clone
      // neutral => 01 80 80 7f 7f 0f 00 00 | btn16=0x8001 | L(0,0) R(-1,-1)
      //   left  => 01 80 80 00 7f 0f 00 00 | btn16=0x8001 | L(0,0) R(-128,-1)  Gamepad.reportData()[3]==00
      //   right => 01 80 80 ff 7f 0f 00 00 | btn16=0x8001 | L(0,0) R(127,-1)   Gamepad.reportData()[3]==ff
      //   up    => 01 80 80 7f 00 0f 00 00 | btn16=0x8001 | L(0,0) R(-1,-128)  Gamepad.reportData()[4]==00
      //   down  => 01 80 80 7f ff 0f 00 00 | btn16=0x8001 | L(0,0) R(-1,127)   Gamepad.reportData()[4]==ff
      //   btnX  => 01 80 80 7f 7f 1f 00 00 | btn16=0x8001 | L(0,0) R(-1,-1)    Gamepad.reportData()[5]==1f
      //   btnA  => 01 80 80 7f 7f 2f 00 00 | btn16=0x8001 | L(0,0) R(-1,-1)    Gamepad.reportData()[5]==2f
      //   btnB  => 01 80 80 7f 7f 4f 00 00 | btn16=0x8001 | L(0,0) R(-1,-1)    Gamepad.reportData()[5]==4f
      //   btnY  => 01 80 80 7f 7f 8f 00 00 | btn16=0x8001 | L(0,0) R(-1,-1)    Gamepad.reportData()[5]==8f
      // clang-format on

      valueUp = (Gamepad.reportData()[4] == 0x00) ? 0x00 : 0x01;
      valueDown = (Gamepad.reportData()[4] == 0xff) ? 0x00 : 0x01;
      valueLeft = (Gamepad.reportData()[3] == 0x00) ? 0x00 : 0x01;
      valueRight = (Gamepad.reportData()[3] == 0xff) ? 0x00 : 0x01;
      valueFire = (Gamepad.reportData()[5] != 0x0f)
                      ? 0x00
                      : 0x01; // any of the X/A/B/Y buttons
    }

    Gamepad.clear(); // mark this report as read

    value = 0xff;
    if (valueUp == 0) {
      value &= ~(1 << C64JOYUP);
    }
    if (valueDown == 0) {
      value &= ~(1 << C64JOYDOWN);
    }
    if (valueLeft == 0) {
      value &= ~(1 << C64JOYLEFT);
    }
    if (valueRight == 0) {
      value &= ~(1 << C64JOYRIGHT);
    }
    if (valueFire == 0) {
      value &= ~(1 << C64JOYFIRE);
    }
    return value;
  }

  uint8_t getValue() { return scanGamepad(); }
  bool getFire2() {
    // TODO: implement one of the extra buttons
    return false;
  }
  bool getJoyOnlyModeButton() {
    // TODO: implement one of the extra buttons
    return false;
  }
};

#endif

#endif
