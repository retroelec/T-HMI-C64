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

#ifndef USB_HOST_KBD_H
#define USB_HOST_KBD_H

#include "../../Config.h"

#if defined USE_USBHID_KEYBOARD

#include "../../platform/PlatformManager.h"
#include "../C64Keycodes.h"
#include "../KeyboardDriver.h"
#include "../LinuxKeySpec.h"

#include <Arduino.h>
#include <USBHost.h>
#include <USBHostHIDKeyboard.h>

#include <map>
#include <memory>
#include <optional>

#include "./USBHostKeyboardFactory.h"

#ifndef KEYBOARD_NOTIFY_ON_CHANGE_ONLY
#define KEYBOARD_NOTIFY_ON_CHANGE_ONLY 1
#endif

// overload the usb host keyboard class with something to actually detect mount
// and dismount
class USBHostKeyboardClass : public USBHostHIDKeyboard {
public:
  // Fires on attach (runs in TinyUSB worker task; return true to claim the
  // interface)
  bool claim(uint8_t dev_addr, uint8_t idx, uint8_t protocol,
             const uint8_t *report_desc, uint16_t desc_len) override;
  // Fires on detach (TinyUSB worker context)
  void onUnmount(uint8_t dev_addr, uint8_t idx) override;
};

class ESPUSBHIDKeyboard : public KeyboardDriver {
public:
  void init() override;
  void scanKeyboard() override;
  uint8_t getKBCodeDC01() override;
  uint8_t getKBCodeDC00() override;
  uint8_t getShiftctrlcode() override;
  uint8_t getKBJoyValue() override;

private:
  USBHostKeyboardClass USBHostKeyboard;

  std::optional<CodeTripleS> getKeyCodes(uint32_t key, bool shift, bool altGr);
  void setCodes(uint8_t code1, uint8_t code2, uint8_t ctrlcode);
  std::unique_ptr<ESPUSBHIDKeyboardLayout> keyboardLayout;

  uint8_t kbcode1;
  uint8_t kbcode2;
  uint8_t shiftctrlcode;

  bool joystickActive = false;
  bool kbKeyUp = false;
  bool kbKeyDown = false;
  bool kbKeyLeft = false;
  bool kbKeyRight = false;
  bool kbKeyFire = false;
  bool ctrlDown = false;

  bool inited = false;
  uint8_t keys[6];

  uint8_t resolved_keys[6][3] = {{0}};
  const uint8_t LSHIFT_MASK = 0x02;
  const uint8_t RSHIFT_MASK = 0x20;
  const uint8_t LCTRL_MASK = 0x01;
  const uint8_t RCTRL_MASK = 0x10;
  const uint8_t LALT_MASK = 0x04;
  const uint8_t RALT_MASK = 0x40;

  bool lshift = false;
  bool rshift = false;
  bool lctrl = false;
  bool rctrl = false;
  bool lalt = false;
  bool ralt = false;

  bool capsLockActive = false; // ignored for now
};

#endif
#endif
