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
#ifndef SID_H
#define SID_H

#include "Config.h"
#include "sound/SoundDriver.h"
#include <cstdint>

class SIDVoice {
private:
  enum ADSRState { ATTACK, DECAY, SUSTAIN, RELEASE, IDLE };

  float phase;
  float phaseIncrement;
  float pulseWidth;
  float sustainVolume;
  float attackAdd;
  float decayAdd;
  float releaseAdd;
  ADSRState adsrState;
  float noiseValue;
  uint32_t lfsr;
  bool syncNextVoice;
  bool ringmod;

  void nextLFSR();
  float getNoiseNormalized() const;

public:
  uint8_t control;
  uint8_t voice;
  float sample;
  float envelope;
  SIDVoice *nextVoice;
  SIDVoice *prevVoice;

  SIDVoice();
  void init();
  bool isActive();
  void updVarFrequency(uint16_t freq);
  void updVarPulseWidth(uint16_t pw);
  void updVarEnvelopeAD(uint8_t val);
  void updVarEnvelopeSR(uint8_t val);
  void updVarControl(uint8_t val);
  float updateEnvelope();
  float generateSample();
};

class SID {
private:
  static constexpr uint8_t VOLUME_MULTIPLICATOR = 120;
  static const uint16_t NUMSAMPLESPERFRAME = AUDIO_SAMPLE_RATE / 50;
  // emulate the DC offset of the 6581 output stage: every change of the volume
  // register shifts the DC level and therefore produces an audible click.
  // this is used by "digis" (PCM playback via rapid $d418 writes)
  static constexpr float DC_OFFSET_FACTOR = 0.35f;
  // overall output gain, keeps some headroom for the DC offset
  static constexpr float MASTER_GAIN = 0.9f;
  // one pole high pass (dc blocker), ~15hz at 44100hz sample rate
  static constexpr float DC_BLOCK_FACTOR = 0.998f;
  static constexpr uint8_t MAXVOLUMEEVENTS = 64;
  struct VolumeEvent {
    uint8_t cycle;
    uint8_t volume;
  };
  int16_t samples[NUMSAMPLESPERFRAME];
  SoundDriver *sound;
  uint16_t actSampleIdx;
  bool voice2silent;
  VolumeEvent volEvents[MAXVOLUMEEVENTS];
  uint8_t volEventCnt;
  uint8_t curVolume;
  float dcBlockLastIn;
  float dcBlockLastOut;

  int16_t generateSample();
  float dcBlock(float in);

public:
  SIDVoice sidVoice[3];
  float c64Volume;
  float emuVolume;
  uint8_t emuVolumeScaled;
  uint8_t sidreg[0x20];

  SID();
  void initSID();
  void init();
  void startSound(uint8_t voice, uint8_t val);
  void stopSound(uint8_t voice);
  void onVolumeWrite(uint8_t cycle, uint8_t volume);
  void fillBuffer(uint16_t rasterline);
  void playAudio();
  uint8_t getEmuVolume();
  void setEmuVolume(uint8_t volume);
  void resetVoices();
};
#endif // SID_H
