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
#ifndef M5JOYSTICK2_H
#define M5JOYSTICK2_H

#include "../Config.h"
#ifdef USE_M5JOYSTICK2
#include "../platform/PlatformManager.h"
#include "JoystickDriver.h"
#include <M5Unified.h>
#include <atomic>
#include <driver/gpio.h>

/**
 * @brief M5Stack Unit Joystick2 on Port A or C, Unit Dual Button on Port B.
 *
 * The joystick is read over I2C by its own task, so the emulation does not have
 * to wait for the bus. Both units are optional and can be plugged in at any
 * time. Both buttons are fire, the blue one is also the second fire button.
 */
class M5Joystick2 : public JoystickDriver {
private:
  static const uint8_t ADDRESS = 0x63;
  static const uint8_t REG_XY = 0x10;     // 8 bit x, 8 bit y
  static const uint8_t REG_BUTTON = 0x20; // 0 = pressed
  static const uint32_t FREQUENCY = 400000;
  static const uint8_t LOW_THRESHOLD = 64;
  static const uint8_t HIGH_THRESHOLD = 192;

  std::atomic<uint8_t> joystickvalue{0xff};
  gpio_num_t redButton;
  gpio_num_t blueButton;

  // the unit is searched on Port A and Port C in turn
  void selectPort(bool portC) {
    int8_t sda = M5.getPin(portC ? m5::port_c_pin2 : m5::port_a_sda);
    int8_t scl = M5.getPin(portC ? m5::port_c_pin1 : m5::port_a_scl);
    M5.Ex_I2C.release();
    M5.Ex_I2C.begin(M5.Ex_I2C.getPort(), sda, scl);
  }

  // With a repeated start the unit sometimes answers with the previous
  // register, so the register is selected in its own transaction.
  bool readRegister(uint8_t reg, uint8_t *data, size_t len) {
    return M5.Ex_I2C.start(ADDRESS, false, FREQUENCY) && M5.Ex_I2C.write(reg) &&
           M5.Ex_I2C.stop() && M5.Ex_I2C.start(ADDRESS, true, FREQUENCY) &&
           M5.Ex_I2C.read(data, len, true) && M5.Ex_I2C.stop();
  }

  uint8_t readUnit(bool &connected) {
    // the cable of the unit points up, like the ports in the rotated display
    uint8_t xy[2];
    uint8_t button;
    connected =
        readRegister(REG_XY, xy, 2) && readRegister(REG_BUTTON, &button, 1);
    if (!connected) {
      return 0xff;
    }
    uint8_t value = 0xff;
    if (xy[0] < LOW_THRESHOLD) {
      value &= ~(1 << C64JOYRIGHT);
    } else if (xy[0] > HIGH_THRESHOLD) {
      value &= ~(1 << C64JOYLEFT);
    }
    if (xy[1] < LOW_THRESHOLD) {
      value &= ~(1 << C64JOYUP);
    } else if (xy[1] > HIGH_THRESHOLD) {
      value &= ~(1 << C64JOYDOWN);
    }
    if (button == 0) {
      value &= ~(1 << C64JOYFIRE);
    }
    return value;
  }

public:
  static const uint8_t C64JOYUP = 0;
  static const uint8_t C64JOYDOWN = 1;
  static const uint8_t C64JOYLEFT = 2;
  static const uint8_t C64JOYRIGHT = 3;
  static const uint8_t C64JOYFIRE = 4;

  void init() override {
    redButton = (gpio_num_t)M5.getPin(m5::port_b_pin2);
    blueButton = (gpio_num_t)M5.getPin(m5::port_b_pin1);
    for (gpio_num_t pin : {redButton, blueButton}) {
      gpio_set_direction(pin, GPIO_MODE_INPUT);
      gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
    }
    PlatformManager::getInstance().startTask(
        [this](void *) {
          bool portC = false;
          selectPort(portC);
          while (true) {
            bool connected;
            joystickvalue.store(readUnit(connected), std::memory_order_release);
            if (!connected) {
              portC = !portC;
              selectPort(portC);
            }
            PlatformManager::getInstance().waitMS(connected ? 10 : 500);
          }
        },
        0, 2);
  }

  uint8_t getValue() override {
    uint8_t value = joystickvalue.load(std::memory_order_acquire);
    if ((gpio_get_level(redButton) == 0) || (gpio_get_level(blueButton) == 0)) {
      value &= ~(1 << C64JOYFIRE);
    }
    return value;
  }

  bool getFire2() override { return gpio_get_level(blueButton) == 0; }

  bool getJoyOnlyModeButton() override { return getFire2(); }
};
#endif

#endif // M5JOYSTICK2_H
