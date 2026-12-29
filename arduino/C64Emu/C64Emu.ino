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

#undef CONFIG_LOG_MAXIMUM_LEVEL
#define CONFIG_LOG_MAXIMUM_LEVEL 5

#include "C64Emu.h"
#include "platform/PlatformFactory.h"
#include "platform/PlatformManager.h"
#include <esp_heap_caps.h>

static const char *TAG = "T-HMI-C64";

TaskHandle_t core0TaskHandle;

C64Emu c64Emu;

void core0Task(void *param) {
  PlatformManager::initialize(PlatformNS::create());
  try {
    c64Emu.setup();
  } catch (...) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG, "setup() failed");
    while (true) {
      PlatformManager::getInstance().waitMS(500);
    }
  }
  vTaskDelay(pdMS_TO_TICKS(1000));
  PlatformManager::getInstance().log(
      LOG_INFO, TAG, "setup() running on core %d", xPortGetCoreID());
  PlatformManager::getInstance().log(LOG_INFO, TAG, "setup done");
#if defined(ESP_PLATFORM)
  // how much is left for the emulation: the boards without PSRAM (CYD) are
  // tight, and a ROM that does not fit would show up here
  PlatformManager::getInstance().log(
      LOG_INFO, TAG, "free heap: %u, largest block: %u",
      heap_caps_get_free_size(MALLOC_CAP_8BIT),
      heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
#endif

  while (true) {
    c64Emu.loop();
  }
}

void setup() {
  Serial.begin(115200);
  vTaskDelay(pdMS_TO_TICKS(500));
  xTaskCreatePinnedToCore(core0Task, "core0Task", 8192, nullptr, 1,
                          &core0TaskHandle, 0);
}

void loop() {}
