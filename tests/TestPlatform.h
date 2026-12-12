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
#ifndef TESTPLATFORM_H
#define TESTPLATFORM_H

#include <cstdint>
#include <functional>

#include "platform/Platform.h"

// A platform that does nothing: no logging, no timers, no real time. The
// tests that instantiate part of the emulator need a Platform instance, but
// none of them wants the output or the threads.
class TestPlatform : public Platform {
public:
  void log(LogLevel, const char *, const char *, ...) override {}
  uint8_t getRandomByte() override { return 0; }
  int64_t getTimeUS() override { return 0; }
  void waitUS(uint32_t) override {}
  void waitMS(uint32_t) override {}
  void feedWDT() override {}
  void startIntervalTimer(std::function<void()>, uint64_t) override {}
  void startTask(std::function<void(void *)>, uint8_t, uint8_t) override {}
};

#endif // TESTPLATFORM_H
