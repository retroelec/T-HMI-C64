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

#pragma once

#include "USBHostKbdLayout.h"
#include "keyboard/KeyboardDriver.h"

class ESPUSBHIDKeyboardFactory {

public:
  static std::unique_ptr<ESPUSBHIDKeyboardLayout> create(uint8_t idx) {
    auto KBDLayouts = ESPUSBHIDKeyboardLayout::KBDLayouts;
    if (idx >= sizeof(KBDLayouts) / sizeof(KBDLayout_t))
      idx = 0;
    return std::make_unique<ESPUSBHIDKeyboardLayout>(&KBDLayouts[idx]);
  }

  // NOTE: 'name' is a POSIX locale e.g. "en_US", "fr_FR".
  //        See USBHostKbdLayout.h for a complete list.
  static std::unique_ptr<ESPUSBHIDKeyboardLayout>
  createFromString(std::string name) {
    auto KBDLayouts = ESPUSBHIDKeyboardLayout::KBDLayouts;
    for (int i = 0; i < sizeof(KBDLayouts) / sizeof(KBDLayout_t); i++) {
      if (name == KBDLayouts[i].name)
        return create(i);
    }
    return create(0);
  }
};
