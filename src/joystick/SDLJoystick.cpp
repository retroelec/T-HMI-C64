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
#ifdef USE_SDLJOYSTICK
#include "../platform/PlatformManager.h"
#include "SDLJoystick.h"
#include <SDL2/SDL.h>
#include <cstdint>
#include <cstdio>

static const char *TAG = "SDLJoystick";

// The d-pad of a pad is not always a hat: SDL's HIDAPI driver for Switch
// controllers, for example, reports it as four buttons and never sets a hat,
// so SDL_JoystickGetHat() stays centered. The button/hat bindings of the
// controller mapping tell where the d-pad really is. They are read from the
// joystick state and not through SDL_GameControllerGetButton(), because the
// latter is updated from the event queue, which the emulator does not pump.
static const SDL_GameControllerButton DPADBUTTONS[4] = {
    SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT};

SDLJoystick::SDLJoystick()
    : m_joystick(nullptr), m_controller(nullptr), m_centerX(0), m_centerY(0),
      m_value(0xff), m_buttons(0), m_lastPollUS(0) {}

SDLJoystick::~SDLJoystick() {
  if (m_controller) {
    SDL_GameControllerClose(m_controller);
  }
  if (m_joystick) {
    SDL_JoystickClose(m_joystick);
  }
}

void SDLJoystick::init() {
  if (SDL_WasInit(SDL_INIT_GAMECONTROLLER) == 0) {
    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
  }
  if (SDL_NumJoysticks() > 0) {
    m_joystick = SDL_JoystickOpen(0);
  }
  if (!m_joystick) {
    PlatformManager::getInstance().log(LOG_INFO, TAG, "no joystick found");
    return;
  }
  if (SDL_IsGameController(0)) {
    m_controller = SDL_GameControllerOpen(0);
  }
  // Calibrate: measure the resting position of both axes. The first reports
  // of a Bluetooth pad can arrive a little later, so wait a moment first and
  // then average a few samples.
  PlatformManager::getInstance().waitMS(50);
  int32_t sumX = 0;
  int32_t sumY = 0;
  const int samples = 8;
  for (int i = 0; i < samples; i++) {
    SDL_JoystickUpdate();
    sumX += SDL_JoystickGetAxis(m_joystick, 0);
    sumY += SDL_JoystickGetAxis(m_joystick, 1);
    PlatformManager::getInstance().waitMS(5);
  }
  int centerX = sumX / samples;
  int centerY = sumY / samples;
  // A pad that is not at rest while measuring would shift the whole mapping,
  // so only use the measured value if it looks like a resting position.
  if ((centerX > -4000) && (centerX < 4000) && (centerY > -4000) &&
      (centerY < 4000)) {
    m_centerX = static_cast<int16_t>(centerX);
    m_centerY = static_cast<int16_t>(centerY);
  }
  m_axes.reset();
  // Say where the d-pad really is: SDL's HIDAPI driver for Switch controllers
  // reports it as buttons, an evdev pad reports it as a hat.
  char dpadInfo[32] = "hat only";
  if (m_controller) {
    SDL_GameControllerButtonBind bind = SDL_GameControllerGetBindForButton(
        m_controller, SDL_CONTROLLER_BUTTON_DPAD_UP);
    if (bind.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) {
      snprintf(dpadInfo, sizeof(dpadInfo), "button %d", bind.value.button);
    } else if (bind.bindType == SDL_CONTROLLER_BINDTYPE_HAT) {
      snprintf(dpadInfo, sizeof(dpadInfo), "hat %d.%d", bind.value.hat.hat,
               bind.value.hat.hat_mask);
    } else {
      snprintf(dpadInfo, sizeof(dpadInfo), "unbound");
    }
  }
  PlatformManager::getInstance().log(
      LOG_INFO, TAG, "%s: %d axes, %d hats, %d buttons, center %d/%d, d-pad %s",
      SDL_JoystickName(m_joystick), SDL_JoystickNumAxes(m_joystick),
      SDL_JoystickNumHats(m_joystick), SDL_JoystickNumButtons(m_joystick),
      m_centerX, m_centerY, dpadInfo);
}

uint8_t SDLJoystick::readDpad() {
  uint8_t dirs = 0;
  if (!m_controller) {
    return 0;
  }
  for (int i = 0; i < 4; i++) {
    SDL_GameControllerButtonBind bind =
        SDL_GameControllerGetBindForButton(m_controller, DPADBUTTONS[i]);
    if (bind.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) {
      if (SDL_JoystickGetButton(m_joystick, bind.value.button)) {
        dirs |= 1 << i;
      }
    } else if (bind.bindType == SDL_CONTROLLER_BINDTYPE_HAT) {
      uint8_t value = SDL_JoystickGetHat(m_joystick, bind.value.hat.hat);
      if (value & bind.value.hat.hat_mask) {
        dirs |= 1 << i;
      }
    }
  }
  return dirs;
}

void SDLJoystick::poll() {
  int64_t nowUS = PlatformManager::getInstance().getTimeUS();
  if ((m_lastPollUS != 0) && ((nowUS - m_lastPollUS) < POLLINTERVAL_US)) {
    return;
  }
  m_lastPollUS = nowUS;
  SDL_JoystickUpdate();
  int posX = SDL_JoystickGetAxis(m_joystick, 0) - m_centerX;
  int posY = SDL_JoystickGetAxis(m_joystick, 1) - m_centerY;
  uint8_t hat = SDL_JoystickGetHat(m_joystick, 0);
  uint8_t dpad = readDpad();
  // analog values, evaluated per axis (see JoyAxisDecoder), the d-pad and the
  // hat. The direction bits match the C64 bit layout, so they can be cleared
  // directly.
  uint8_t dirs =
      m_axes.decode(posX, posY) | dpad | JoyAxisDecoder::hatToDirs(hat);
  uint8_t state = 0xff;
  state &= ~dirs;
  // buttons
  m_buttons = 0;
  if (SDL_JoystickGetButton(m_joystick, 0)) {
    m_buttons |= 1 << 0;
    state &= ~(1 << 4);
  }
  if (SDL_JoystickGetButton(m_joystick, 1)) {
    m_buttons |= 1 << 1;
  }
  if (SDL_JoystickGetButton(m_joystick, 2)) {
    m_buttons |= 1 << 2;
  }
  m_value = state;
}

uint8_t SDLJoystick::getValue() {
  if (!m_joystick) {
    return 0xff;
  }
  poll();
  return m_value;
}

bool SDLJoystick::getFire2() {
  if (!m_joystick) {
    return false;
  }
  poll();
  return (m_buttons & (1 << 1)) != 0;
}

bool SDLJoystick::getJoyOnlyModeButton() {
  if (!m_joystick) {
    return false;
  }
  poll();
  return (m_buttons & (1 << 2)) != 0;
}
#endif
