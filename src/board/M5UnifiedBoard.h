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
#ifndef M5UNIFIED_BOARD_H
#define M5UNIFIED_BOARD_H

#include "../Config.h"
#ifdef ARDUINO_M5STACK_TAB5
#include "BoardDriver.h"
#include <M5Unified.h>

class M5UnifiedBoard : public BoardDriver {
public:
  void init() override { M5.begin();  }

  uint16_t getBatteryVoltage() override { return 4000; }

  void powerOff() override { M5.Power.powerOff(); }
};

#endif
#endif // M5UNIFIED_BOARD_H
