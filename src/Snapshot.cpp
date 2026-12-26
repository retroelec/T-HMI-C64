/*
 Copyright (C) 2024-2026 retroelec <retroelec42@gmail.com>

 This program is free software; you can redistribute it and/or modify it
 under the terms of the GNU General Public License as published by the
 Free Software Foundation; either version 3 of the License, or (at your
 option) any later version.

 This program is distributed in the hope that it will be useful, but
 WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General
 Public License for more details.

 For the complete text of the GNU General Public License see
 http://www.gnu.org/licenses/.
*/
#include "Snapshot.h"

#include "C64Sys.h"
#include "platform/PlatformManager.h"
#include <cstring>

#ifdef USE_SNAPSHOT

static const char *TAG = "Snapshot";

namespace {

// "C64SNAP" plus a format version. The version is part of the magic, so an
// older or newer blob is rejected instead of being misread.
const char SNAPSHOT_MAGIC[8] = {'C', '6', '4', 'S', 'N', 'A', 'P', '3'};

uint32_t crc32(const std::string &data, size_t length) {
  uint32_t crc = 0xffffffffu;
  for (size_t i = 0; i < length; i++) {
    crc ^= static_cast<uint8_t>(data[i]);
    for (int bit = 0; bit < 8; bit++) {
      crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
  }
  return ~crc;
}

void append8(std::string &out, uint8_t value) {
  out.push_back(static_cast<char>(value));
}

void append16(std::string &out, uint16_t value) {
  append8(out, value & 0xff);
  append8(out, (value >> 8) & 0xff);
}

void append32(std::string &out, uint32_t value) {
  append16(out, value & 0xffff);
  append16(out, (value >> 16) & 0xffff);
}

/// Sequential reader that never reads past the end of the blob.
class Reader {
public:
  explicit Reader(const std::string &data) : data(data) {}

  bool ok() const { return valid; }
  size_t pos() const { return offset; }

  uint8_t u8() {
    if (offset >= data.size()) {
      valid = false;
      return 0;
    }
    return static_cast<uint8_t>(data[offset++]);
  }

  uint16_t u16() {
    uint16_t lo = u8();
    uint16_t hi = u8();
    return lo | (hi << 8);
  }

  void bytes(void *dest, size_t count) {
    if (offset + count > data.size()) {
      valid = false;
      return;
    }
    std::memcpy(dest, data.data() + offset, count);
    offset += count;
  }

private:
  const std::string &data;
  size_t offset = 0;
  bool valid = true;
};

} // namespace

std::string Snapshot::exportState(C64Sys *cpu) {
  std::string out;
  // ~131 KB, so reserve up front to avoid reallocations.
  out.reserve(132000);

  out.append(SNAPSHOT_MAGIC, sizeof(SNAPSHOT_MAGIC));

  out.append(reinterpret_cast<const char *>(cpu->getRamPtr()), 65536);
  // The colour RAM is a separate 1000 byte array behind $d800.
  out.append(reinterpret_cast<const char *>(cpu->vic.colormap), 1000);

  // CPU. The status register is built from the live flag variables, the `sr`
  // member alone would not restore what the CPU executes with.
  append16(out, cpu->getPC());
  append8(out, cpu->getLiveStatus());
  append8(out, cpu->getA());
  append8(out, cpu->getX());
  append8(out, cpu->getY());
  append8(out, cpu->getSP());
  // Where in the rasterline the CPU stands: cycles already used in this line
  // and the overrun carried into the next one. Without them a state restored
  // in the middle of a line shifts the CPU phase against the renderer.
  append8(out, cpu->numofcycles);
  append8(out, cpu->adjustcycles);

  // VIC
  out.append(reinterpret_cast<const char *>(cpu->vic.vicreg), 0x40);
  append8(out, cpu->vic.latchd011);
  append8(out, cpu->vic.latchd012);
  append16(out, cpu->vic.vicmem);
  append16(out, cpu->vic.bitmapstart);
  append16(out, cpu->vic.screenmemstart);

  // The VIC state behind the registers: raster position, badline and scroll
  // counters, VSP offset and the sprite DMA latches. A restored machine
  // without it would start with fresh counters, which shows up as a shifted
  // character row, a missing charset base or missing sprites in the first
  // frames.
  VIC::ResumeState resume = cpu->vic.getResumeState();
  append16(out, resume.rasterline);
  append8(out, resume.d011LineStart);
  append8(out, resume.scroll);
  append8(out, resume.scrollBaseRow);
  append8(out, resume.vcRow);
  append8(out, resume.vcRowPrev);
  append8(out, resume.rc);
  append8(out, resume.rcPrev);
  append8(out, resume.badlineCounter);
  append16(out, resume.vspShift);
  append16(out, resume.vspPrevShift);
  append8(out, resume.lineSteal);
  append8(out, resume.prevLineSteal);
  out.append(reinterpret_cast<const char *>(resume.spriteDmaRemaining), 8);
  out.append(reinterpret_cast<const char *>(resume.spriteDmaY), 8);
  out.append(reinterpret_cast<const char *>(resume.spriteDmaPtr), 8);
  out.append(reinterpret_cast<const char *>(resume.spriteDmaYPrev), 8);
  append8(out, resume.charsetKind);
  append16(out, resume.charsetOffset);
  append8(out, resume.scrollLatched ? 1 : 0);
  append8(out, resume.vcRowValid ? 1 : 0);
  append8(out, resume.vcRowValidPrev ? 1 : 0);
  append8(out, resume.badlineThisLine ? 1 : 0);
  append8(out, resume.vertborder ? 1 : 0);
  append8(out, resume.denbadline ? 1 : 0);
  append8(out, resume.vspApplied ? 1 : 0);
  append8(out, resume.vspPrevValid ? 1 : 0);

  // The frame the VIC drew last, so a restored machine shows the same picture
  // before the next frame is rendered (and while it stays halted).
  out.append(reinterpret_cast<const char *>(cpu->vic.getBitmap()), 320 * 200);

  // PLA / banking
  // PLA / banking: the port latch and the direction register that decides
  // which of its bits reach the pins
  append8(out, cpu->getRegister1());
  append8(out, cpu->getPortDdr());

  // CIA 1 + CIA 2
  out.append(reinterpret_cast<const char *>(cpu->cia1.ciareg), 0x10);
  append16(out, cpu->cia1.timerA);
  append16(out, cpu->cia1.timerB);
  append8(out, cpu->cia1.underflowTimerA ? 1 : 0);
  append8(out, cpu->cia1.latchdc0d);

  out.append(reinterpret_cast<const char *>(cpu->cia2.ciareg), 0x10);
  append16(out, cpu->cia2.timerA);
  append16(out, cpu->cia2.timerB);
  append8(out, cpu->cia2.underflowTimerA ? 1 : 0);
  append8(out, cpu->cia2.latchdc0d);

  // SID
  out.append(reinterpret_cast<const char *>(cpu->sid.sidreg), 0x20);
  append8(out, cpu->sid.getEmuVolume());

  // Machine modes. joystickmode/kbjoystickmode decide which port the driver
  // and the keyboard write to.
  append8(out, cpu->joystickmode);
  append8(out, cpu->kbjoystickmode);
  // Informational only: a snapshot of a machine with an attached image is not
  // restorable on its own, the drive state is not part of the blob.
  append8(out, cpu->floppy.d64attached ? 1 : 0);

  append32(out, crc32(out, out.size()));
  return out;
}

bool Snapshot::importState(C64Sys *cpu, const std::string &data) {
  if (data.size() < sizeof(SNAPSHOT_MAGIC) + 4) {
    return false;
  }
  if (std::memcmp(data.data(), SNAPSHOT_MAGIC, sizeof(SNAPSHOT_MAGIC)) != 0) {
    return false;
  }
  uint32_t storedCrc = 0;
  {
    size_t pos = data.size() - 4;
    storedCrc = static_cast<uint8_t>(data[pos]) |
                (static_cast<uint8_t>(data[pos + 1]) << 8) |
                (static_cast<uint8_t>(data[pos + 2]) << 16) |
                (static_cast<uint8_t>(data[pos + 3]) << 24);
  }
  if (crc32(data, data.size() - 4) != storedCrc) {
    return false;
  }

  Reader in(data);
  char magic[sizeof(SNAPSHOT_MAGIC)];
  in.bytes(magic, sizeof(magic));
  if (std::memcmp(magic, SNAPSHOT_MAGIC, sizeof(magic)) != 0) {
    return false;
  }

  in.bytes(cpu->getRamPtr(), 65536);
  in.bytes(cpu->vic.colormap, 1000);

  uint16_t newPC = in.u16();
  uint8_t newStatus = in.u8();
  uint8_t newA = in.u8();
  uint8_t newX = in.u8();
  uint8_t newY = in.u8();
  uint8_t newSP = in.u8();
  uint8_t newLineCycles = in.u8();
  uint8_t newAdjust = in.u8();

  uint8_t vicRegs[0x40] = {0};
  in.bytes(vicRegs, 0x40);
  uint8_t latchd011 = in.u8();
  uint8_t latchd012 = in.u8();
  uint16_t vicmem = in.u16();
  uint16_t bitmapstart = in.u16();
  uint16_t screenmemstart = in.u16();

  VIC::ResumeState resume = {};
  resume.rasterline = in.u16();
  resume.d011LineStart = in.u8();
  resume.scroll = in.u8();
  resume.scrollBaseRow = in.u8();
  resume.vcRow = in.u8();
  resume.vcRowPrev = in.u8();
  resume.rc = in.u8();
  resume.rcPrev = in.u8();
  resume.badlineCounter = in.u8();
  resume.vspShift = in.u16();
  resume.vspPrevShift = in.u16();
  resume.lineSteal = in.u8();
  resume.prevLineSteal = in.u8();
  in.bytes(resume.spriteDmaRemaining, 8);
  in.bytes(resume.spriteDmaY, 8);
  in.bytes(resume.spriteDmaPtr, 8);
  in.bytes(resume.spriteDmaYPrev, 8);
  resume.charsetKind = in.u8();
  resume.charsetOffset = in.u16();
  resume.scrollLatched = in.u8() != 0;
  resume.vcRowValid = in.u8() != 0;
  resume.vcRowValidPrev = in.u8() != 0;
  resume.badlineThisLine = in.u8() != 0;
  resume.vertborder = in.u8() != 0;
  resume.denbadline = in.u8() != 0;
  resume.vspApplied = in.u8() != 0;
  resume.vspPrevValid = in.u8() != 0;

  std::string frame(320 * 200, '\0');
  in.bytes(&frame[0], frame.size());

  uint8_t register1 = in.u8();
  uint8_t portDdr = in.u8();

  uint8_t cia1Regs[0x10] = {0};
  in.bytes(cia1Regs, 0x10);
  uint16_t cia1TimerA = in.u16();
  uint16_t cia1TimerB = in.u16();
  uint8_t cia1UnderflowA = in.u8();
  uint8_t cia1Latch = in.u8();

  uint8_t cia2Regs[0x10] = {0};
  in.bytes(cia2Regs, 0x10);
  uint16_t cia2TimerA = in.u16();
  uint16_t cia2TimerB = in.u16();
  uint8_t cia2UnderflowA = in.u8();
  uint8_t cia2Latch = in.u8();

  uint8_t sidRegs[0x20] = {0};
  in.bytes(sidRegs, 0x20);
  uint8_t sidVolume = in.u8();

  uint8_t joystickMode = in.u8();
  uint8_t kbJoystickMode = in.u8();
  in.u8(); // d64attached, informational only

  // The blob has to be consumed completely, otherwise it is not ours.
  if ((!in.ok()) || (in.pos() != data.size() - 4)) {
    return false;
  }

  // Everything validated, now apply.
  std::memcpy(cpu->vic.vicreg, vicRegs, 0x40);
  cpu->vic.latchd011 = latchd011;
  cpu->vic.latchd012 = latchd012;
  cpu->vic.vicmem = vicmem;
  cpu->vic.bitmapstart = bitmapstart;
  cpu->vic.screenmemstart = screenmemstart;
  cpu->vic.setResumeState(resume);
  std::memcpy(cpu->vic.getBitmap(), frame.data(), frame.size());

  // The direction register has to be in place before the latch is written,
  // otherwise the input bits of the port would be filtered the wrong way.
  cpu->setMem(0x0000, portDdr);
  cpu->setMem(0x0001, register1); // restores the PLA/banking state

  std::memcpy(cpu->cia1.ciareg, cia1Regs, 0x10);
  cpu->cia1.timerA = cia1TimerA;
  cpu->cia1.timerB = cia1TimerB;
  cpu->cia1.underflowTimerA = cia1UnderflowA != 0;
  cpu->cia1.latchdc0d = cia1Latch;

  std::memcpy(cpu->cia2.ciareg, cia2Regs, 0x10);
  cpu->cia2.timerA = cia2TimerA;
  cpu->cia2.timerB = cia2TimerB;
  cpu->cia2.underflowTimerA = cia2UnderflowA != 0;
  cpu->cia2.latchdc0d = cia2Latch;

  std::memcpy(cpu->sid.sidreg, sidRegs, 0x20);
  cpu->sid.setEmuVolume(sidVolume);
  // c64Volume is derived from sidreg[0x18] & 0x0f on the next write.
  // Re-init the voices: their oscillator/envelope state is not in the blob.
  cpu->sid.resetVoices();

  cpu->setPC(newPC);
  cpu->setA(newA);
  cpu->setX(newX);
  cpu->setY(newY);
  cpu->setSP(newSP);
  cpu->setLiveStatus(newStatus);
  cpu->numofcycles = newLineCycles;
  cpu->adjustcycles = newAdjust;

  cpu->joystickmode = joystickMode;
  cpu->kbjoystickmode = kbJoystickMode;

  PlatformManager::getInstance().log(LOG_INFO, TAG,
                                     "imported snapshot, pc $%04x", newPC);
  return true;
}

void Snapshot::save(C64Sys *cpu) {
  blob = exportState(cpu);
  PlatformManager::getInstance().log(LOG_INFO, TAG, "save snapshot (%d KB)",
                                     static_cast<int>(blob.size() / 1024));
}

void Snapshot::load(C64Sys *cpu) {
  PlatformManager::getInstance().log(LOG_INFO, TAG, "load snapshot");
  if (blob.empty()) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "no snapshot saved, nothing to load");
    return;
  }
  if (!importState(cpu, blob)) {
    PlatformManager::getInstance().log(LOG_ERROR, TAG,
                                       "stored snapshot is corrupted");
  }
}

#else // !USE_SNAPSHOT

void Snapshot::save(C64Sys *) {}
void Snapshot::load(C64Sys *) {}
std::string Snapshot::exportState(C64Sys *) { return std::string(); }
bool Snapshot::importState(C64Sys *, const std::string &) { return false; }

#endif // USE_SNAPSHOT
