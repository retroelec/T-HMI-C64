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
#ifndef CYDSOUND_H
#define CYDSOUND_H

#include "../Config.h"
#ifdef USE_CYDSOUND
#include "../platform/PlatformManager.h"
#include "CYDAudioResampler.h"
#include "CYDAudioRing.h"
#include "CYDDacConverter.h"
#include "CYDDacDmaFormat.h"
#include "SoundDriver.h"
#include <atomic>
#include <cstring>
#include <driver/dac_continuous.h>
#include <freertos/FreeRTOS.h>
#include <sdkconfig.h>

/**
 * @brief Audio output through the internal DAC of the CYD (GPIO26, channel 1).
 *
 * The DAC is fed by the DMA of the dac_continuous driver. Two things about
 * that driver have to be kept in mind:
 *
 * 1. Its DMA buffer size is limited to 32..4092 bytes and should be a multiple
 *    of 4, so it can never match one frame of the emulator (the SID produces
 *    AUDIO_SAMPLE_RATE / 50 = 882 samples). A ring buffer decouples both
 *    sizes: playAudio() queues whole frames, the DMA callback takes whatever
 *    its buffer needs. Without it the frame had to be cut to the buffer size,
 *    which dropped 42 % of every frame (the state before).
 *
 * 2. The 8 bit DAC still transmits 16 bit slots on the ESP32, with the sample
 *    in the high byte (CONFIG_DAC_DMA_AUTO_16BIT_ALIGN). The write*() helpers
 *    of the driver do that shift, but the buffer handed to on_convert_done()
 *    is the raw DMA buffer, so it has to happen here (cydDacDmaWrite()).
 * Writing one byte per sample made the DAC play only every second sample: half
 * the sample rate, one octave down and aliased, with the callback running at
 *    twice the rate.
 *
 * The emulator itself does not reach 50 frames per second on the CYD (about
 * 75 %), so 882 samples per frame are not enough to feed 44100 Hz. playAudio()
 * therefore stretches the frame to the number of samples the DAC consumed
 * since the last call (see CYDAudioResampler.h). If the emulation falls behind
 * for a long time (SD access), the callback holds the last level instead of
 * repeating a stale block; if it runs ahead, a whole frame is dropped so the
 * latency stays bounded. Both cases are counted and logged.
 */
class CYDSound : public SoundDriver {
private:
  static constexpr size_t FRAMESIZE = AUDIO_SAMPLE_RATE / 50;
#if CONFIG_DAC_DMA_AUTO_16BIT_ALIGN
  // 16 bit slot, only the high byte reaches the DAC
  static constexpr size_t SLOTBYTES = 2;
#else
  static constexpr size_t SLOTBYTES = 1;
#endif
  // 512 bytes of DMA buffer are 256 samples = 5.8 ms at 44100 Hz
  static constexpr size_t DMABUFSIZE = 512;
  static constexpr size_t SAMPLESPERDMA = DMABUFSIZE / SLOTBYTES;
  // 4 buffers = about 23 ms of audio behind the DAC
  static constexpr size_t DMABUFNUM = 4;
  // 4096 = 4 frames, and a power of two for CYDAudioRing
  static constexpr size_t RINGSIZE = 4096;
  // the stretch is limited so that a stall does not turn into a drone
  static constexpr size_t MAXOUT = 2 * FRAMESIZE;
  static constexpr size_t MINOUT = FRAMESIZE / 2;
  // report the diagnostic values about every 5 seconds
  static constexpr uint32_t LOGINTERVAL = 250;

  dac_continuous_handle_t dac_handle = nullptr;
  uint8_t ringStorage[RINGSIZE];
  CYDAudioRing ring;
  uint8_t dmaSamples[SAMPLESPERDMA];
  uint8_t frameBuf[MAXOUT];
  int16_t resampled[MAXOUT];
  CYDDacConverter converter;
  // last level handed to the DAC, used to hold the line on an underrun
  volatile uint8_t lastLevel = CYDDacConverter::MIDDLE;
  std::atomic<uint32_t> callbacks;
  std::atomic<uint32_t> underruns;
  std::atomic<uint32_t> overruns;
  int64_t lastFrameUS = 0;
  int64_t lastLogUS = 0;
  uint32_t framesSinceLog = 0;
  uint32_t samplesIn = 0;
  uint32_t samplesOut = 0;
  uint32_t loggedIn = 0;
  uint32_t loggedOut = 0;
  uint32_t loggedCallbacks = 0;

  static bool onConvertDone(dac_continuous_handle_t handle,
                            const dac_event_data_t *event, void *user_data) {
    (void)handle;
    CYDSound *self = static_cast<CYDSound *>(user_data);
    size_t slots = event->buf_size / SLOTBYTES;
    if (slots > SAMPLESPERDMA) {
      slots = SAMPLESPERDMA;
    }
    self->callbacks.fetch_add(1, std::memory_order_relaxed);
    size_t done = self->ring.read(self->dmaSamples, slots);
    if (done > 0) {
      self->lastLevel = self->dmaSamples[done - 1];
    }
    if (done < slots) {
      // the emulation is late: holding the last level for a few samples is
      // much less audible than repeating an old block or dropping to zero
      self->underruns.fetch_add(1, std::memory_order_relaxed);
    }
    cydDacDmaWrite(self->dmaSamples, done, static_cast<uint8_t *>(event->buf),
                   event->buf_size, SLOTBYTES, self->lastLevel);
    return false;
  }

  uint32_t perSecond(uint32_t delta, int64_t usec) {
    if (usec <= 0) {
      return 0;
    }
    return (uint32_t)(((int64_t)delta * 1000000) / usec);
  }

  void logStatistics(int64_t now) {
    if (++framesSinceLog < LOGINTERVAL) {
      return;
    }
    framesSinceLog = 0;
    int64_t usec = now - lastLogUS;
    if (lastLogUS > 0) {
      uint32_t cb = callbacks.load(std::memory_order_relaxed);
      uint32_t u = underruns.load(std::memory_order_relaxed);
      uint32_t o = overruns.load(std::memory_order_relaxed);
      PlatformManager::getInstance().log(
          LOG_INFO, "CYDSound",
          "dac %lu cb/s, %lu in/s, %lu out/s, fill %u, under %lu, over %lu",
          (unsigned long)perSecond(cb - loggedCallbacks, usec),
          (unsigned long)perSecond(samplesIn - loggedIn, usec),
          (unsigned long)perSecond(samplesOut - loggedOut, usec),
          (unsigned)ring.getFilled(), (unsigned long)u, (unsigned long)o);
      loggedCallbacks = cb;
      loggedIn = samplesIn;
      loggedOut = samplesOut;
    }
    lastLogUS = now;
  }

public:
  CYDSound()
      : ring(ringStorage, RINGSIZE), callbacks(0), underruns(0), overruns(0) {}

  void init() override {
    converter.reset();
    ring.reset();
    lastLevel = CYDDacConverter::MIDDLE;
    callbacks.store(0, std::memory_order_relaxed);
    underruns.store(0, std::memory_order_relaxed);
    overruns.store(0, std::memory_order_relaxed);
    lastFrameUS = 0;
    lastLogUS = 0;
    framesSinceLog = 0;
    samplesIn = 0;
    samplesOut = 0;
    loggedIn = 0;
    loggedOut = 0;
    loggedCallbacks = 0;

    dac_continuous_config_t cont_cfg = {
        .chan_mask = DAC_CHANNEL_MASK_CH1,
        .desc_num = DMABUFNUM,
        .buf_size = DMABUFSIZE,
        .freq_hz = AUDIO_SAMPLE_RATE,
        .offset = 0,
        .clk_src = DAC_DIGI_CLK_SRC_DEFAULT,
        .chan_mode = DAC_CHANNEL_MODE_SIMUL,
    };
    ESP_ERROR_CHECK(dac_continuous_new_channels(&cont_cfg, &dac_handle));

    dac_event_callbacks_t cbs = {};
    cbs.on_convert_done = onConvertDone;
    ESP_ERROR_CHECK(
        dac_continuous_register_event_callback(dac_handle, &cbs, this));

    ESP_ERROR_CHECK(dac_continuous_enable(dac_handle));
    ESP_ERROR_CHECK(dac_continuous_start_async_writing(dac_handle));
  }

  void playAudio(int16_t *samples, size_t size) override {
    size_t inLen = size / sizeof(int16_t);
    if (inLen > FRAMESIZE) {
      inLen = FRAMESIZE;
    }
    int64_t now = PlatformManager::getInstance().getTimeUS();
    int64_t elapsed = (int64_t)FRAMESIZE * 1000000 / AUDIO_SAMPLE_RATE;
    if (lastFrameUS > 0) {
      elapsed = now - lastFrameUS;
    }
    lastFrameUS = now;
    if (elapsed < 0) {
      elapsed = 0;
    }
    // the DAC is the clock: it consumed this many samples since the last
    // frame. The ring fill corrects the estimate - a ring that is too empty
    // means the emulation fell behind and needs to produce a bit more than the
    // elapsed time, a full ring a bit less - so the fill stays around one to
    // two frames and neither runs dry nor overflows.
    int64_t outLen = (elapsed * AUDIO_SAMPLE_RATE) / 1000000;
    outLen += ((int64_t)inLen - (int64_t)ring.getFilled()) / 4;
    if (outLen < (int64_t)MINOUT) {
      outLen = MINOUT;
    } else if (outLen > (int64_t)MAXOUT) {
      outLen = MAXOUT;
    }
    if ((inLen > 0) && (outLen > 0)) {
      cydResampleAudio(samples, inLen, resampled, (size_t)outLen);
      for (size_t i = 0; i < (size_t)outLen; i++) {
        frameBuf[i] = converter.convert(resampled[i]);
      }
      // the DMA callback only ever frees space, so a positive result here
      // stays valid for the write below
      if (ring.getFree() < (size_t)outLen) {
        // the DMA is behind: drop these samples instead of leaving a partial
        // frame behind (the latency stays bounded, the shaper keeps in step)
        overruns.fetch_add(1, std::memory_order_relaxed);
      } else {
        ring.write(frameBuf, (size_t)outLen);
        samplesOut += (uint32_t)outLen;
      }
    }
    samplesIn += (uint32_t)inLen;
    logStatistics(now);
  }

  ~CYDSound() {
    if (dac_handle) {
      dac_continuous_disable(dac_handle);
      dac_continuous_del_channels(dac_handle);
    }
  }
};
#endif

#endif // CYDSOUND_H
