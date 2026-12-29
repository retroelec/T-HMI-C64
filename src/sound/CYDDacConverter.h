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
#ifndef CYDDACCONVERTER_H
#define CYDDACCONVERTER_H

#include <cstdint>

/**
 * @brief Converts the 16 bit output of the SID to the 8 bit DAC of the CYD.
 *
 * A plain truncation (value >> 8) leaves a quantization error of up to one 8
 * bit step, and because that error follows the signal it is audible as a
 * rough, "dirty" noise - the CYD has no more resolution to fall back on.
 * Rounding removes the DC bias of the truncation, and the error feedback of a
 * first order noise shaper moves the remaining quantization noise towards the
 * high frequencies, where the small speaker of the CYD and the ear are much
 * less sensitive. Measured with a 1 kHz tone over 1 s, the error in the band
 * below fs/16 drops by roughly 8 dB (see tests/audio_test.cpp).
 *
 * The feedback state is carried across calls, so one converter instance has to
 * be used for one continuous sample stream. It is reset in CYDSound::init().
 * Both the input and the feedback error are clamped, so a hot signal cannot
 * make the feedback run away and the output always stays inside 0..255.
 */
class CYDDacConverter {
public:
  // middle of the 8 bit range, i.e. the level of a silent signal
  static constexpr uint8_t MIDDLE = 128;

  CYDDacConverter() { reset(); }

  void reset() { error = 0; }

  uint8_t convert(int16_t sample) {
    int32_t value = (int32_t)sample + error;
    if (value > 32767) {
      value = 32767;
    } else if (value < -32768) {
      value = -32768;
    }
    // arithmetic shift = floor division, "+ 128" rounds to the nearest step
    int32_t quantized = (value + 128) >> 8;
    if (quantized > 127) {
      quantized = 127;
    } else if (quantized < -128) {
      quantized = -128;
    }
    error = value - (quantized << 8);
    if (error > 127) {
      error = 127;
    } else if (error < -128) {
      error = -128;
    }
    return (uint8_t)(quantized + MIDDLE);
  }

private:
  int32_t error;
};

#endif // CYDDACCONVERTER_H
