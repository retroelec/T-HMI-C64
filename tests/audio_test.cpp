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
 Checks the audio path of the CYD: the ring buffer between the emulation and
 the DAC DMA, and the 16 to 8 bit conversion of the SID samples.

     make test

 Both headers are plain C++ (no ESP-IDF, no hardware), so the two pieces that
 decide about the sound quality can be checked on the host.

 The first test is the regression test for the bug that made the CYD sound
 bad: the DMA buffer of the dac_continuous driver holds 512 bytes while the
 SID delivers 882 samples (AUDIO_SAMPLE_RATE / 50) per frame. The old code
 copied only the first 512 samples and repeated them, so the last 40 % of
 every frame never reached the DAC. A ring buffer decouples both sizes - and
 this test fails if one byte is lost, repeated or reordered.
*/

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "sound/CYDAudioResampler.h"
#include "sound/CYDAudioRing.h"
#include "sound/CYDDacConverter.h"
#include "sound/CYDDacDmaFormat.h"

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

// One frame of the emulator (AUDIO_SAMPLE_RATE / 50), one DMA buffer of the
// CYD DAC and the 16 bit slots it transmits. Config.h pulls in the board
// drivers, so the values are repeated here instead of including it.
static const size_t FRAME = 882;
static const size_t DMA = 512;
static const size_t SLOT = 2; // 16 bit slot on the ESP32, sample in high byte
static const size_t PERCALLBACK = DMA / SLOT;

// The DMA callback fills a raw buffer of the driver, so the samples have to be
// expanded into the 16 bit slots first (cydDacDmaWrite()) and the DAC only
// takes the high byte of each slot. Only the samples that came out of the ring
// are appended to `played`; the fill of an underrun is covered by
// testDmaSlotFormat().
static size_t dmaCallback(CYDAudioRing &ring, std::vector<uint8_t> &samples,
                          std::vector<uint8_t> &dma,
                          std::vector<uint8_t> &played) {
  size_t done = ring.read(samples.data(), PERCALLBACK);
  cydDacDmaWrite(samples.data(), done, dma.data(), dma.size(), SLOT,
                 CYDDacConverter::MIDDLE);
  for (size_t i = 0; i < done; i++) {
    played.push_back(dma[i * SLOT + SLOT - 1]);
  }
  return done;
}

// Runs the same sizes and rates as CYDSound: playAudio() queues a whole frame,
// the DMA callback asks for one DMA buffer whenever the DAC has played its
// samples. Every sample must reach the output exactly once, in order.
static void testEveryFrameReachesTheOutput() {
  std::vector<uint8_t> storage(4096);
  CYDAudioRing ring(storage.data(), storage.size());

  std::vector<uint8_t> produced;
  std::vector<uint8_t> played;
  std::vector<uint8_t> frame(FRAME);
  std::vector<uint8_t> samples(PERCALLBACK);
  std::vector<uint8_t> dma(DMA);
  uint8_t value = 0;
  int overruns = 0;
  int underruns = 0;

  // 50 frames = 1 s of audio
  for (size_t f = 0; f < 50; f++) {
    for (size_t i = 0; i < FRAME; i++) {
      frame[i] = value++;
    }
    produced.insert(produced.end(), frame.begin(), frame.end());
    if (ring.getFree() < FRAME) {
      overruns++;
    } else {
      ring.write(frame.data(), FRAME);
    }

    // the DMA releases a buffer every PERCALLBACK samples of audio time
    size_t due = (f + 1) * FRAME / PERCALLBACK;
    while (played.size() / PERCALLBACK < due) {
      if (dmaCallback(ring, samples, dma, played) < PERCALLBACK) {
        underruns++;
      }
    }
  }

  // the DMA is still playing the current buffer, so the rest of the last
  // frame is queued and comes out with the next callback
  size_t queued = ring.getFilled();
  CHECK(queued < PERCALLBACK, "%zu samples were left over in the ring", queued);
  dmaCallback(ring, samples, dma, played);

  CHECK(overruns == 0, "%d frames dropped in a rate matched simulation",
        overruns);
  CHECK(underruns == 0, "%d underruns in a rate matched simulation", underruns);
  CHECK(played.size() == produced.size(), "played %zu bytes, produced %zu",
        played.size(), produced.size());
  int mismatch = -1;
  size_t n = played.size() < produced.size() ? played.size() : produced.size();
  for (size_t i = 0; i < n; i++) {
    if (played[i] != produced[i]) {
      mismatch = (int)i;
      break;
    }
  }
  CHECK(mismatch < 0,
        "first difference at byte %d (a DMA buffer used to carry the bytes "
        "one to one instead of in the high byte of a 16 bit slot, so only "
        "every second sample was played)",
        mismatch);
}

// The format of the raw DMA buffer: 16 bit slots, sample in the high byte,
// low byte untouched, and a fill level for the slots of an underrun.
static void testDmaSlotFormat() {
  const uint8_t samples[8] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
  std::vector<uint8_t> buf(16, 0xee);

  cydDacDmaWrite(samples, 8, buf.data(), buf.size(), SLOT, 0x80);
  bool highByte = true;
  bool lowUntouched = true;
  for (size_t i = 0; i < 8; i++) {
    if (buf[i * SLOT + SLOT - 1] != samples[i]) {
      highByte = false;
    }
    if (buf[i * SLOT] != 0xee) {
      lowUntouched = false;
    }
  }
  CHECK(highByte, "the sample is not in the high byte of the 16 bit slot");
  CHECK(lowUntouched, "the low byte of a slot was overwritten");

  // an underrun holds the last level in the slots behind the data
  std::fill(buf.begin(), buf.end(), 0);
  uint8_t few[3] = {1, 2, 3};
  cydDacDmaWrite(few, 3, buf.data(), buf.size(), SLOT, 0x80);
  bool filled = true;
  for (size_t i = 0; i < 8; i++) {
    uint8_t want = i < 3 ? few[i] : 0x80;
    if (buf[i * SLOT + SLOT - 1] != want) {
      filled = false;
    }
  }
  CHECK(filled, "the underrun fill does not hold the last level");

  // without 16 bit alignment one byte is one slot
  std::fill(buf.begin(), buf.end(), 0);
  cydDacDmaWrite(samples, 8, buf.data(), 8, 1, 0x80);
  CHECK(memcmp(buf.data(), samples, 8) == 0,
        "1 byte slots are not written one to one");

  // more samples than slots must never write past the buffer
  std::vector<uint8_t> small(4, 0);
  cydDacDmaWrite(samples, 8, small.data(), small.size(), SLOT, 0x80);
  CHECK(small[1] == samples[0] && small[3] == samples[1],
        "writing more samples than slots reach past the buffer");
}

// The resampler stretches the frame of the emulator to the number of samples
// the DAC consumed. It must not create a jump at the frame boundaries, and a
// ratio of 1 has to be a plain copy.
static void testResampler() {
  int16_t in[64];
  int16_t out[64];
  for (size_t i = 0; i < 64; i++) {
    in[i] = (int16_t)(i * 100 - 3000);
  }
  cydResampleAudio(in, 64, out, 64);
  CHECK(memcmp(in, out, sizeof(in)) == 0,
        "a ratio of 1 does not pass the samples through");

  int16_t one = 1234;
  int16_t held[5];
  cydResampleAudio(&one, 1, held, 5);
  bool allHeld = true;
  for (size_t i = 0; i < 5; i++) {
    if (held[i] != 1234) {
      allHeld = false;
    }
  }
  CHECK(allHeld, "a single sample is not held when stretching");

  int16_t ramp[100];
  int16_t rampOut[133];
  for (size_t i = 0; i < 100; i++) {
    ramp[i] = (int16_t)(i * 300 - 15000);
  }
  cydResampleAudio(ramp, 100, rampOut, 133);
  CHECK(rampOut[0] == ramp[0] && rampOut[132] == ramp[99],
        "the endpoints are not mapped to the input samples");

  // 440 Hz sine, one emulator frame per block, stretched to the sample count
  // of a CYD that runs at 75 % (882 -> 1176), 8 blocks in a row
  const size_t inLen = FRAME;
  const size_t outLen = 1176;
  std::vector<int16_t> frame(inLen);
  std::vector<int16_t> resampled(outLen);
  std::vector<int16_t> stream;
  size_t pos = 0;
  for (size_t f = 0; f < 8; f++) {
    for (size_t i = 0; i < inLen; i++, pos++) {
      frame[i] =
          (int16_t)lrint(20000.0 * sin(2.0 * M_PI * 440.0 * pos / 44100));
    }
    cydResampleAudio(frame.data(), inLen, resampled.data(), outLen);
    stream.insert(stream.end(), resampled.begin(), resampled.end());
  }
  int32_t maxStep = 0;
  int32_t peak = 0;
  for (size_t i = 1; i < stream.size(); i++) {
    int32_t step = stream[i] - stream[i - 1];
    if (step < 0) {
      step = -step;
    }
    if (step > maxStep) {
      maxStep = step;
    }
    if (stream[i] > peak) {
      peak = stream[i];
    } else if (-stream[i] > peak) {
      peak = -stream[i];
    }
  }
  // 440 Hz played at 44100 * 882 / 1176 = 33075 Hz gives about 2740 counts
  // between two samples; a discontinuity at a block boundary would be larger
  CHECK(maxStep < 3200, "the resampled signal jumps at a block boundary (%d)",
        (int)maxStep);
  CHECK(peak > 19000 && peak <= 20000, "the amplitude changed (%d)", (int)peak);
}

static void testRingWrapsAround() {
  std::vector<uint8_t> storage(64);
  CYDAudioRing ring(storage.data(), storage.size());
  std::vector<uint8_t> out(64);
  uint8_t in[40];

  for (size_t i = 0; i < 40; i++) {
    in[i] = (uint8_t)(100 + i);
  }
  CHECK(ring.write(in, 40) == 40, "writing 40 bytes into a 64 byte ring");
  CHECK(ring.read(out.data(), 30) == 30, "reading 30 of 40 bytes");
  CHECK(ring.getFilled() == 10, "10 bytes left after the read, got %zu",
        ring.getFilled());

  // another 40 bytes wrap around the end of the buffer
  CHECK(ring.write(in, 40) == 40, "writing across the end of the ring");
  CHECK(ring.getFilled() == 50, "50 bytes queued, got %zu", ring.getFilled());
  CHECK(ring.read(out.data(), 50) == 50, "reading the queued bytes");

  bool order = true;
  for (size_t i = 0; i < 10; i++) {
    if (out[i] != (uint8_t)(100 + 30 + i)) {
      order = false;
    }
  }
  for (size_t i = 0; i < 40; i++) {
    if (out[10 + i] != (uint8_t)(100 + i)) {
      order = false;
    }
  }
  CHECK(order, "the bytes did not survive the wrap around in order");
}

static void testRingWritesOnlyWhatFits() {
  std::vector<uint8_t> storage(16);
  CYDAudioRing ring(storage.data(), storage.size());
  uint8_t in[16] = {};
  std::vector<uint8_t> out(16);

  CHECK(ring.write(in, 16) == 16, "the ring does not take a full buffer");
  CHECK(ring.getFree() == 0, "a full ring reports free space");
  // a partial write must not split or reorder anything
  CHECK(ring.write(in, 8) == 0, "a full ring accepted more data");
  CHECK(ring.read(out.data(), 4) == 4, "reading from a full ring");
  CHECK(ring.write(in, 8) == 4, "a ring with 4 free bytes took more");
  CHECK(ring.getFilled() == 16, "the ring is not full again, %zu",
        ring.getFilled());
}

static void testConverterSilence() {
  CYDDacConverter conv;
  bool constant = true;
  for (int i = 0; i < 1000; i++) {
    if (conv.convert(0) != CYDDacConverter::MIDDLE) {
      constant = false;
    }
  }
  CHECK(constant, "silence does not map to the middle of the DAC range");
}

static void testConverterClipsWithoutLatching() {
  CYDDacConverter conv;
  // hold the upper rail: the feedback error saturates and must not run away
  for (int i = 0; i < 64; i++) {
    conv.convert(32767);
  }
  CHECK(conv.convert(32767) == 255, "full scale positive does not clip at 255");
  // ... and the first silent sample after it is back at the middle
  CHECK(conv.convert(0) == CYDDacConverter::MIDDLE,
        "the error feedback stayed on the rail after the signal went silent");

  CYDDacConverter conv2;
  for (int i = 0; i < 64; i++) {
    conv2.convert(-32768);
  }
  CHECK(conv2.convert(-32768) == 0, "full scale negative does not clip at 0");
  CHECK(conv2.convert(0) == CYDDacConverter::MIDDLE,
        "the error feedback stayed on the rail after the signal went silent");
}

// The average output must follow the average input: rounding and the error
// feedback may not shift the level (a bias would be a DC offset the DAC
// outputs as a constant, which the AC coupling of the CYD turns into a click
// at the start of every sound).
static void testConverterHasNoDcBias() {
  CYDDacConverter conv;
  // a slow ramp from -20000 to 20000, well below full scale
  const int n = 4000;
  double sum = 0;
  for (int i = 0; i < n; i++) {
    int16_t in = (int16_t)(-20000 + (40000 * i) / n);
    uint8_t out = conv.convert(in);
    sum += (double)out * 256.0 - 32768.0 - (double)in;
  }
  double mean = sum / n;
  CHECK(fabs(mean) < 40.0, "the conversion has a DC bias of %.1f (16 bit LSB)",
        mean);
}

// Error energy below fs/16, i.e. the band where the quantization noise of an
// 8 bit DAC is heard. A 16 tap moving average is a crude but stable stand in
// for that band.
static double inBandError(bool shaped, double *total) {
  CYDDacConverter conv;
  const int n = 44100;
  std::vector<double> err(n);
  for (int i = 0; i < n; i++) {
    int16_t in = (int16_t)lrint(8000.0 * sin(2.0 * M_PI * 1000.0 * i / 44100));
    uint8_t out;
    if (shaped) {
      out = conv.convert(in);
    } else {
      out = (uint8_t)(((int32_t)in + 32768) >> 8); // the former truncation
    }
    err[i] = (double)out * 256.0 - 32768.0 - (double)in;
  }
  double sum = 0;
  for (int i = n / 2; i < n; i++) {
    double acc = 0;
    for (int k = 0; k < 16; k++) {
      acc += err[i - k];
    }
    acc /= 16.0;
    sum += acc * acc;
  }
  double totalSum = 0;
  for (int i = n / 2; i < n; i++) {
    totalSum += err[i] * err[i];
  }
  *total = sqrt(totalSum / (n / 2));
  return sqrt(sum / (n / 2));
}

static void testNoiseShapingMovesNoiseOutOfTheBand() {
  double plainTotal = 0;
  double shapedTotal = 0;
  double plain = inBandError(false, &plainTotal);
  double shaped = inBandError(true, &shapedTotal);
  printf("  in band error: plain %.1f, noise shaped %.1f (16 bit LSB)\n", plain,
         shaped);
  printf("  total error:   plain %.1f, noise shaped %.1f\n", plainTotal,
         shapedTotal);
  // The shaper may not change the overall error power, it only moves it to
  // the high frequencies.
  CHECK(shapedTotal > 0.5 * plainTotal && shapedTotal < 2.0 * plainTotal,
        "the noise shaping changed the total error power (%.1f -> %.1f)",
        plainTotal, shapedTotal);
  CHECK(shaped < 0.6 * plain,
        "the noise shaping did not reduce the error in the audible band "
        "(%.1f -> %.1f)",
        plain, shaped);
}

int main() {
  printf("audio_test\n");
  testEveryFrameReachesTheOutput();
  testDmaSlotFormat();
  testResampler();
  testRingWrapsAround();
  testRingWritesOnlyWhatFits();
  testConverterSilence();
  testConverterClipsWithoutLatching();
  testConverterHasNoDcBias();
  testNoiseShapingMovesNoiseOutOfTheBand();
  printf("%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
