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
#ifndef JOYSTICKFACTORY_H
#define JOYSTICKFACTORY_H

#include "JoystickFactory.h"
#include "../Config.h"
#include "JoystickDriver.h"
#if defined(USE_ARDUINOJOYSTICK)
#include "ArduinoJoystick.h"
#elif defined(USE_ARDUINOJOYSTICKCYD)
#include "ArduinoJoystickCYD.h"
#elif defined(USE_C64JOYSTICK)
#include "C64Joystick.h"
#elif defined(USE_NOJOYSTICK)
#include "NoJoystick.h"
#elif defined(USE_SDLJOYSTICK)
#include "SDLJoystick.h"
#elif defined USE_USB_HOST_GAMEPAD
#include "USBHostGamepad.h"
#elif defined(USE_M5JOYSTICK2)
#include "M5Joystick2.h"
#else
#error "no valid joystick driver defined"
#endif

namespace Joystick {
JoystickDriver *create() {
#if defined(USE_ARDUINOJOYSTICK)
  return new ArduinoJoystick();
#elif defined(USE_ARDUINOJOYSTICKCYD)
  return new ArduinoJoystickCYD();
#elif defined(USE_C64JOYSTICK)
  return new C64Joystick();
#elif defined(USE_SDLJOYSTICK)
  return new SDLJoystick();
#elif defined USE_USB_HOST_GAMEPAD
  return new USBHostHIDGamepadDriver();
#elif defined(USE_M5JOYSTICK2)
  return new M5Joystick2();
#elif defined(USE_NOJOYSTICK)
  return new NoJoystick();
#endif
}
} // namespace Joystick

#endif // JOYSTICKFACTORY_H
