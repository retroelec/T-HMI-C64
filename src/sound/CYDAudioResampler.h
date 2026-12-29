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
#ifndef CYDAUDIORESAMPLER_H
#define CYDAUDIORESAMPLER_H

#include <cstddef>
#include <cstdint>

/**
 * @brief Stretches or compresses one block of 16 bit samples.
 *
 * The SID generates AUDIO_SAMPLE_RATE / 50 = 882 samples per C64 frame, which
 * is exactly 44100 samples per second only at 50 frames per second. The CYD
 * does not reach that (the cycle counter of the emulation says about 75 %), so
 * the frame's samples would have to last more than 20 ms of wall time while
 * the DAC keeps consuming at 44100 Hz: without resampling that leaves holes
 * and the DAC plays a held level for a quarter of the time.
 *
 * Stretching the block to the number of samples the DAC consumed since the
 * last call keeps the rate in step with the emulation. The consequence is that
 * pitch and tempo follow the emulation speed - a slow emulator sounds slow,
 * which is consistent with the game itself also running slow.
 *
 * Linear interpolation in 16.16 fixed point: the ESP32 of the CYD has no FPU,
 * so float arithmetic would be emulated in software. The first output sample
 * is the first input sample and the last output sample the last input sample
 * (endpoint mapping), so consecutive blocks stay continuous.
 */
inline void cydResampleAudio(const int16_t *in, size_t inLen, int16_t *out,
                             size_t outLen) {
  if ((inLen == 0) || (outLen == 0)) {
    return;
  }
  if (outLen == inLen) {
    for (size_t i = 0; i < inLen; i++) {
      out[i] = in[i];
    }
    return;
  }
  // distance between two output samples in input samples (16.16)
  uint32_t step =
      outLen > 1 ? (((uint32_t)(inLen - 1)) << 16) / (uint32_t)(outLen - 1) : 0;
  uint32_t pos = 0;
  for (size_t i = 0; i < outLen; i++) {
    size_t idx = pos >> 16;
    // 12 instead of 16 fractional bits keeps the product inside an int32
    // (65535 * 4095 < 2^31); the resulting error is far below one 8 bit step
    uint32_t frac = (pos & 0xffff) >> 4;
    int32_t a = in[idx];
    int32_t b = (idx + 1 < inLen) ? in[idx + 1] : a;
    out[i] = (int16_t)(a + (((b - a) * (int32_t)frac) >> 12));
    pos += step;
  }
}

#endif // CYDAUDIORESAMPLER_H
