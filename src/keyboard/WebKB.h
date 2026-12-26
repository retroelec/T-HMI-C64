/*
 Copyright (C) 2025 uliuc <uliuc@gmx.net>
 Copyright (C) 2025-2026 retroelec <retroelec42@gmail.com> (modifications)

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
#ifndef WEBKB_H
#define WEBKB_H

#include "../Config.h"
#ifdef USE_WEB_KEYBOARD

#include "../ExtCmdQueue.h"
#include "../WiFiManager.h"
#include "KeyboardDriver.h"
#include <ESPAsyncWebServer.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <queue>
#include <tuple>

using CodeTriple = std::tuple<uint8_t, uint8_t, uint8_t>;

struct ActiveKey {
  uint8_t dc1 = 0xff;
  uint8_t dc0 = 0xff;
  uint8_t shift = 0;
  uint8_t holdTicks = 0;
  bool active = false;
};

class WebKB : public KeyboardDriver {
public:
  ~WebKB() override;

  void init() override;

  uint8_t getKBCodeDC01() override {
    uint16_t v = dc01dc00.load(std::memory_order_acquire);
    return static_cast<uint8_t>(v >> 8);
  }
  uint8_t getKBCodeDC00() override {
    uint16_t v = dc01dc00.load(std::memory_order_acquire);
    return static_cast<uint8_t>(v & 0xFF);
  }
  uint8_t getShiftctrlcode() override {
    return shiftctrlcode.load(std::memory_order_acquire);
  }
  uint8_t getKBJoyValue() override {
    return joyvalue.load(std::memory_order_acquire);
  }

  void scanKeyboard() override;

private:
  void printIPAddress();
  void startWebServer();
  void handleWebsocketMessage(void *arg, uint8_t *data, size_t len);
  bool processExtCmd(const char *name, const char *text);
  void processSingleKey(const char *type, const char *keyId, bool shift,
                        bool ctrl, bool comm);

  void setKBcodes(uint8_t sentdc01, uint8_t sentdc00) {
    uint16_t packed = (static_cast<uint16_t>(sentdc01) << 8) | sentdc00;
    dc01dc00.store(packed, std::memory_order_release);
  }

  AsyncWebSocket *ws = nullptr;

  std::atomic<uint16_t> dc01dc00{0xffff}; // high byte = dc01, low byte = dc00
  std::atomic<uint8_t> shiftctrlcode{0};
  std::atomic<uint8_t> joyvalue{0xff};
  bool shiftlock = false;
  std::queue<CodeTriple> eventQueue;
  SemaphoreHandle_t queueSem = nullptr;
  ActiveKey currentKey;
};

#endif

#endif
