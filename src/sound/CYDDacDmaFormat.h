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
#ifndef CYDDACDMAFORMAT_H
#define CYDDACDMAFORMAT_H

#include <cstddef>
#include <cstdint>

/**
 * @brief Writes 8 bit samples into a DMA buffer of the ESP32 DAC.
 *
 * The DAC of the ESP32 has only 8 bit resolution, but its continuous (DMA)
 * mode still transmits 16 bit slots: "fixed bit width, only the high 8 bits
 * take effect" (see DAC_DMA_PERIPH_I2S_BIT_WIDTH in the esp32 backend of the
 * driver). That is why the driver has to left shift every byte, which it does
 * in s_dac_load_data_into_buf() for all write*() helpers
 * (CONFIG_DAC_DMA_AUTO_16BIT_ALIGN, default y).
 *
 * The buffer that on_convert_done() hands to the callback is the raw DMA
 * buffer, so that shift has to be done here. Writing one byte per sample makes
 * the I2S take the high byte of a 16 bit word, i.e. only every second sample
 * reaches the DAC: the output runs at half the sample rate (one octave too
 * low, aliased) and a 512 byte buffer only carries 256 samples, so the
 * callback asks for data at twice the rate.
 *
 * @param samples   8 bit sample values, one per slot
 * @param count     number of valid samples in `samples`
 * @param buf       the DMA buffer to fill
 * @param bufSize   size of the DMA buffer in bytes
 * @param slotBytes bytes per slot: 2 with 16 bit alignment, 1 without
 * @param fillLevel level for the slots behind `count`; an underrun holds the
 *                  last level, which is far less audible than a jump to 0
 */
inline void cydDacDmaWrite(const uint8_t *samples, size_t count, uint8_t *buf,
                           size_t bufSize, size_t slotBytes,
                           uint8_t fillLevel) {
  size_t slots = bufSize / slotBytes;
  if (count > slots) {
    count = slots;
  }
  // only the high byte of a slot is used by the DAC, the low byte is "don't
  // care" and is left alone (the driver does the same)
  for (size_t i = 0; i < count; i++) {
    buf[i * slotBytes + slotBytes - 1] = samples[i];
  }
  for (size_t i = count; i < slots; i++) {
    buf[i * slotBytes + slotBytes - 1] = fillLevel;
  }
}

#endif // CYDDACDMAFORMAT_H
