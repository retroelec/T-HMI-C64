/*\

  MIT License

  Copyright (c) 2027-now tobozo

  Permission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to permit persons to whom the Software is
  furnished to do so, subject to the following conditions:

  The above copyright notice and this permission notice shall be included in all
  copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  SOFTWARE.

\*/

#ifndef M5TAB5_AUDIO_H
#define M5TAB5_AUDIO_H

#include "../Config.h"
#ifdef USE_M5SOUND
#include "SoundDriver.h"
#include <M5Unified.h>
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>

class M5Sound : public SoundDriver {
private:
  i2s_chan_handle_t tx_channel = nullptr;

  static const uint16_t NUMSAMPLESPERFRAME = AUDIO_SAMPLE_RATE / 50;
  static const uint16_t NUMBUFFERS = 16; // triple buffer wasn't enough :)
  int16_t store[NUMBUFFERS][NUMSAMPLESPERFRAME];

public:
  void init() override {

    auto spk_cfg = M5.Speaker.config();

    spk_cfg.sample_rate = AUDIO_SAMPLE_RATE; // 44Khz;
    spk_cfg.stereo = false;
    spk_cfg.task_pinned_core = 0; // M5Tab5 = core 0.
    spk_cfg.task_priority =
        10; // sound becomes glitchy when default priority 2 is used

    M5.Speaker.config(spk_cfg);

    if (M5.Speaker.begin()) {

      // // This relied on a modification in M5Unified because I was unable to
      // reproduce the audio init auto chan_ptr =
      // (i2s_chan_handle_t*)M5.Speaker.getHandle(); if( chan_ptr )
      //   tx_channel = (i2s_chan_handle_t)*chan_ptr;

      // Calling M5.Speaker.stop() first is useful if the esp32 crashed and the
      // I2S glitches after a restart. NOTE: When this happens only a power
      // cycle can restore the audio.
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
    //   ESP_ERROR_CHECK( i2s_channel_write(tx_channel, samples, size, &bw,
    //   portMAX_DELAY));

    static uint32_t c = 0;
    memcpy(&store[c], samples, size);
    M5.Speaker.playRaw(store[c], size / sizeof(int16_t), AUDIO_SAMPLE_RATE,
                       false, 1, 0, false);
    c++;
    c = c % NUMBUFFERS;
  }

  ~M5Sound() { M5.Speaker.end(); }
};
#endif

#endif // M5TAB5_AUDIO_H
