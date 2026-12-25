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
#ifndef SDLJOYSTICK_H
#define SDLJOYSTICK_H

#include "../Config.h"
#ifdef USE_SDLJOYSTICK
#include "JoyAxisDecoder.h"
#include "JoystickDriver.h"
#include <cstdint>

struct _SDL_Joystick;
typedef struct _SDL_Joystick SDL_Joystick;
struct _SDL_GameController;
typedef struct _SDL_GameController SDL_GameController;

class SDLJoystick : public JoystickDriver {
private:
  // poll at most every 5 ms: getValue() is called for every read of $dc00 and
  // $dc01, and a full SDL update on each of them only costs emulation time
  static const int POLLINTERVAL_US = 5000;

  SDL_Joystick *m_joystick;
  SDL_GameController *m_controller; // only for the d-pad bindings
  int16_t m_centerX;
  int16_t m_centerY;
  JoyAxisDecoder m_axes;
  uint8_t m_value;   // C64 joystick byte of the last poll
  uint8_t m_buttons; // bit 0: fire, bit 1: fire2, bit 2: joystick only
  int64_t m_lastPollUS;

  uint8_t readDpad();
  void poll();

public:
  SDLJoystick();
  virtual ~SDLJoystick();

  void init() override;
  uint8_t getValue() override;
  bool getFire2() override;
  bool getJoyOnlyModeButton() override;
};
#endif

#endif // SDLJOYSTICK_H
