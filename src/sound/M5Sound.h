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
#ifndef M5TAB5_AUDIO_H
#define M5TAB5_AUDIO_H

#include "../Config.h"
#ifdef USE_M5SOUND
#include "SoundDriver.h"
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>
#include <M5Unified.h>

class M5Sound : public SoundDriver {
private:
  i2s_chan_handle_t tx_channel = nullptr;

  static const uint16_t NUMSAMPLESPERFRAME = AUDIO_SAMPLE_RATE / 50;
  static const uint16_t NUMBUFFERS = 16; // triple buffer wasn't enough :)
  int16_t store[NUMBUFFERS][NUMSAMPLESPERFRAME];

public:
  void init() override {

    auto spk_cfg = M5.Speaker.config();

    spk_cfg.sample_rate = AUDIO_SAMPLE_RATE;// 44Khz;
    spk_cfg.stereo = false;
    spk_cfg.task_pinned_core = 0; // M5Tab5 = core 0.
    spk_cfg.task_priority = 10;   // sound becomes glitchy when default priority 2 is used

    M5.Speaker.config(spk_cfg);

    if( M5.Speaker.begin() ) {

      // // This relied on a modification in M5Unified because I was unable to reproduce the audio init
      // auto chan_ptr = (i2s_chan_handle_t*)M5.Speaker.getHandle();
      // if( chan_ptr )
      //   tx_channel = (i2s_chan_handle_t)*chan_ptr;

      // Calling M5.Speaker.stop() first is useful if the esp32 crashed and the I2S glitches after a restart.
      // NOTE: When this happens only a power cycle can restore the audio.
      M5.Speaker.stop();
      M5.delay(100);
      // play some beeps to signal that audio is configured
      M5.Speaker.tone(2000, 100);
      M5.delay(100);
      M5.Speaker.tone(1000, 100);
      M5.delay(100);
      M5.Speaker.stop();
      M5.Speaker.setVolume(128);
      vTaskDelay(300); // let the sound task finish playing the audio
    }
  }

  void IRAM_ATTR playAudio(int16_t *samples, size_t size) override {
    // // works better but requires M5Unified to expose the handle.
    // // Hopefully M5Stack will provide M5.Speaker.writeRaw() in their API
    // size_t bw = 0;
    // if( tx_channel )
    //   ESP_ERROR_CHECK( i2s_channel_write(tx_channel, samples, size, &bw, portMAX_DELAY));

    static uint32_t c = 0;
    memcpy(&store[c], samples, size);
    M5.Speaker.playRaw(store[c], size/sizeof(int16_t), AUDIO_SAMPLE_RATE, false, 1, 0, false);
    c++;
    c = c%NUMBUFFERS;
  }

  ~M5Sound() {
    M5.Speaker.end();
  }
};
#endif

#endif // M5TAB5_AUDIO_H
