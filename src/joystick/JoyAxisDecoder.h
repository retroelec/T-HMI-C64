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
#ifndef JOYAXISDECODER_H
#define JOYAXISDECODER_H

#include <cstdint>

/**
 * @brief Turns the two analog axes of a joystick into the four C64 directions.
 *
 * Each axis is compared against its own threshold instead of normalizing the
 * axis vector and looking at its angle. A diagonal push does not arrive as a
 * 45 degree vector: on a measured "Pro Controller" over Bluetooth the
 * vertical axis saturates long before the horizontal one, so a diagonal
 * arrives at 10 to 25 degrees. With a normalized vector and the usual
 * threshold of sin(22.5 degrees) a direction is taken beyond 22.5 degrees, so
 * such a push was reported as a single direction (with y at full scale it
 * needed x > 13569, while the measured pushes stayed at 5700..15400).
 *
 * 30 % of the range is the compromise the measurements allow: a pure vertical
 * push crosstalks only 1-3 % into the horizontal axis, a pure horizontal one
 * crosstalks 12-25 % into the vertical axis, and diagonal pushes reach 17-47 %
 * on the horizontal axis. A lower threshold would turn a horizontal push into
 * a diagonal, a higher one would drop the shallower diagonals - for those a
 * d-pad is the better input anyway.
 *
 * The thresholds are in SDL units, where an axis ranges from -32768 to 32767.
 * AXIS_RELEASE is the lower threshold for letting a direction go again, so a
 * value hovering around AXIS_PRESS does not make the direction flicker.
 */
class JoyAxisDecoder {
public:
  // 30 % and 26 % of the axis range
  static const int AXIS_PRESS = 9830;
  static const int AXIS_RELEASE = 8519;

  // Direction bits as returned by decode().
  static const uint8_t UP = 1 << 0;
  static const uint8_t DOWN = 1 << 1;
  static const uint8_t LEFT = 1 << 2;
  static const uint8_t RIGHT = 1 << 3;

  // SDL hat bits (SDL_HAT_*), in SDL's order: up, right, down, left.
  static const uint8_t HAT_UP = 0x01;
  static const uint8_t HAT_RIGHT = 0x02;
  static const uint8_t HAT_DOWN = 0x04;
  static const uint8_t HAT_LEFT = 0x08;

  /**
   * @brief Converts an SDL hat value into the direction bits.
   *
   * SDL numbers the hat bits as up, right, down, left (1, 2, 4, 8), which is
   * not the order used here (up, down, left, right). Mixing the two up makes
   * a d-pad react with wrong directions, so the conversion has its own
   * function and its own test.
   */
  static uint8_t hatToDirs(uint8_t hat) {
    uint8_t dirs = 0;
    if (hat & HAT_UP) {
      dirs |= UP;
    }
    if (hat & HAT_DOWN) {
      dirs |= DOWN;
    }
    if (hat & HAT_LEFT) {
      dirs |= LEFT;
    }
    if (hat & HAT_RIGHT) {
      dirs |= RIGHT;
    }
    return dirs;
  }

  /** @brief Forgets all held directions. */
  void reset() { state = 0; }

  /**
   * @brief Returns the held directions as a combination of the direction bits.
   *
   * @param posX horizontal position relative to the center, negative is left
   * @param posY vertical position relative to the center, negative is up
   */
  uint8_t decode(int posX, int posY) {
    uint8_t dirs = 0;
    if (axisActive(UP, -posY)) {
      dirs |= UP;
    }
    if (axisActive(DOWN, posY)) {
      dirs |= DOWN;
    }
    if (axisActive(LEFT, -posX)) {
      dirs |= LEFT;
    }
    if (axisActive(RIGHT, posX)) {
      dirs |= RIGHT;
    }
    return dirs;
  }

private:
  uint8_t state = 0;

  bool axisActive(uint8_t bit, int value) {
    if (value >= AXIS_PRESS) {
      state |= bit;
    } else if (value <= AXIS_RELEASE) {
      state &= ~bit;
    }
    return (state & bit) != 0;
  }
};

#endif // JOYAXISDECODER_H
