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
#include "../Config.h"
#ifdef USE_SDL_KEYBOARD
#include "../ExtCmd.h"
#include "../ExtCmdQueue.h"
#include "../FileConfig.h"
#include "C64PasteMapping.h"
#include "SDLKB.h"
#include "SDLKeyboardFactory.h"
#include "SDLKeyboardLayout.h"
#include "platform/PlatformManager.h"
#include <SDL2/SDL.h>
#include <cstdint>
#include <mutex>
#include <optional>
#include <queue>

static const char *TAG = "SDLKB";

static const uint8_t CHARPIXSIZE = 4;
#ifdef USE_SDL_DISPLAY
extern void drawChar(SDL_Renderer *ren, uint16_t c, uint16_t x, uint16_t y,
                     uint8_t size);
#endif

SDLKB::SDLKB() = default;
SDLKB::~SDLKB() = default;

void SDLKB::setCodes(uint8_t code1, uint8_t code2, uint8_t ctrlcode) {
  kbcode1 = code1;
  kbcode2 = code2;
  shiftctrlcode = ctrlcode;
}

std::optional<CodeTripleS> SDLKB::getKeyCodes(uint32_t key, bool shift,
                                              bool altGr) {
  auto &map = keyboardLayout->getMapping();
  KeySpec spec{key, shift, altGr};
  auto it = map.find(spec);
  if (it != map.end()) {
    return it->second;
  }
  return std::nullopt;
}

void SDLKB::handleKeyEvent(SDL_Keysym keysym, SDL_Keymod mod, bool pressed) {
  SDL_Keycode key = keysym.sym;
  ExtCmdQueue::ExternalCmd extcmd;
#ifdef USE_SDL_DISPLAY
  if (attachwinopen) {
    SDL_SetRenderDrawColor(attachrenderer, 0, 0, 50, 255);
    SDL_RenderClear(attachrenderer);
    uint16_t startX = 20;
    uint16_t y = 40;
    for (uint8_t i = 0; i < strlen(diskname); i++) {
      uint16_t ch = (unsigned char)diskname[i];
      if (ch >= 97 && ch <= 122) {
        ch += 160;
      }
      drawChar(attachrenderer, ch, startX + i * (8 * CHARPIXSIZE + 2), y,
               CHARPIXSIZE);
    }
    uint16_t cursorX =
        startX + (uint16_t)strlen(diskname) * (8 * CHARPIXSIZE + 2);
    SDL_SetRenderDrawColor(attachrenderer, 255, 0, 0, 255);
    SDL_RenderDrawLine(attachrenderer, cursorX, y, cursorX,
                       y + 8 * CHARPIXSIZE);
    SDL_RenderPresent(attachrenderer);
    if (pressed) {
      if (key == SDLK_BACKSPACE) {
        size_t len = strlen(diskname);
        if (len > 0) {
          diskname[len - 1] = '\0';
        }
      } else if (key == SDLK_RETURN) {
        if (attachrenderer) {
          SDL_DestroyRenderer(attachrenderer);
        }
        if (attachwin) {
          SDL_DestroyWindow(attachwin);
        }
        attachwinopen = false;
        openattachwin = false;
        if (strlen(diskname) == 0) {
          extcmd.cmd = ExtCmd::DETACHD64;
        } else {
          extcmd.cmd = ExtCmd::ATTACHD64;
          std::copy(diskname, diskname + strlen(diskname) + 1,
                    &extcmd.param[2]);
        }
        ExtCmdQueue::getInstance().push(extcmd);
      } else {
        if (strlen(diskname) < DISKNAMEMAXLEN - 1) {
          uint8_t ch = (uint8_t)key;
          if ((ch >= 97 && ch <= 122) || (ch >= 48 && ch <= 57)) {
            size_t len = strlen(diskname);
            diskname[len] = key;
            diskname[len + 1] = '\0';
          }
        }
      }
    }
    return;
  }
#endif
  if (pressed) {
    if (mod & KMOD_RCTRL) {
      // help + quit
      if (key == SDLK_h) {
        const uint8_t help[] = "\x93\x5\r"
                               "          **** HELP PAGE ****\r\r"
                               "RCTRL-H FOR THIS HELP PAGE\r"
                               "RCTRL-Q TO QUIT THE EMULATOR\r"
                               "RCTRL-L TO LOAD A PROGRAM\r"
                               "        (SEE CONFIG::PATH, README.MD)\r"
                               "RCTRL-S TO SAVE A PROGRAM\r"
                               "RCTRL-T TO LIST PROGRAMS\r"
                               "RCTRL-A TO ATTACH/DETACH A D64 FILE\r"
                               "RCTRL-R TO RESET THE EMULATOR\r"
                               "RCTRL-, TO DECREMENT SOUND VOLUME\r"
                               "RCTRL-. TO INCREMENT SOUND VOLUME\r"
                               "RCTRL-K TO SWITCH BETWEEN KB-JOYSTICK\r"
                               "        IN PORT 1, IN PORT 2, NO\r"
                               "        JOYSTICK. CURSOR AND CTRL KEYS\r"
                               "        ARE USED AS JOYSTICK KEYS\r"
                               "RCTRL-J TO SWITCH BETWEEN JOYSTICK\r"
                               "        IN PORT 1, IN PORT 2, NO\r"
                               "        JOYSTICK\r"
                               "RCTRL-P TO PAUSE\r"
                               "RCTRL-I TO TOGGLE SPRITE NUMBERS\r"
                               "RCTRL-V TO PASTE\r"
                               "COMMODORE KEY = LEFT ALT\r\x9a\0";
        extcmd.cmd = ExtCmd::WRITETEXT;
        int16_t helpsize = sizeof(help);
        uint8_t *helpptr = (uint8_t *)help;
        while (helpsize > 0) {
          uint8_t numBytes = (helpsize > 250) ? 250 : helpsize;
          memcpy(&extcmd.param[2], helpptr, numBytes);
          extcmd.param[2 + numBytes] = '\0';
          ExtCmdQueue::getInstance().push(extcmd);
          helpsize -= 250;
          helpptr += 250;
        }
      } else if (key == SDLK_q) {
        exit(0);
      }
      // "external command" keys
      else if (key == SDLK_l) {
        extcmd.cmd = ExtCmd::LOAD;
        ExtCmdQueue::getInstance().push(extcmd);
      } else if (key == SDLK_s) {
        extcmd.cmd = ExtCmd::SAVE;
        ExtCmdQueue::getInstance().push(extcmd);
      } else if (key == SDLK_t) {
        extcmd.cmd = ExtCmd::LIST;
        ExtCmdQueue::getInstance().push(extcmd);
      } else if (key == SDLK_a) {
#ifdef USE_SDL_DISPLAY
        if (!attachwinopen && !openattachwin) {
          std::lock_guard<std::mutex> lock(attachWinMutex);
          openattachwin = true;
          diskname[0] = '\0';
        }
#endif
      } else if (key == SDLK_r) {
        extcmd.cmd = ExtCmd::RESET;
        ExtCmdQueue::getInstance().push(extcmd);
      } else if (key == SDLK_d) {
        extcmd.cmd = ExtCmd::SWITCHDEBUG;
        ExtCmdQueue::getInstance().push(extcmd);
      } else if (key == SDLK_COMMA) {
        extcmd.cmd = ExtCmd::DECVOLUME;
        extcmd.param[0] = 10;
        ExtCmdQueue::getInstance().push(extcmd);
      } else if (key == SDLK_PERIOD) {
        extcmd.cmd = ExtCmd::INCVOLUME;
        extcmd.param[0] = 10;
        ExtCmdQueue::getInstance().push(extcmd);
      } else if (key == SDLK_p) {
        extcmd.cmd = ExtCmd::PAUSE;
        ExtCmdQueue::getInstance().push(extcmd);
      } else if (key == SDLK_i) {
        extcmd.cmd = ExtCmd::SPECIAL2;
        ExtCmdQueue::getInstance().push(extcmd);
      } else if (key == SDLK_v) {
        // Paste: read clipboard text, convert it to C64 key codes and queue
        // them
        char *clipText = SDL_GetClipboardText();
        if (clipText) {
          pasteActive = true;
          // Clear the event queue during paste to avoid interference
          while (!eventQueue.empty()) {
            eventQueue.pop();
          }
          const char *ptr = clipText;
          while (*ptr) {
            uint32_t cp = decodeUtf8Char(ptr);
            if (cp == 0) {
              continue;
            }
            auto code = getC64CodeForChar(cp);
            if (code.has_value()) {
              pasteQueue.push(code.value());
            }
          }
          SDL_free(clipText);
        }
      } else if (key == SDLK_k) {
        switch (kbjoystickmode) {
        case ExtCmd::KBJOYSTICKMODEOFF:
          kbjoystickmode = ExtCmd::KBJOYSTICKMODE1;
          extcmd.cmd = ExtCmd::KBJOYSTICKMODE1;
          ExtCmdQueue::getInstance().push(extcmd);
          break;
        case ExtCmd::KBJOYSTICKMODE1:
          kbjoystickmode = ExtCmd::KBJOYSTICKMODE2;
          extcmd.cmd = ExtCmd::KBJOYSTICKMODE2;
          ExtCmdQueue::getInstance().push(extcmd);
          break;
          break;
        case ExtCmd::KBJOYSTICKMODE2:
          kbjoystickmode = ExtCmd::KBJOYSTICKMODEOFF;
          extcmd.cmd = ExtCmd::KBJOYSTICKMODEOFF;
          ExtCmdQueue::getInstance().push(extcmd);
          break;
        default:
          break;
        }
        if (kbjoystickmode != ExtCmd::KBJOYSTICKMODEOFF) {
          joystickActive = true;
        } else {
          joystickActive = false;
        }
      } else if (key == SDLK_j) {
        switch (joystickmode) {
        case ExtCmd::JOYSTICKMODEOFF:
          joystickmode = ExtCmd::JOYSTICKMODE1;
          extcmd.cmd = ExtCmd::JOYSTICKMODE1;
          ExtCmdQueue::getInstance().push(extcmd);
          break;
        case ExtCmd::JOYSTICKMODE1:
          joystickmode = ExtCmd::JOYSTICKMODE2;
          extcmd.cmd = ExtCmd::JOYSTICKMODE2;
          ExtCmdQueue::getInstance().push(extcmd);
          break;
        case ExtCmd::JOYSTICKMODE2:
          joystickmode = ExtCmd::JOYSTICKMODEOFF;
          extcmd.cmd = ExtCmd::JOYSTICKMODEOFF;
          ExtCmdQueue::getInstance().push(extcmd);
          break;
        default:
          break;
        }
      }
    } else {
      if (joystickActive) {
        switch (key) {
        case SDLK_RIGHT:
        case SDLK_LEFT:
        case SDLK_DOWN:
        case SDLK_UP:
        case SDLK_LCTRL:
          return;
        }
      }
      // C64 keys
      bool found = false;
      if (!((mod & KMOD_LCTRL) || (mod & KMOD_LALT))) {
        bool shift = (SDL_GetModState() & KMOD_SHIFT);
        bool altGr = (SDL_GetModState() & KMOD_RALT);
        std::optional<CodeTripleS> c64Code = getKeyCodes(key, shift, altGr);
        if (c64Code.has_value()) {
          auto [b1, b2, b3] = c64Code.value();
          setCodes(b1, b2, b3);
          found = true;
        }
      }
      if ((!found) &&
          ((mod & KMOD_SHIFT) || (mod & KMOD_LCTRL) || (mod & KMOD_LALT))) {
        // fallback: no mapping found, but modifier shift, (left) ctrl or
        // commodore (= left alt) pressed?
        std::optional<CodeTripleS> c64Code = getKeyCodes(key, false, false);
        if (c64Code.has_value()) {
          auto [b1, b2, b3] = c64Code.value();
          if (mod & KMOD_SHIFT) {
            b3 |= 1;
          } else if (mod & KMOD_LCTRL) {
            b3 |= 2;
          } else if (mod & KMOD_LALT) {
            b3 |= 4;
          }
          setCodes(b1, b2, b3);
        }
      }
    }
  } else {
    setCodes(0xff, 0xff, 0x00);
  }
}

static uint8_t helpbox[] =
    "\x55\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43"
    "\x43\x43\x43\x43\x43\x43\x43\x49"
    "\x42 \x12\x3\x14\x12\xc\x2d\x8 \x6\xf\x12 \x8\x5\xc\x10 \x42"
    "\x4a\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43"
    "\x43\x43\x43\x43\x43\x43\x43\x4b";

void SDLKB::printHelpHint() {
  ExtCmdQueue::ExternalCmd extcmd;
  extcmd.cmd = ExtCmd::WRITEOSD;
  extcmd.param[2] = 9;
  extcmd.param[3] = 5;
  extcmd.param[4] = 20;
  extcmd.param[5] = 3;
  extcmd.param[6] = 1;
  extcmd.param[7] = 0;
  extcmd.param[8] = 5;
  extcmd.param[9] = 0;
  extcmd.param[10] = 1;
  memcpy(&extcmd.param[11], helpbox, 20 * 3);
  ExtCmdQueue::getInstance().push(extcmd);
}

void SDLKB::init() {
  kbcode1 = 0xff;
  kbcode2 = 0xff;
  shiftctrlcode = 0;
  SDL_InitSubSystem(SDL_INIT_EVENTS);
  printHelpHint();
  std::string sdlkeyboardlayout = FileConfig::getSdlKeyboardLayout();
  keyboardLayout = SDLKeyboardFactory::createFromString(sdlkeyboardlayout);
}

void SDLKB::syncAndCreateAttachWinSDL() {
  // synchronize SDL events with the main thread
  SDL_Event ev;
  while (SDL_PollEvent(&ev)) {
    std::lock_guard<std::mutex> lock(eventMutex);
    eventQueue.push(ev);
  }
#ifdef USE_SDL_DISPLAY
  // create the attach window when needed
  if (openattachwin) {
    std::lock_guard<std::mutex> lock(attachWinMutex);
    openattachwin = false;
    attachwin =
        SDL_CreateWindow("attach disk, enter d64 name", SDL_WINDOWPOS_CENTERED,
                         SDL_WINDOWPOS_CENTERED, 400, 200, 0);
    if (!attachwin) {
      PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                         "error creating attach window");
      return;
    }
    attachrenderer =
        SDL_CreateRenderer(attachwin, -1, SDL_RENDERER_ACCELERATED);
    attachwinopen = true;
  }
#endif
}

void SDLKB::scanKeyboard() {
  std::lock_guard<std::mutex> lock(eventMutex);

  // Prioritize paste: during paste, no regular events are processed
  // to avoid interference
  if (pasteActive) {
    // Clear the event queue
    while (!eventQueue.empty()) {
      eventQueue.pop();
    }
    if (pasteStepCounter == 0) {
      // Press the next key from the paste queue
      if (!pasteQueue.empty()) {
        CodeTripleS code = pasteQueue.front();
        pasteQueue.pop();
        setCodes(code.dc00, code.dc01, code.modifier);
        // Keep the key pressed for 3 scan cycles (~24ms) to ensure the
        // C64 kernel reliably detects it (IRQ occurs every ~16-20ms)
        pasteStepCounter = 3;
      } else {
        // Paste finished
        pasteActive = false;
        setCodes(0xff, 0xff, 0x00);
      }
    } else {
      pasteStepCounter--;
      if (pasteStepCounter == 0) {
        // Release the key; next scan cycle will pick the next one
        setCodes(0xff, 0xff, 0x00);
      }
    }
    return;
  }

  while (!eventQueue.empty()) {
    auto ev = eventQueue.front();
    eventQueue.pop();
    if (ev.type == SDL_QUIT) {
      exit(0);
    } else if (ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP) {
      handleKeyEvent(ev.key.keysym, SDL_GetModState(), ev.type == SDL_KEYDOWN);
    }
  }
}

uint8_t SDLKB::getKBCodeDC01() { return kbcode2; }

uint8_t SDLKB::getKBCodeDC00() { return kbcode1; }

uint8_t SDLKB::getShiftctrlcode() { return shiftctrlcode; }

uint8_t SDLKB::getKBJoyValue() {
  const uint8_t *state = SDL_GetKeyboardState(NULL);
  uint8_t value = 0xff;
  if (state[SDL_SCANCODE_UP]) {
    value &= ~(1 << 0);
  }
  if (state[SDL_SCANCODE_DOWN]) {
    value &= ~(1 << 1);
  }
  if (state[SDL_SCANCODE_LEFT]) {
    value &= ~(1 << 2);
  }
  if (state[SDL_SCANCODE_RIGHT]) {
    value &= ~(1 << 3);
  }
  if (state[SDL_SCANCODE_LCTRL]) {
    value &= ~(1 << 4);
  }
  return value;
}
#endif
