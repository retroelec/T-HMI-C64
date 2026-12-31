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
#include "C64Emu.h"
#include "Config.h"
#include "OtaManager.h"
#include "WiFiManager.h"
#include "board/BoardFactory.h"
#include "platform/PlatformManager.h"
#include <cstdint>

static const char *TAG = "C64Emu";

void PLATFORM_ATTR_ISR C64Emu::intervalTimerProfilingBatteryCheckFunc() {
  // battery check
  cntSecondsForBatteryCheck++;
  if (cntSecondsForBatteryCheck >= 300) { // each 5 minutes
    // get battery voltage
    uint16_t voltage = board->getBatteryVoltage();
    cpu.batteryVoltage.store(voltage, std::memory_order_release);
    // if battery voltage is too low, then power off device
    if (voltage < 3400) {
      board->powerOff();
    }
    // reset "timer"
    cntSecondsForBatteryCheck = 0;
  }
  // power off?
  if (cpu.poweroff.load(std::memory_order_acquire)) {
    board->powerOff();
  }
  // profiling (if activated)
  if (!cpu.perf.load(std::memory_order_acquire)) {
    return;
  }
  // frames per second
  if (cpu.vic.cntRefreshs.load(std::memory_order_acquire) != 0) {
    cntRefreshs.store(cpu.vic.cntRefreshs.load(std::memory_order_acquire),
                      std::memory_order_release);
  }
  cpu.vic.cntRefreshs.store(0, std::memory_order_release);
  // number of cycles per second
  numofcyclespersecond.store(
      cpu.numofcyclespersecond.load(std::memory_order_acquire),
      std::memory_order_release);
  numofburnedcyclespersecond.store(
      cpu.numofburnedcyclespersecond.load(std::memory_order_acquire),
      std::memory_order_release);
  cpu.numofcyclespersecond.store(0, std::memory_order_release);
  cpu.numofburnedcyclespersecond.store(0, std::memory_order_release);
  // time spent in the sections of the rasterline loop
  usecforcpupersecond.store(
      cpu.usecforcpupersecond.load(std::memory_order_acquire),
      std::memory_order_release);
  usecforvicpersecond.store(
      cpu.usecforvicpersecond.load(std::memory_order_acquire),
      std::memory_order_release);
  usecforsidpersecond.store(
      cpu.usecforsidpersecond.load(std::memory_order_acquire),
      std::memory_order_release);
  cpu.usecforcpupersecond.store(0, std::memory_order_release);
  cpu.usecforvicpersecond.store(0, std::memory_order_release);
  cpu.usecforsidpersecond.store(0, std::memory_order_release);
  showperfvalues.store(true, std::memory_order_release);
}

void PLATFORM_ATTR_ISR C64Emu::intervalTimerTODFunc() {
  cpu.cia1.updateTOD();
  cpu.cia2.updateTOD();
}

void PLATFORM_ATTR_ISR C64Emu::intervalTimerScanKeyboardFunc() {
  cpu.scanKeyboard();
}

void C64Emu::cpuCode(void *parameter) {
  // timer interrupts each 8 ms to scan keyboard
  PlatformManager::getInstance().startIntervalTimer(
      std::bind(&C64Emu::intervalTimerScanKeyboardFunc, this), 8000);

  // timer interrupts each 100 ms to increment CIA real time clock (TOD)
  PlatformManager::getInstance().startIntervalTimer(
      std::bind(&C64Emu::intervalTimerTODFunc, this), 100000);

  cpu.run();
  // cpu runs forever -> no vTaskDelete(NULL);
}

void C64Emu::setup() {
  PlatformManager::getInstance().log(LOG_INFO, TAG, "start setup...");

  // init board
  board = Board::create();
  board->init();

// initialize WiFiManager if any WiFi feature is enabled
#if defined(USE_WIFI)
  // initialize the singleton WiFiManager
  WiFiManager::getInstance()->init();

  // Initialize OTA manager (registers callback and starts if already connected)
  OtaManager::init();

  // register WiFi upload callback (available regardless of keyboard type)
  WiFiManager::getInstance()->addConnectedCallback([]() {
    PlatformManager::getInstance().log(LOG_INFO, "WIFI_UPLOAD",
                                       "WiFi ready for uploads");
  });

  // Show IP address on C64 screen when WiFi connects
#if !defined(USE_WEB_KEYBOARD)
  WiFiManager::getInstance()->addConnectedCallback(
      []() { WiFiManager::displayIPAddress(); });
  if (WiFiManager::getInstance()->isConnected()) {
    WiFiManager::displayIPAddress();
  }
#endif

#endif // USE_WIFI

  // init. instance variables
  cntSecondsForBatteryCheck =
      295; // wait 5 seconds for first battery measurement

  // allocate ram
  ram = new uint8_t[1 << 16];

  // init CPU
  cpu.init(ram);

// set RAM pointer for WiFi upload functionality
#if defined(USE_WIFI)
  WiFiManager::getInstance()->setRamPointer(ram);
#endif

  // start cpu task
  using namespace std::placeholders;
  PlatformManager::getInstance().startTask(
      std::bind(&C64Emu::cpuCode, this, _1), 1, 19);

  // profiling + battery check: timer interrupts each second
  // using namespace std::placeholders;
  PlatformManager::getInstance().startIntervalTimer(
      std::bind(&C64Emu::intervalTimerProfilingBatteryCheckFunc, this),
      1000000);
}

void C64Emu::loop() {
#if defined(USE_WIFI)
  OtaManager::handle();
  WiFiManager::getInstance()->handle();
#endif
  PlatformManager::getInstance().lock();
  cpu.vic.refresh();
  PlatformManager::getInstance().unlock();
  board->update();
  cpu.keyboard->syncAndCreateAttachWinSDL();
  PlatformManager::getInstance().feedWDT();
  // Frame pacing: the C64 produces 50 frames per second, so refreshing the
  // display more often would only show the same picture twice - and the
  // conversion plus the transfer cost bus and cache time (on the CYD the
  // transfer alone needs ~40 ms, so there the emulation lost speed when the
  // refresh ran faster). The loop therefore runs as fast as its own transfer
  // allows, but never faster than the C64. This replaces the per board
  // REFRESHDELAY that had to be tuned by hand; measured on the Waveshare the
  // display went from 28 fps (11 ms delay) to 42 fps (0 ms) without costing
  // emulation speed.
  int64_t nextRefresh = lastRefreshUS + 1000000 / 50;
  int64_t now = PlatformManager::getInstance().getTimeUS();
  if (nextRefresh > now) {
    // waitMS rounds down to the tick, so round to the nearest millisecond to
    // not run the refresh faster than intended
    PlatformManager::getInstance().waitMS(
        static_cast<uint32_t>((nextRefresh - now + 500) / 1000));
    now = nextRefresh;
  }
  lastRefreshUS = now;
  if (cpu.perf.load(std::memory_order_acquire) &&
      showperfvalues.load(std::memory_order_acquire)) {
    showperfvalues.store(false, std::memory_order_release);
    // frames per second
    if (cntRefreshs.load(std::memory_order_acquire) != 0) {
      PlatformManager::getInstance().log(
          LOG_INFO, TAG, "fps: %d",
          cntRefreshs.load(std::memory_order_acquire));
    }
    cntRefreshs.store(0, std::memory_order_release);
    // number of cycles per second
    PlatformManager::getInstance().log(
        LOG_INFO, TAG, "noc: %lu, nbc: %lu",
        numofcyclespersecond.load(std::memory_order_acquire),
        numofburnedcyclespersecond.load(std::memory_order_acquire));
    // microseconds per second spent in the sections of the rasterline loop
    PlatformManager::getInstance().log(
        LOG_INFO, TAG, "usec/s: cpu %lu, vic %lu, sid %lu",
        usecforcpupersecond.load(std::memory_order_acquire),
        usecforvicpersecond.load(std::memory_order_acquire),
        usecforsidpersecond.load(std::memory_order_acquire));
    PlatformManager::getInstance().log(
        LOG_INFO, TAG, "voltage: %d",
        cpu.batteryVoltage.load(std::memory_order_acquire));
    // PlatformManager::getInstance().log(LOG_INFO, TAG, "free memory: %d, max:
    // %d", ESP.getFreeHeap(),
    // heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  }
}
