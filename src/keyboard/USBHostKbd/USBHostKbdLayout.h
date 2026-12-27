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

#include "board/M5UnifiedBoard.h"

#include "keyboard/C64Keycodes.h"
#include "keyboard/LinuxKeySpec.h"

// Layout table forward declarations to shut up the compiler
extern const uint8_t KeyboardLayout_da_DK[];
extern const uint8_t KeyboardLayout_de_DE[];
extern const uint8_t KeyboardLayout_en_US[];
extern const uint8_t KeyboardLayout_es_ES[];
extern const uint8_t KeyboardLayout_fr_CH[];
extern const uint8_t KeyboardLayout_fr_FR[];
extern const uint8_t KeyboardLayout_hu_HU[];
extern const uint8_t KeyboardLayout_it_IT[];
extern const uint8_t KeyboardLayout_ja_JP[];
extern const uint8_t KeyboardLayout_pt_BR[];
extern const uint8_t KeyboardLayout_pt_PT[];
extern const uint8_t KeyboardLayout_sv_SE[];

struct KBDLayout_t {
  const std::string name;
  const uint8_t *layout;
};

class ESPUSBHIDKeyboardLayout {
protected:
  std::map<KeySpec, CodeTripleS> mapping;
  std::string layoutName;
  const uint8_t *arduinoKbdLayout = nullptr;

  void addCommonKeys() {
    mapping[{(uint32_t)'a', false, false}] = C64_KEYCODE_A;
    mapping[{(uint32_t)'b', false, false}] = C64_KEYCODE_B;
    mapping[{(uint32_t)'c', false, false}] = C64_KEYCODE_C;
    mapping[{(uint32_t)'d', false, false}] = C64_KEYCODE_D;
    mapping[{(uint32_t)'e', false, false}] = C64_KEYCODE_E;
    mapping[{(uint32_t)'f', false, false}] = C64_KEYCODE_F;
    mapping[{(uint32_t)'g', false, false}] = C64_KEYCODE_G;
    mapping[{(uint32_t)'h', false, false}] = C64_KEYCODE_H;
    mapping[{(uint32_t)'i', false, false}] = C64_KEYCODE_I;
    mapping[{(uint32_t)'j', false, false}] = C64_KEYCODE_J;
    mapping[{(uint32_t)'k', false, false}] = C64_KEYCODE_K;
    mapping[{(uint32_t)'l', false, false}] = C64_KEYCODE_L;
    mapping[{(uint32_t)'m', false, false}] = C64_KEYCODE_M;
    mapping[{(uint32_t)'n', false, false}] = C64_KEYCODE_N;
    mapping[{(uint32_t)'o', false, false}] = C64_KEYCODE_O;
    mapping[{(uint32_t)'p', false, false}] = C64_KEYCODE_P;
    mapping[{(uint32_t)'q', false, false}] = C64_KEYCODE_Q;
    mapping[{(uint32_t)'r', false, false}] = C64_KEYCODE_R;
    mapping[{(uint32_t)'s', false, false}] = C64_KEYCODE_S;
    mapping[{(uint32_t)'t', false, false}] = C64_KEYCODE_T;
    mapping[{(uint32_t)'u', false, false}] = C64_KEYCODE_U;
    mapping[{(uint32_t)'v', false, false}] = C64_KEYCODE_V;
    mapping[{(uint32_t)'w', false, false}] = C64_KEYCODE_W;
    mapping[{(uint32_t)'x', false, false}] = C64_KEYCODE_X;
    mapping[{(uint32_t)'y', false, false}] = C64_KEYCODE_Y;
    mapping[{(uint32_t)'z', false, false}] = C64_KEYCODE_Z;

    mapping[{(uint32_t)'A', false, false}] = C64_KEYCODE_A;
    mapping[{(uint32_t)'B', false, false}] = C64_KEYCODE_B;
    mapping[{(uint32_t)'C', false, false}] = C64_KEYCODE_C;
    mapping[{(uint32_t)'D', false, false}] = C64_KEYCODE_D;
    mapping[{(uint32_t)'E', false, false}] = C64_KEYCODE_E;
    mapping[{(uint32_t)'F', false, false}] = C64_KEYCODE_F;
    mapping[{(uint32_t)'G', false, false}] = C64_KEYCODE_G;
    mapping[{(uint32_t)'H', false, false}] = C64_KEYCODE_H;
    mapping[{(uint32_t)'I', false, false}] = C64_KEYCODE_I;
    mapping[{(uint32_t)'J', false, false}] = C64_KEYCODE_J;
    mapping[{(uint32_t)'K', false, false}] = C64_KEYCODE_K;
    mapping[{(uint32_t)'L', false, false}] = C64_KEYCODE_L;
    mapping[{(uint32_t)'M', false, false}] = C64_KEYCODE_M;
    mapping[{(uint32_t)'N', false, false}] = C64_KEYCODE_N;
    mapping[{(uint32_t)'O', false, false}] = C64_KEYCODE_O;
    mapping[{(uint32_t)'P', false, false}] = C64_KEYCODE_P;
    mapping[{(uint32_t)'Q', false, false}] = C64_KEYCODE_Q;
    mapping[{(uint32_t)'R', false, false}] = C64_KEYCODE_R;
    mapping[{(uint32_t)'S', false, false}] = C64_KEYCODE_S;
    mapping[{(uint32_t)'T', false, false}] = C64_KEYCODE_T;
    mapping[{(uint32_t)'U', false, false}] = C64_KEYCODE_U;
    mapping[{(uint32_t)'V', false, false}] = C64_KEYCODE_V;
    mapping[{(uint32_t)'W', false, false}] = C64_KEYCODE_W;
    mapping[{(uint32_t)'X', false, false}] = C64_KEYCODE_X;
    mapping[{(uint32_t)'Y', false, false}] = C64_KEYCODE_Y;
    mapping[{(uint32_t)'Z', false, false}] = C64_KEYCODE_Z;

    mapping[{(uint32_t)'0', false, false}] = C64_KEYCODE_0;
    mapping[{(uint32_t)'1', false, false}] = C64_KEYCODE_1;
    mapping[{(uint32_t)'2', false, false}] = C64_KEYCODE_2;
    mapping[{(uint32_t)'3', false, false}] = C64_KEYCODE_3;
    mapping[{(uint32_t)'4', false, false}] = C64_KEYCODE_4;
    mapping[{(uint32_t)'5', false, false}] = C64_KEYCODE_5;
    mapping[{(uint32_t)'6', false, false}] = C64_KEYCODE_6;
    mapping[{(uint32_t)'7', false, false}] = C64_KEYCODE_7;
    mapping[{(uint32_t)'8', false, false}] = C64_KEYCODE_8;
    mapping[{(uint32_t)'9', false, false}] = C64_KEYCODE_9;

    mapping[{(uint32_t)' ', false, false}] = C64_KEYCODE_SPACE;

    mapping[{(uint32_t)'!', false, false}] = C64_KEYCODE_EXCLAIM;
    mapping[{(uint32_t)'"', false, false}] = C64_KEYCODE_QUOTEDBL;
    mapping[{(uint32_t)'#', false, false}] = C64_KEYCODE_HASH;
    mapping[{(uint32_t)'$', false, false}] = C64_KEYCODE_DOLLAR;
    mapping[{(uint32_t)'%', false, false}] = C64_KEYCODE_PERCENT;
    mapping[{(uint32_t)'&', false, false}] = C64_KEYCODE_AMPERSAND;
    mapping[{(uint32_t)'\'', false, false}] = C64_KEYCODE_QUOTE;
    mapping[{(uint32_t)'(', false, false}] = C64_KEYCODE_LEFTPAREN;
    mapping[{(uint32_t)')', false, false}] = C64_KEYCODE_RIGHTPAREN;

    mapping[{(uint32_t)'-', false, false}] = C64_KEYCODE_MINUS;
    mapping[{(uint32_t)'+', false, false}] = C64_KEYCODE_PLUS;
    mapping[{(uint32_t)'=', false, false}] = C64_KEYCODE_EQUALS;
    mapping[{(uint32_t)'[', false, false}] = C64_KEYCODE_LEFTBRACKET;
    mapping[{(uint32_t)']', false, false}] = C64_KEYCODE_RIGHTBRACKET;
    mapping[{(uint32_t)';', false, false}] = C64_KEYCODE_SEMICOLON;
    mapping[{(uint32_t)',', false, false}] = C64_KEYCODE_COMMA;
    mapping[{(uint32_t)'.', false, false}] = C64_KEYCODE_PERIOD;
    mapping[{(uint32_t)'/', false, false}] = C64_KEYCODE_SLASH;
    mapping[{(uint32_t)'>', false, false}] = C64_KEYCODE_GREATER;
    mapping[{(uint32_t)'<', false, false}] = C64_KEYCODE_LESS;
    mapping[{(uint32_t)'?', false, false}] = C64_KEYCODE_QUESTION;
    mapping[{(uint32_t)'@', false, false}] = C64_KEYCODE_AT;
    mapping[{(uint32_t)'*', false, false}] = C64_KEYCODE_ASTERISK;
    // mapping[{(uint32_t)'£', false, false}] = C64_KEYCODE_POUND; // TODO:
    // handle multibyte char
    mapping[{(uint32_t)':', false, false}] = C64_KEYCODE_COLON;

    mapping[{(uint32_t)KEY_RETURN, false, false}] = C64_KEYCODE_RETURN;
    mapping[{(uint32_t)KEY_BACKSPACE, false, false}] = C64_KEYCODE_BACKSPACE;
    mapping[{(uint32_t)KEY_ESC, false, false}] = C64_KEYCODE_BREAK;
    mapping[{(uint32_t)KEY_UP_ARROW, false, false}] = C64_KEYCODE_UP;
    mapping[{(uint32_t)KEY_DOWN_ARROW, false, false}] = C64_KEYCODE_DOWN;
    mapping[{(uint32_t)KEY_LEFT_ARROW, false, false}] = C64_KEYCODE_LEFT;
    mapping[{(uint32_t)KEY_RIGHT_ARROW, false, false}] = C64_KEYCODE_RIGHT;
    mapping[{(uint32_t)KEY_F1, false, false}] = C64_KEYCODE_F1;
    mapping[{(uint32_t)KEY_F2, false, false}] = {0xfe, 0xef,
                                                 0x01}; // C64_KEYCODE_F2;
    mapping[{(uint32_t)KEY_F3, false, false}] = C64_KEYCODE_F3;
    mapping[{(uint32_t)KEY_F4, false, false}] = {0xfe, 0xdf,
                                                 0x01}; // C64_KEYCODE_F4;
    mapping[{(uint32_t)KEY_F5, false, false}] = C64_KEYCODE_F5;
    mapping[{(uint32_t)KEY_F6, false, false}] = {0xfe, 0xbf,
                                                 0x01}; // C64_KEYCODE_F6;
    mapping[{(uint32_t)KEY_F7, false, false}] = C64_KEYCODE_F7;
    mapping[{(uint32_t)KEY_F8, false, false}] = {0xfe, 0xf7,
                                                 0x01}; // C64_KEYCODE_F8;
    // TODO: mapp additional F8-F12 keys
    mapping[{(uint32_t)KEY_HOME, false, false}] = C64_KEYCODE_HOME;
    mapping[{(uint32_t)KEY_DELETE, false, false}] = C64_KEYCODE_DEL;
    mapping[{(uint32_t)KEY_HOME, true, false}] = C64_KEYCODE_CLR;
    mapping[{(uint32_t)KEY_DELETE, true, false}] = C64_KEYCODE_INS;
  }

public:
  virtual ~ESPUSBHIDKeyboardLayout() = default;

  ESPUSBHIDKeyboardLayout(const KBDLayout_t *kbd) {
    if (!kbd) {
      arduinoKbdLayout = KBDLayouts[0].layout;
      layoutName = KBDLayouts[0].name;
    } else {
      arduinoKbdLayout = kbd->layout;
      layoutName = kbd->name;
    }
    addCommonKeys();
  }

  const std::map<KeySpec, CodeTripleS> &getMapping() const { return mapping; }
  std::string getName() const { return layoutName; }
  const uint8_t *getLayout() { return arduinoKbdLayout; }

  static constexpr const KBDLayout_t KBDLayouts[] = {
      {"en_US", KeyboardLayout_en_US}, {"fr_FR", KeyboardLayout_fr_FR},
      {"fr_CH", KeyboardLayout_fr_CH}, {"de_DE", KeyboardLayout_de_DE},
      {"es_ES", KeyboardLayout_es_ES}, {"it_IT", KeyboardLayout_it_IT},
      {"pt_PT", KeyboardLayout_pt_PT}, {"pt_BR", KeyboardLayout_pt_BR},
      {"sv_SE", KeyboardLayout_sv_SE}, {"da_DK", KeyboardLayout_da_DK},
      {"hu_HU", KeyboardLayout_hu_HU}, {"ja_JP", KeyboardLayout_ja_JP},
  };
};
