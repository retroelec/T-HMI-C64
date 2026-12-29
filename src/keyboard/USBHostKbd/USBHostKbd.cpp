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

#include "USBHostKbd.h"

#if defined USE_USBHID_KEYBOARD

#if defined USE_USB_HOST_GAMEPAD
#include "joystick/USBHostGamepad.h"
extern USBHostHIDGamepadDriver *gamepadDriverPtr;
#endif


extern M5UnifiedBoard *boardPtr;


bool USBHostKeyboardClass::claim(uint8_t dev_addr, uint8_t idx,
                                 uint8_t protocol, const uint8_t *report_desc,
                                 uint16_t desc_len) {
  bool claimable =
      USBHostHIDKeyboard::claim(dev_addr, idx, protocol, report_desc, desc_len);
  if (claimable) { // is keyboard
#if defined DEBUG_USH_KEYBOARD
    printf("A keyboard was plugged in\n");
#endif
    // TODO: ExtCmdQueue something to trigger a signal in the UI
    return true;
  }
  return false;
}


void USBHostKeyboardClass::onUnmount(uint8_t dev_addr, uint8_t idx) {
#if defined DEBUG_USH_KEYBOARD
  printf("A keyboard was unplugged\n");
#endif
  // TODO: ExtCmdQueue something to trigger a signal in the UI
  USBHostHIDKeyboard::onUnmount(dev_addr, idx);
}


void ESPUSBHIDKeyboard::init() {
  if (inited)
    return;

  kbcode1 = 0xff;
  kbcode2 = 0xff;
  shiftctrlcode = 0;

  USBHostKeyboard.registerWithHost();
  USBHostKeyboard.setNotifyOnChangeOnly(KEYBOARD_NOTIFY_ON_CHANGE_ONLY != 0);

  // std::string locale = FileConfig::getHIDKeyboardLocale();
  keyboardLayout = ESPUSBHIDKeyboardFactory::createFromString("en_US");

  inited = true;
}


void ESPUSBHIDKeyboard::scanKeyboard() {

  if (!USBHostKeyboard.mounted() || !USBHostKeyboard.available())
    return;

  auto modifiers = USBHostKeyboard.getModifiers();
  USBHostKeyboard.getKeys(keys);
  USBHostKeyboard.clear();

  bool pressed = false;
  uint32_t key = 0;

  lshift = (modifiers & LSHIFT_MASK) == LSHIFT_MASK;
  rshift = (modifiers & RSHIFT_MASK) == RSHIFT_MASK;
  lctrl = (modifiers & LCTRL_MASK) == LCTRL_MASK;
  rctrl = (modifiers & RCTRL_MASK) == RCTRL_MASK;
  lalt = (modifiers & LALT_MASK) == LALT_MASK;
  ralt = (modifiers & RALT_MASK) == RALT_MASK;

  for (int i = 0; i < 6; i++) {

    if (keys[i] == 0)
      continue;

    pressed = true;

    // Those function names are abusively looooong, kudos to espressif for
    // coining it in!
    // https://github.com/espressif/arduino-esp32/blob/master/libraries/USB/src/USBHostHIDKeyboardDecode.h

    char c = usbHostHidBootReportUsageToAscii(modifiers, keys[i], 0,
                                              keyboardLayout->getLayout());

    if (c != 0) {
      key = c;
#if defined DEBUG_USH_KEYBOARD
      char str[2] = {c, 0};
      printf("Got ascii keycode 0x%02x / char 0x%02x '%s' with modifier "
             "0x%02x\n",
             keys[i], c, str, modifiers);
#endif
    } else { // virtual key ?
      c = usbHostHidKeyboardUsageToArduinoVirtualKey(keys[i]);
      if (c != 0) {
        key = c;
#if defined DEBUG_USH_KEYBOARD
        printf(
            "Got virtual keycode 0x%02x / char 0x%02x with modifier 0x%02x\n",
            keys[i], c, modifiers);
      } else {
        printf("Got Unknown keycode 0x%02x with modifier 0x%02x\n", keys[i],
               modifiers);
#endif
      }
    }
  }

  // TODO: Apply Shift Override (e.g. calculate the final state of the C64's
  // Left Shift (Row 1, Col 7) and Right Shift (Row 6, Col 4)
  //       based on the override flags of the currently pressed keys.
  bool shift = lshift || rshift;

  if (pressed) {

    // Update kbcode1/kbcode2/shiftctrlcode/joyValues

    // TODO: implement special shortcuts to toggle joystickActive
    // and trigger external callables.
    if (key == KEY_DELETE && lctrl && (lalt || ralt)) { // CTRL+ALT+DEL
      char stats_buffer[1024];
      vTaskList(stats_buffer);
      printf("Name\t\tState\tPrio\tStack\tNum\tCore\n%s\n", stats_buffer);
      printf("It is now safe to turn off your computer\n");
    }

    if (joystickActive) {
      switch (key) {
      case KEY_UP_ARROW:
        kbKeyUp = pressed;
        return;
      case KEY_DOWN_ARROW:
        kbKeyDown = pressed;
        return;
      case KEY_LEFT_ARROW:
        kbKeyLeft = pressed;
        return;
      case KEY_RIGHT_ARROW:
        kbKeyRight = pressed;
        return;
      }
    }

    bool found = false;

    if (ralt) {
      std::optional<CodeTripleS> c64Code = getKeyCodes(key, false, true);
      if (c64Code.has_value()) {
        auto [b1, b2, b3] = c64Code.value();
        if (shift) {
          b3 |= 1;
        }
        setCodes(b1, b2, b3);
        found = true;
      }
    }

    if (!found && !lalt) {
      std::optional<CodeTripleS> c64Code = getKeyCodes(key, false, false);
      if (c64Code.has_value()) {
        auto [b1, b2, b3] = c64Code.value();
        if (shift) {
          b3 |= 1;
        }
        if (lctrl) {
          b3 |= 2;
        }
        if (lalt || ralt) {
          b3 |= 4;
        }
        setCodes(b1, b2, b3);
        found = true;
      }
    }

    if (!found) {
      setCodes(0xff, 0xff, 0x00);
    }
  } else {
#if defined DEBUG_USH_KEYBOARD
    if (modifiers == 0) {
      printf("Key release\n");
    } else {
      printf("mod 0x%02x\n", modifiers);
    }
#endif
    setCodes(0xff, 0xff, 0x00);
  }
}


uint8_t ESPUSBHIDKeyboard::getKBCodeDC01() { return kbcode2; }


uint8_t ESPUSBHIDKeyboard::getKBCodeDC00() { return kbcode1; }


uint8_t ESPUSBHIDKeyboard::getShiftctrlcode() { return shiftctrlcode; }


uint8_t ESPUSBHIDKeyboard::getKBJoyValue() {

#if defined USE_USB_HOST_GAMEPAD
    if (gamepadDriverPtr) {
      return gamepadDriverPtr->getGamepadValue(1);
    }
#endif

  uint8_t value = 0xff;
  if (kbKeyUp) {
    value &= ~(1 << 0);
  }
  if (kbKeyDown) {
    value &= ~(1 << 1);
  }
  if (kbKeyLeft) {
    value &= ~(1 << 2);
  }
  if (kbKeyRight) {
    value &= ~(1 << 3);
  }
  if (ctrlDown) {
    value &= ~(1 << 4);
  }
  return value;
}


std::optional<CodeTripleS>
ESPUSBHIDKeyboard::getKeyCodes(uint32_t key, bool shift, bool altGr) {
  auto &map = keyboardLayout->getMapping();
  KeySpec spec{key, shift, altGr};
  auto it = map.find(spec);
  if (it != map.end()) {
    return it->second;
  }
#if defined DEBUG_USH_KEYBOARD
  printf("Key 0x%02x (shift=%d, altgr=%d) not found\n", (uint8_t)key, shift,
         altGr);
#endif
  return std::nullopt;
}


void ESPUSBHIDKeyboard::setCodes(uint8_t code1, uint8_t code2,
                                 uint8_t ctrlcode) {
  kbcode1 = code1;
  kbcode2 = code2;
  shiftctrlcode = ctrlcode;
}

#endif
