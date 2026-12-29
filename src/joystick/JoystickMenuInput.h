/*
 Copyright (C) 2024-2026 retroelec <retroelec42@gmail.com>

 This program is free software; you can redistribute it and/or modify it
 under the terms of the GNU General Public License as published by the
 Free Software Foundation; either version 3 of the License, or (at your
 option) any later version.

 This program is distributed in the hope that it will be useful, but
 WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General
 Public License for more details.

 For the complete text of the GNU General Public License see
 http://www.gnu.org/licenses/.
*/
#ifndef JOYSTICKMENUINPUT_H
#define JOYSTICKMENUINPUT_H

#include <cstdint>

/**
 * @brief Turns the raw joystick byte into the edges the joystick-only menu
 * needs.
 *
 * The menu (file chooser and in-game menu) reacts to single presses, so it
 * needs edges and not levels. Three traps come with the C64 joystick byte:
 *
 * - The bits are independent. Fire is bit 4, so it has to be tested with a
 *   mask. Comparing the whole byte against 0xef (fire only) made "fire" true
 *   only while no direction was pressed: releasing a direction while fire was
 *   still held produced a fake fire edge and closed the menu.
 * - The button that opened the menu is usually still held. A timer only covers
 *   the first frames after opening, a release latch covers any duration.
 *   firePressed() therefore stays false until the fire button has been seen
 *   released once.
 * - A single frame is not a press. A held button can drop out for one sample
 *   (contact chatter, a noisy ADC) and a direction can flicker around its
 *   threshold. Every input is therefore debounced: a new value has to be
 *   stable for DEBOUNCE_FRAMES frames before it counts. Without that a one
 *   frame dropout re-armed the fire latch and the next sample closed the menu.
 *
 * The same release latch guards the hold counter that opens the menu, so a
 * button that is still held after closing the menu does not open it again.
 */
class JoystickMenuInput {
public:
  // Joystick bits as returned by JoystickDriver::getValue() (0 = pressed).
  static const uint8_t UP = 1 << 0;
  static const uint8_t DOWN = 1 << 1;
  static const uint8_t LEFT = 1 << 2;
  static const uint8_t RIGHT = 1 << 3;
  static const uint8_t FIRE = 1 << 4;

  // Frames the joy-only button has to be held to open the menu (2 s at 50 Hz).
  static const uint8_t OPEN_HOLD_FRAMES = 100;

  // Frames a new joystick value has to be stable before it is used.
  static const uint8_t DEBOUNCE_FRAMES = 3;

  /**
   * @brief Starts a menu session.
   *
   * Takes the current joystick value as the new reference, so a direction that
   * is already held when the menu opens does not count as a fresh press. A
   * held fire button has to be released once before it can close the menu,
   * and the joy-only button has to be released once before its hold counter
   * runs again.
   */
  void reset(uint8_t joyValue) {
    prev = joyValue;
    raw = joyValue;
    stableFrames = DEBOUNCE_FRAMES;
    // Fire is armed right away if it is not held; otherwise it has to be
    // released once before it can close the menu.
    fireArmed = (joyValue & FIRE) != 0;
    // The menu is opened by holding the joy-only button, so it is held here.
    joyOnlyArmed = false;
    holdFrames = 0;
    clearEdges();
  }

  /** @brief Samples the joystick once and computes the edges of this frame. */
  void update(uint8_t joyValue) {
    // Debounce the whole byte: only a value that stays put for a few frames is
    // used. A one frame dropout of a held button does not re-arm the latch,
    // and a direction flickering around its threshold does not fire.
    if (joyValue == raw) {
      if (stableFrames < DEBOUNCE_FRAMES) {
        stableFrames++;
      }
    } else {
      raw = joyValue;
      stableFrames = 1; // the frame of the change counts as the first one
    }
    clearEdges();
    if (stableFrames < DEBOUNCE_FRAMES) {
      return;
    }
    bool fireNow = (raw & FIRE) == 0;
    if (!fireNow) {
      fireArmed = true;
    }
    fireEdge = fireNow && !prevFire() && fireArmed;
    upEdge = edge(raw, UP);
    downEdge = edge(raw, DOWN);
    leftEdge = edge(raw, LEFT);
    rightEdge = edge(raw, RIGHT);
    prev = raw;
  }

  /**
   * @brief Samples the joy-only button for the "hold to open" counter.
   *
   * The counter only runs while the button is armed, i.e. after it has been
   * released once since the last menu session.
   */
  void updateOpenButton(bool pressed) {
    if (!pressed) {
      joyOnlyArmed = true;
    }
    if (pressed && joyOnlyArmed) {
      if (holdFrames < OPEN_HOLD_FRAMES) {
        holdFrames++;
      }
    } else {
      holdFrames = 0;
    }
  }

  bool upPressed() const { return upEdge; }
  bool downPressed() const { return downEdge; }
  bool leftPressed() const { return leftEdge; }
  bool rightPressed() const { return rightEdge; }
  bool firePressed() const { return fireEdge; }
  bool openRequested() const { return holdFrames >= OPEN_HOLD_FRAMES; }

  /** @brief The debounced joystick byte of the last accepted frame. */
  uint8_t lastValue() const { return raw; }

private:
  uint8_t prev = 0xff;
  uint8_t raw = 0xff;
  uint8_t stableFrames = 0;
  bool fireArmed = false;
  bool joyOnlyArmed = false;
  uint8_t holdFrames = 0;
  bool upEdge = false;
  bool downEdge = false;
  bool leftEdge = false;
  bool rightEdge = false;
  bool fireEdge = false;

  bool prevFire() const { return (prev & FIRE) == 0; }

  bool edge(uint8_t joyValue, uint8_t bit) const {
    return ((joyValue & bit) == 0) && ((prev & bit) != 0);
  }

  void clearEdges() {
    upEdge = false;
    downEdge = false;
    leftEdge = false;
    rightEdge = false;
    fireEdge = false;
  }
};

#endif // JOYSTICKMENUINPUT_H
