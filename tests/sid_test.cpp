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

/*
 Checks the SID: the oscillators, their waveforms, the envelope, the noise,
 and the output stage with its volume register.

     make test

 The tests use the voice API directly instead of playing anything. The output
 stage is driven through fillBuffer(), the same call the emulator makes once
 per raster line, and read back with getSamples().

 Everything here is measured from the produced samples (period, duty cycle,
 envelope timing), not compared against stored recordings: the 6581 is analog
 and no two chips sound alike, so the honest properties are the ones the
 samples must satisfy.
*/

#include <cmath>
#include <cstdint>
#include <cstdio>

#include "SID.h"

static int checks = 0;
static int failures = 0;

#define CHECK(cond, ...)                                                       \
  do {                                                                         \
    checks++;                                                                  \
    if (!(cond)) {                                                             \
      failures++;                                                              \
      printf("  FAIL %s:%d: ", __FILE__, __LINE__);                            \
      printf(__VA_ARGS__);                                                     \
      printf("\n");                                                            \
    }                                                                          \
  } while (0)

// The frequency register value that gives close to 440 Hz on a PAL machine.
static const uint16_t FREQ_440 = 7493;

// Runs one voice for a number of samples and returns how often its phase
// wrapped, which is the number of full periods.
static int countPeriods(SIDVoice &voice, int samples) {
  float previous = 0.0f;
  int periods = 0;
  for (int i = 0; i < samples; i++) {
    float sample = voice.generateSample();
    if (sample - previous < -1.5f) {
      periods++;
    }
    previous = sample;
  }
  return periods;
}

static void testOscillatorFrequency() {
  printf("sid: a voice oscillates at the programmed frequency\n");

  for (int run = 0; run < 2; run++) {
    SIDVoice v;
    v.init();
    v.voice = 0;
    v.updVarFrequency(FREQ_440);
    v.updVarControl(0x21); // gate on, sawtooth

    int periods = countPeriods(v, AUDIO_SAMPLE_RATE);
    CHECK(periods == 440, "run %d produced %d periods in a second, want 440",
          run, periods);
  }

  // Three times the register value is three times the frequency.
  SIDVoice v;
  v.init();
  v.voice = 0;
  v.updVarFrequency(3 * FREQ_440);
  v.updVarControl(0x21);
  int periods = countPeriods(v, AUDIO_SAMPLE_RATE);
  CHECK(periods == 1320, "three times the frequency gave %d periods, want 1320",
        periods);
}

static void testWaveforms() {
  printf("sid: the waveforms have the shape the chip produces\n");

  // Sawtooth: rises linearly across the full range and drops back.
  {
    SIDVoice v;
    v.init();
    v.voice = 0;
    v.updVarFrequency(FREQ_440);
    v.updVarControl(0x21);
    float min = 2.0f, max = -2.0f, delta = 0.0f, previous = 0.0f;
    for (int i = 0; i < 200; i++) {
      float sample = v.generateSample();
      if (sample < min) {
        min = sample;
      }
      if (sample > max) {
        max = sample;
      }
      if (i > 0 && sample > previous) {
        delta = sample - previous;
      }
      previous = sample;
    }
    CHECK(fabsf(min + 1.0f) < 0.02f, "the sawtooth minimum is %f, want -1",
          min);
    CHECK(fabsf(max - 1.0f) < 0.02f, "the sawtooth maximum is %f, want 1", max);
    CHECK(fabsf(delta - 0.02f) < 0.001f,
          "the sawtooth step is %f, want two phase increments", delta);
  }

  // Triangle: the same period, symmetric between -1 and 1.
  {
    SIDVoice v;
    v.init();
    v.voice = 0;
    v.updVarFrequency(FREQ_440);
    v.updVarControl(0x11);
    float min = 2.0f, max = -2.0f;
    for (int i = 0; i < AUDIO_SAMPLE_RATE; i++) {
      float sample = v.generateSample();
      if (sample < min) {
        min = sample;
      }
      if (sample > max) {
        max = sample;
      }
    }
    CHECK(fabsf(min + 1.0f) < 0.02f, "the triangle minimum is %f, want -1",
          min);
    CHECK(fabsf(max - 1.0f) < 0.02f, "the triangle maximum is %f, want 1", max);
    SIDVoice w;
    w.init();
    w.voice = 0;
    w.updVarFrequency(FREQ_440);
    w.updVarControl(0x11);
    // The triangle has no jump to detect, so count its minima instead.
    float a = w.generateSample();
    float b = w.generateSample();
    int periods = 0;
    for (int i = 2; i < AUDIO_SAMPLE_RATE; i++) {
      float c = w.generateSample();
      if (b < a && b < c) {
        periods++;
      }
      a = b;
      b = c;
    }
    CHECK(periods == 440, "the triangle produced %d periods, want 440",
          periods);
  }

  // Pulse: the duty cycle follows the pulse width register.
  {
    struct {
      uint16_t width;
      float duty;
    } cases[] = {{1024, 0.25f}, {2048, 0.5f}, {3072, 0.75f}};
    for (unsigned c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
      SIDVoice v;
      v.init();
      v.voice = 0;
      v.updVarFrequency(FREQ_440);
      v.updVarPulseWidth(cases[c].width);
      v.updVarControl(0x41);
      int high = 0;
      for (int i = 0; i < AUDIO_SAMPLE_RATE; i++) {
        if (v.generateSample() > 0.0f) {
          high++;
        }
      }
      float duty = (float)high / AUDIO_SAMPLE_RATE;
      CHECK(fabsf(duty - cases[c].duty) < 0.01f,
            "pulse width %u gave a duty cycle of %.3f, want %.2f",
            cases[c].width, duty, cases[c].duty);
    }
  }

  // Combined waveforms stay in range.
  {
    SIDVoice v;
    v.init();
    v.voice = 0;
    v.updVarFrequency(FREQ_440);
    v.updVarControl(0x31); // gate on, triangle and sawtooth
    for (int i = 0; i < AUDIO_SAMPLE_RATE; i++) {
      float sample = v.generateSample();
      CHECK(fabsf(sample) <= 1.001f, "the combined waveform left the range: %f",
            sample);
      if (sample < -1.001f || sample > 1.001f) {
        break;
      }
    }
  }
}

static void testEnvelope() {
  printf("sid: the envelope follows attack, decay, sustain and release\n");
  SIDVoice v;
  v.init();
  v.voice = 0;
  v.updVarEnvelopeSR(0x87); // sustain 8/15, release rate 0.24 s
  v.updVarEnvelopeAD(0x47); // attack 0.038 s, decay rate 0.24 s
  v.updVarControl(0x21);

  // Attack: about 0.038 s to reach the top.
  int attack = -1;
  for (int i = 0; i < AUDIO_SAMPLE_RATE && attack < 0; i++) {
    if (v.updateEnvelope() >= 1.0f) {
      attack = i + 1;
    }
  }
  CHECK(attack > 1600 && attack < 1760,
        "the attack took %d samples, want about 1676", attack);

  // Decay: from the top down to the sustain level, never below it.
  float last = v.envelope;
  bool monotonic = true;
  int settled = -1;
  for (int i = 0; i < AUDIO_SAMPLE_RATE && settled < 0; i++) {
    float e = v.updateEnvelope();
    if (e > last + 1e-6f) {
      monotonic = false;
    }
    last = e;
    if (fabsf(e - 8.0f / 15.0f) < 1e-6f) {
      settled = i + 1;
    }
  }
  CHECK(monotonic, "the envelope rose during the decay");
  CHECK(
      settled > 5000 && settled < 11000,
      "the decay reached the sustain level after %d samples, want roughly the "
      "release time",
      settled);
  CHECK(fabsf(v.envelope - 8.0f / 15.0f) < 1e-6f,
        "the sustain level is %f, want %f", v.envelope, 8.0f / 15.0f);
  CHECK(v.isActive(), "the voice went idle while in sustain");

  // Sustain holds.
  float held = v.envelope;
  for (int i = 0; i < 1000; i++) {
    v.updateEnvelope();
  }
  CHECK(fabsf(v.envelope - held) < 1e-6f, "the sustain level drifted to %f",
        v.envelope);

  // Release: gate off, back to zero in about the same time.
  v.updVarControl(0x20);
  int release = -1;
  for (int i = 0; i < AUDIO_SAMPLE_RATE && release < 0; i++) {
    if (v.updateEnvelope() <= 0.0f) {
      release = i + 1;
    }
  }
  CHECK(release > 10300 && release < 10900,
        "the release took %d samples, want about 10580", release);
  CHECK(!v.isActive(), "the voice is still active after the release");
  CHECK(v.envelope == 0.0f, "the envelope is %f after the release, want 0",
        v.envelope);
}

static void testGateRetrigger() {
  printf("sid: a new gate resets the envelope and attacks again\n");
  SIDVoice v;
  v.init();
  v.voice = 0;
  v.updVarEnvelopeAD(0x00); // fast attack
  v.updVarEnvelopeSR(0xf0); // full sustain, fastest release

  v.updVarControl(0x21); // gate on
  for (int i = 0; i < 200; i++) {
    v.updateEnvelope();
  }
  CHECK(v.envelope > 0.99f, "the attack did not finish, envelope is %f",
        v.envelope);

  // Gate off and let the envelope fall.
  v.updVarControl(0x20);
  for (int i = 0; i < 2000; i++) {
    v.updateEnvelope();
  }
  CHECK(v.envelope == 0.0f, "the release did not reach 0, envelope is %f",
        v.envelope);
  CHECK(!v.isActive(), "the voice is still active after the release");

  // Gating again starts a fresh attack from zero.
  v.updVarControl(0x21);
  CHECK(v.envelope == 0.0f, "a new gate did not reset the envelope");
  v.updateEnvelope();
  CHECK(v.envelope > 0.0f && v.envelope < 0.1f,
        "the attack did not start from zero, envelope is %f", v.envelope);
}

static void testTestBit() {
  printf("sid: the test bit holds the oscillator and releasing it resumes\n");
  SIDVoice v;
  v.init();
  v.voice = 0;
  v.updVarFrequency(FREQ_440);

  v.updVarControl(0x29); // gate and test bit, sawtooth
  float frozen = v.generateSample();
  for (int i = 0; i < 1000; i++) {
    CHECK(v.generateSample() == frozen,
          "the oscillator moved while the test bit was set");
    if (v.sample != frozen) {
      break;
    }
  }

  v.updVarControl(0x21); // clear the test bit
  int periods = countPeriods(v, AUDIO_SAMPLE_RATE);
  CHECK(periods == 440,
        "after clearing the test bit the voice ran at %d Hz, want 440",
        periods);
}

static void testNoise() {
  printf("sid: the noise source produces a repeatable pseudo random signal\n");
  SIDVoice v;
  v.init();
  v.voice = 0;
  v.updVarFrequency(20000);
  v.updVarControl(0x81); // gate on, noise

  float first[2000];
  int changes = 0;
  float previous = 2.0f;
  for (int i = 0; i < 2000; i++) {
    first[i] = v.generateSample();
    if (first[i] < -1.0f || first[i] > 1.0f) {
      CHECK(false, "the noise sample %d is out of range: %f", i, first[i]);
      break;
    }
    if (first[i] != previous) {
      changes++;
      previous = first[i];
    }
  }
  CHECK(changes > 20, "the noise only changed %d times, so it is not noise",
        changes);

  // A fresh voice produces exactly the same sequence.
  SIDVoice w;
  w.init();
  w.voice = 0;
  w.updVarFrequency(20000);
  w.updVarControl(0x81);
  bool same = true;
  for (int i = 0; i < 2000; i++) {
    if (w.generateSample() != first[i]) {
      same = false;
    }
  }
  CHECK(same, "two fresh voices produced different noise");
}

static void testVolumeDcOffset() {
  printf("sid: the volume register shifts the DC level (digis)\n");
  SID sid;

  for (int rasterline = 0; rasterline < 312; rasterline++) {
    if (rasterline == 100) {
      sid.onVolumeWrite(0, 15); // raise the volume halfway through the frame
    }
    sid.fillBuffer(rasterline);
  }

  const int16_t *samples = sid.getSamples();
  uint16_t count = SID::getSamplesPerFrame();
  CHECK(count == 882, "the frame holds %u samples, want 882", count);

  // Silence while the volume was 0.
  bool silent = true;
  for (int i = 0; i < 200; i++) {
    if (samples[i] != 0) {
      silent = false;
    }
  }
  CHECK(silent, "the output was not silent at volume 0");

  // A clear step once the volume goes up, which the blocker then removes.
  int peak = 0;
  for (int i = 0; i < count; i++) {
    int value = samples[i] < 0 ? -samples[i] : samples[i];
    if (value > peak) {
      peak = value;
    }
  }
  CHECK(peak > 500, "the volume step only reached %d, want about 756", peak);

  int tail = samples[count - 1] < 0 ? -samples[count - 1] : samples[count - 1];
  CHECK(tail > 0 && tail < peak,
        "the DC blocker left %d at the end of the frame, so it did not decay",
        tail);
}

static void testVoice3Silent() {
  printf("sid: bit 7 of $d418 mutes the third voice\n");

  int peaks[2] = {0, 0};
  for (int silent = 0; silent < 2; silent++) {
    SID sid;
    sid.sidreg[0x18] = 0x0f | (silent ? 0x80 : 0x00);
    SIDVoice &voice = sid.sidVoice[2];
    voice.updVarFrequency(FREQ_440);
    voice.updVarEnvelopeSR(0xf0); // full sustain
    voice.updVarEnvelopeAD(0x00); // fast attack
    voice.updVarControl(0x21);

    for (int rasterline = 0; rasterline < 312; rasterline++) {
      if (rasterline == 0) {
        sid.onVolumeWrite(0, 15);
      }
      sid.fillBuffer(rasterline);
    }
    for (uint16_t i = 0; i < SID::getSamplesPerFrame(); i++) {
      int value =
          sid.getSamples()[i] < 0 ? -sid.getSamples()[i] : sid.getSamples()[i];
      if (value > peaks[silent]) {
        peaks[silent] = value;
      }
    }
  }

  CHECK(peaks[0] > 2000, "the third voice only reached %d without the mute",
        peaks[0]);
  CHECK(peaks[1] * 2 < peaks[0],
        "muting the third voice left %d, the unmuted voice reaches %d",
        peaks[1], peaks[0]);
}

static void testDefaultEnvelopeRates() {
  printf("sid: AD=0 and SR=0 are the fastest rates, not a frozen envelope\n");
  // Lode Runner writes SR=$B0 and opens the gate without ever writing AD.
  // AD therefore keeps its reset value 0, which is the fastest attack.
  SID sid;
  sid.sidreg[0x18] = 0x0f;
  SIDVoice &voice = sid.sidVoice[0];
  voice.updVarEnvelopeSR(0xb0);
  voice.updVarControl(0x11); // triangle, gate on, AD never written

  int peak = 0;
  for (int rasterline = 0; rasterline < 312; rasterline++) {
    if (rasterline == 0) {
      sid.onVolumeWrite(0, 15);
    }
    sid.fillBuffer(rasterline);
  }
  for (uint16_t i = 0; i < SID::getSamplesPerFrame(); i++) {
    int value =
        sid.getSamples()[i] < 0 ? -sid.getSamples()[i] : sid.getSamples()[i];
    if (value > peak) {
      peak = value;
    }
  }
  CHECK(peak > 500, "the voice with default AD only reached %d, want sound",
        peak);

  // The effect in the game later changes the frequency of that voice.
  SID effect;
  effect.sidreg[0x18] = 0x0f;
  SIDVoice &effectVoice = effect.sidVoice[0];
  effectVoice.updVarFrequency(0x6000);
  effectVoice.updVarEnvelopeSR(0xb0);
  effectVoice.updVarControl(0x11);
  for (int rasterline = 0; rasterline < 312; rasterline++) {
    if (rasterline == 0) {
      effect.onVolumeWrite(0, 15);
    }
    effect.fillBuffer(rasterline);
  }
  peak = 0;
  for (uint16_t i = 0; i < SID::getSamplesPerFrame(); i++) {
    int value = effect.getSamples()[i] < 0 ? -effect.getSamples()[i]
                                           : effect.getSamples()[i];
    if (value > peak) {
      peak = value;
    }
  }
  CHECK(peak > 500, "the frequency change only reached %d, want sound", peak);
}

static void testEmuVolume() {
  printf("sid: the emulator volume can be read back\n");
  SID sid;
  sid.setEmuVolume(50);
  CHECK(sid.getEmuVolume() == 50, "the volume read back as %u, want 50",
        sid.getEmuVolume());
  sid.setEmuVolume(200);
  CHECK(sid.getEmuVolume() == 200, "the volume read back as %u, want 200",
        sid.getEmuVolume());
}

static void testResetKeepsEmuVolume() {
  printf("sid: a reset keeps the emulator volume and clears the registers\n");
  SID sid;
  sid.setEmuVolume(77);
  sid.sidreg[0x18] = 0x0f;
  sid.sidreg[0x00] = 0x34;

  sid.reset();

  CHECK(sid.getEmuVolume() == 77,
        "the reset changed the emulator volume to %u, want 77",
        sid.getEmuVolume());
  CHECK(sid.sidreg[0x18] == 0, "the reset left volume register $%02x",
        sid.sidreg[0x18]);
  CHECK(sid.sidreg[0x00] == 0, "the reset left register $00 at $%02x",
        sid.sidreg[0x00]);
}

int main() {
  printf("SID 6581\n");

  testOscillatorFrequency();
  testWaveforms();
  testEnvelope();
  testGateRetrigger();
  testTestBit();
  testNoise();
  testVolumeDcOffset();
  testVoice3Silent();
  testDefaultEnvelopeRates();
  testEmuVolume();
  testResetKeepsEmuVolume();

  printf("\n%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
