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
#include "C64Sys.h"

#include "CIA.h"
#include "CPU6502.h"
#include "Config.h"
#include "ExtCmdQueue.h"
#include "ExternalCmds.h"
#include "FileConfig.h"
#include "Floppy.h"
#include "Hooks.h"
#include "SID.h"
#include "VIC.h"
#include "joystick/JoystickDriver.h"
#include "joystick/JoystickFactory.h"
#include "keyboard/KeyboardDriver.h"
#include "keyboard/KeyboardFactory.h"
#include "nlohmann/json.hpp"
#include "platform/PlatformManager.h"
#include "roms/RomSet.h"
#include <atomic>
#include <cstdint>
#include <tuple>

static const char *TAG = "C64Sys";

// read dc00 / dc01:
// from
// https://retrocomputing.stackexchange.com/questions/6421/reading-both-keyboard-and-joystick-with-non-kernal-code-on-c64
// There may be multiple connections to ground, making this a "wired-OR" system:
// any one of these connections, if made to ground, will force the line low
// regardless of how any other connection is set. In other words, it's not
// possible for the line to be high if anything on that line wants to bring it
// low.
// => use "(cia1.ciareg[0x00] | ~ddra) & input;" instead of
// "(cia1.ciareg[0x00] & ddra) | (input & ~ddra);"

uint8_t C64Sys::getDC01(uint8_t dc00, bool xchgports) {
  uint8_t kbcodedc01 =
      xchgports ? keyboard->getKBCodeDC00() : keyboard->getKBCodeDC01();
  uint8_t kbcodedc00 =
      xchgports ? keyboard->getKBCodeDC01() : keyboard->getKBCodeDC00();
  bool injected =
      actInGameKeycodeChosen.load(std::memory_order_acquire) && (!xchgports);
  if (injected) {
    kbcodedc00 = actInGameKeycode.dc00;
    kbcodedc01 = actInGameKeycode.dc01;
  }
  // A key that was injected (REST API, joystick only text input) carries its
  // own modifier bits; the keyboard driver only knows the shift state of a key
  // that is really pressed on the host keyboard.
  uint8_t modifier =
      injected ? actInGameKeycode.modifier : keyboard->getShiftctrlcode();
  if (dc00 == 0) {
    return kbcodedc01;
  }
  // key combined with a "special key" (shift, ctrl, commodore)?
  if ((~dc00 & 2) && (modifier & 1)) { // *query* left shift key?
    if (kbcodedc00 == 0xfd) {
      // handle scan of key codes in the same "row"
      return kbcodedc01 & 0x7f;
    } else {
      return 0x7f;
    }
  } else if ((~dc00 & 0x40) && (modifier & 1)) { // *query* right shift key?
    if (kbcodedc00 == 0xbf) {
      // handle scan of key codes in the same "row"
      return kbcodedc01 & 0xef;
    } else {
      return 0xef;
    }
  } else if ((~dc00 & 0x80) && (modifier & 2)) { // *query* ctrl key?
    if (kbcodedc00 == 0x7f) {
      // handle scan of key codes in the same "row"
      return kbcodedc01 & 0xfb;
    } else {
      return 0xfb;
    }
  } else if ((~dc00 & 0x80) && (modifier & 4)) { // *query* commodore key?
    if (kbcodedc00 == 0x7f) {
      // handle scan of key codes in the same "row"
      return kbcodedc01 & 0xdf;
    } else {
      return 0xdf;
    }
  }
  // query "main" key press
  if (dc00 == kbcodedc00) {
    return kbcodedc01;
  } else {
    return 0xff;
  }
}

uint8_t C64Sys::getMem(uint16_t addr) {
#ifdef USE_DEBUGGER
  if (dbg.watchActive()) {
    dbg.memAccess(addr, false);
  }
#endif
  // Fast path: below $a000 only the two processor port registers are special,
  // and no bank switching can change that. Zero page, stack, screen memory and
  // most program code live there, so this covers the majority of the accesses
  // the CPU makes (the chain below is long, and this is the hot path of the
  // whole emulation).
  if ((addr >= 2) && (addr < 0xa000)) {
    return ram[addr];
  }
  if ((!bankARAM) && ((addr >= 0xa000) && (addr <= 0xbfff))) {
    //    basic rom
    return basicrom[addr - 0xa000];
  } else if ((!bankERAM) && (addr >= 0xe000)) {
    // kernal rom
    return kernalrom[addr - 0xe000];
  } else if (bankDIO && (addr >= 0xd000) && (addr <= 0xdfff)) {
    // ** VIC **
    if (addr <= 0xd3ff) {
      uint8_t vicidx = (addr - 0xd000) % 0x40;
      if ((vicidx == 0x1e) || (vicidx == 0x1f)) {
        uint8_t val = vic.vicreg[vicidx];
        vic.vicreg[vicidx] = 0;
        return val;
      } else if (vicidx == 0x11) {
        uint8_t raster8 = (vic.rasterline >= 256) ? 0x80 : 0;
        return (vic.vicreg[0x11] & 0x7f) | raster8;
      } else {
        return vic.vicreg[vicidx];
      }
    }
    // ** SID **
    else if (addr <= 0xd7ff) {
      uint8_t sididx = (addr - 0xd400) % 0x20;
      if (sididx == 0x1b) {
        return PlatformManager::getInstance().getRandomByte();
      } else if (sididx == 0x1c) {
        return static_cast<uint8_t>(sid.sidVoice[2].envelope) * 255.0f;
      } else {
        return sid.sidreg[sididx];
      }
    }
    // ** Colorram **
    else if (addr <= 0xdbff) {
      return vic.colormap[addr - 0xd800];
    }
    // ** CIA 1 **
    else if (addr <= 0xdcff) {
      uint8_t ciaidx = (addr - 0xdc00) % 0x10;
      if (ciaidx == 0x00) {
        uint8_t ddra = cia1.ciareg[0x02];
        uint8_t ddrb = cia1.ciareg[0x03];
        // Input pins float high; only pins configured as outputs drive a
        // low level into the keyboard matrix.
        uint8_t input = getDC01(cia1.ciareg[0x01] | ~ddrb, true);
        if ((joystickmode == 2) && (!specialjoymode)) {
          if (input == 0xff) {
            // no key pressed -> return joystick value (of real joystick)
            input = joystick->getValue();
          }
        } else if (kbjoystickmode == 2) {
          uint8_t restJoy = restJoyValue.load(std::memory_order_acquire);
          if (restJoy != 0xff) {
            input = restJoy;
          } else if (input == 0xff) {
            // no key pressed -> return joystick value (of keyboard joystick)
            input = keyboard->getKBJoyValue();
          }
        }
        return (cia1.ciareg[0x00] | ~ddra) & input;
      } else if (ciaidx == 0x01) {
        uint8_t ddra = cia1.ciareg[0x02];
        uint8_t ddrb = cia1.ciareg[0x03];
        // Input pins float high; only pins configured as outputs drive a
        // low level into the keyboard matrix.
        uint8_t input = getDC01(cia1.ciareg[0x00] | ~ddra, false);
        if ((joystickmode == 2) && (!specialjoymode)) {
          // special case: handle fire2 button -> space key
          if ((cia1.ciareg[0x00] == 0x7f) && joystick->getFire2()) {
            return 0xef;
          }
        }
        if ((joystickmode == 1) && (!specialjoymode)) {
          if (input == 0xff) {
            // no key pressed -> return joystick value (of real joystick)
            input = joystick->getValue();
          }
        } else if (kbjoystickmode == 1) {
          uint8_t restJoy = restJoyValue.load(std::memory_order_acquire);
          if (restJoy != 0xff) {
            input = restJoy;
          } else if (input == 0xff) {
            // no key pressed -> return joystick value (of keyboard joystick)
            input = keyboard->getKBJoyValue();
          }
        }
        return (cia1.ciareg[0x01] | ~ddrb) & input;
      }
      return cia1.getCommonCIAReg(ciaidx);
    }
    // ** CIA 2 **
    else if (addr <= 0xddff) {
      uint8_t ciaidx = (addr - 0xdd00) % 0x10;
      if (ciaidx == 0x00) {
        uint8_t ddra = cia2.ciareg[0x02];
        return cia2.ciareg[0x00] | ~ddra;
      } else if (ciaidx == 0x01) {
        uint8_t ddrb = cia2.ciareg[0x03];
        return cia2.ciareg[0x01] | ~ddrb;
      } else if (ciaidx == 0x0d) {
        nmiAck = true;
      }
      return cia2.getCommonCIAReg(ciaidx);
    }
  } else if ((!bankDRAM) && (addr >= 0xd000) && (addr <= 0xdfff)) {
    // dxxx character rom
    return charrom[addr - 0xd000];
  } else if (addr == 0x0000) {
    return portDdr;
  } else if (addr == 0x0001) {
    return portPins();
  }
  // ram
  return ram[addr];
}

void C64Sys::decodeRegister1(uint8_t val) {
  switch (val) {
  case 0:
  case 4:
    bankARAM = true;
    bankDRAM = true;
    bankERAM = true;
    bankDIO = false;
    break;
  case 1:
    bankARAM = true;
    bankDRAM = false;
    bankERAM = true;
    bankDIO = false;
    break;
  case 2:
    bankARAM = true;
    bankDRAM = false;
    bankERAM = false;
    bankDIO = false;
    break;
  case 3:
    bankARAM = false;
    bankDRAM = false;
    bankERAM = false;
    bankDIO = false;
    break;
  case 5:
    bankARAM = true;
    bankDRAM = true;
    bankERAM = true;
    bankDIO = true;
    break;
  case 6:
    bankARAM = true;
    bankDRAM = true;
    bankERAM = false;
    bankDIO = true;
    break;
  case 7:
    bankARAM = false;
    bankDRAM = true;
    bankERAM = false;
    bankDIO = true;
    break;
  }
}

void C64Sys::setMem(uint16_t addr, uint8_t val) {
#ifdef USE_DEBUGGER
  if (dbg.watchActive()) {
    dbg.memAccess(addr, true);
  }
#endif
  // Fast path, see getMem(): below $a000 only the processor port is special.
  if ((addr >= 2) && (addr < 0xa000)) {
    ram[addr] = val;
    return;
  }
  if (bankDIO && (addr >= 0xd000) && (addr <= 0xdfff)) {
    // ** VIC **
    if (addr <= 0xd3ff) {
      uint8_t vicidx = (addr - 0xd000) % 0x40;
      if (vicidx == 0x11) {
        // only bit 7 of latch register d011 is used
        uint8_t oldd011 = vic.vicreg[vicidx];
        vic.latchd011 = val;
        vic.vicreg[vicidx] = val & 0x7f;
        vic.adaptBaseAddrs(false);
        // numofcycles is the number of cycles already executed in this
        // rasterline. The write itself happens a few cycles into the
        // instruction, which is what the VSP delay window refers to.
        vic.writeD011(oldd011, val & 0x7f, numofcycles + 6);
      } else if (vicidx == 0x12) {
        vic.latchd012 = val;
      } else if (vicidx == 0x16) {
        vic.vicreg[vicidx] = val;
        vic.adaptBaseAddrs(false);
      } else if (vicidx == 0x18) {
        vic.vicreg[vicidx] = val;
        vic.adaptBaseAddrs(false);
      } else if (vicidx == 0x19) {
        // clear given bits
        /*
        // does not work for all games, e.g. bubble bobble
        uint8_t act = vic.vicreg[vicidx];
        act &= ~val;
        if ((act & 7) == 0) {
          act &= ~0x80;
        }
        vic.vicreg[vicidx] = val;
        */
        vic.vicreg[vicidx] = 0;
      } else if ((vicidx == 0x1e) || (vicidx == 0x1f)) {
        vic.vicreg[vicidx] = 0;
      } else {
        vic.vicreg[vicidx] = val;
      }
    }
    // ** SID **
    else if (addr <= 0xd7ff) {
      uint8_t sididx = (addr - 0xd400) % 0x20;
      sid.sidreg[sididx] = val;
      if (sididx <= 0x14) {
        uint8_t voice = sididx / 7;
        int regInVoice = sididx % 7;
        switch (regInVoice) {
        case 0:
        case 1:
          sid.sidVoice[voice].updVarFrequency(sid.sidreg[voice * 7] |
                                              (sid.sidreg[1 + voice * 7] << 8));
          break;
        case 2:
        case 3:
          sid.sidVoice[voice].updVarPulseWidth(
              sid.sidreg[2 + voice * 7] | (sid.sidreg[3 + voice * 7] << 8));
          break;
        case 4:
          sid.sidVoice[voice].updVarControl(sid.sidreg[sididx]);
          break;
        case 5:
          sid.sidVoice[voice].updVarEnvelopeAD(sid.sidreg[sididx]);
          break;
        case 6:
          sid.sidVoice[voice].updVarEnvelopeSR(sid.sidreg[sididx]);
          break;
        }
      } else if (sididx == 0x18) {
        uint8_t volume = val & 0x0f;
        sid.c64Volume = (float)volume / 15.0;
        sid.onVolumeWrite(numofcycles, volume);
      }
    }
    // ** Colorram **
    else if (addr <= 0xdbff) {
      vic.colormap[addr - 0xd800] = val;
    }
    // ** CIA 1 **
    else if (addr <= 0xdcff) {
      uint8_t ciaidx = (addr - 0xdc00) % 0x10;
      if (ciaidx == 0x00) {
        uint8_t ddra = cia1.ciareg[0x02];
        cia1.ciareg[ciaidx] = (cia1.ciareg[ciaidx] & ~ddra) | (val & ddra);
      } else if (ciaidx == 0x01) {
        uint8_t ddrb = cia1.ciareg[0x03];
        cia1.ciareg[ciaidx] = (cia1.ciareg[ciaidx] & ~ddrb) | (val & ddrb);
      } else {
        cia1.setCommonCIAReg(ciaidx, val);
      }
    }
    // ** CIA 2 **
    else if (addr <= 0xddff) {
      uint8_t ciaidx = (addr - 0xdd00) % 0x10;
      if (ciaidx == 0x00) {
        uint8_t bank = val & 3;
        switch (bank) {
        case 0:
          vic.vicmem = 0xc000;
          break;
        case 1:
          vic.vicmem = 0x8000;
          break;
        case 2:
          vic.vicmem = 0x4000;
          break;
        case 3:
          vic.vicmem = 0x0000;
          break;
        }
        // ATN is bit 3 of port A. The KERNAL sends the serial bus addressing
        // bytes (LISTEN, TALK, SECOND, UNLISTEN) with the bit set and releases
        // it for the data bytes, so this is how the drive tells the two apart.
        floppy.setAtn((val & 0x08) != 0);
        cia2.ciareg[ciaidx] = static_cast<uint8_t>(0x94 | bank | (val & 0x08));
        // adapt VIC base addresses
        vic.adaptBaseAddrs(true);
      } else {
        cia2.setCommonCIAReg(ciaidx, val);
      }
    }
  }
  // ** 6510 port **
  else if (addr == 0x0000) {
    // The direction register decides which latch bits reach the pins. A bit
    // that becomes an input again is pulled high by the board, so changing
    // $00 alone can change the bank.
    portDdr = val;
    decodeRegister1(portPins() & 7);
  } else if (addr == 0x0001) {
    // The latch keeps all eight bits, portPins() reports what is on the pins.
    register1 = val;
    decodeRegister1(portPins() & 7);
  }
  // ** ram **
  else {
    ram[addr] = val;
  }
}

void C64Sys::cmd6502halt() {
  cpuhalted = true;
  PlatformManager::getInstance().log(
      LOG_ERROR, TAG, "illegal code, cpu halted, pc = %x", pc - 1);
}

/*
void C64Sys::cmd6502nop1a() {
  PlatformManager::getInstance().log(LOG_INFO, TAG, "nop: %d", micros());
  numofcycles += 2;
}
*/

void C64Sys::cmd6502brk() {
  // The KERNAL image has a BRK where the IEC routines start (see
  // RomSet::patchKernal), so the emulator can answer the call itself.
  if (hooks->handlehooks(pc)) {
    return;
  }
  pc++;
  setPCToIntVec(getMem(0xfffe) + (getMem(0xffff) << 8), true);
}

uint8_t C64Sys::getA() { return a; }
void C64Sys::setA(uint8_t ap) { a = ap; }

uint8_t C64Sys::getX() { return x; }
void C64Sys::setX(uint8_t xp) { x = xp; }

uint8_t C64Sys::getY() { return y; }
void C64Sys::setY(uint8_t yp) { y = yp; }

uint8_t C64Sys::getSP() { return sp; }

uint8_t C64Sys::getSR() { return sr; }

uint16_t C64Sys::getPC() { return pc; }
void C64Sys::setPC(uint16_t newPC) { pc = newPC; }
void C64Sys::setSP(uint8_t spval) { sp = spval; }
void C64Sys::setSR(uint8_t srval) { sr = srval; }
uint8_t *C64Sys::getRamPtr() { return ram; }

void C64Sys::checkciatimers(uint8_t cycles) {
  // CIA 1 TOD alarm
  cia1.checkAlarm();
  // check for CIA 1 TOD alarm interrupt
  if ((cia1.latchdc0d & 0x04) && (cia1.ciareg[0x0d] & 0x04) && (!iflag)) {
    setPCToIntVec(getMem(0xfffe) + (getMem(0xffff) << 8), false);
  }
  // CIA 1 Timer A
  cia1.checkTimerA(cycles);
  // check for CIA 1 Timer A interrupt
  if ((cia1.latchdc0d & 0x01) && (cia1.ciareg[0x0d] & 0x01) && (!iflag)) {
    setPCToIntVec(getMem(0xfffe) + (getMem(0xffff) << 8), false);
  }
  // CIA 1 Timer B
  cia1.checkTimerB(cycles);
  // check for CIA 1 Timer B interrupt
  if ((cia1.latchdc0d & 0x02) && (cia1.ciareg[0x0d] & 0x02) && (!iflag)) {
    setPCToIntVec(getMem(0xfffe) + (getMem(0xffff) << 8), false);
  }
  // check for CIA 1 SDR interrupt
  if ((cia1.latchdc0d & 0x08) && (cia1.ciareg[0x0d] & 0x08) && (!iflag)) {
    setPCToIntVec(getMem(0xfffe) + (getMem(0xffff) << 8), false);
  }
  // CIA 2 TOD alarm
  cia2.checkAlarm();
  // check for CIA 2 TOD alarm interrupt
  if ((cia2.latchdc0d & 0x04) && (cia2.ciareg[0x0d] & 0x04) && nmiAck) {
    nmiAck = false;
    setPCToIntVec(getMem(0xfffa) + (getMem(0xfffb) << 8), false);
  }
  // CIA 2 Timer A
  cia2.checkTimerA(cycles);
  // check for CIA 2 Timer A interrupt
  if ((cia2.latchdc0d & 0x01) && (cia2.ciareg[0x0d] & 0x01) && nmiAck) {
    nmiAck = false;
    setPCToIntVec(getMem(0xfffa) + (getMem(0xfffb) << 8), false);
  }
  // CIA 2 Timer B
  cia2.checkTimerB(cycles);
  // check for CIA 2 Timer B interrupt
  if ((cia2.latchdc0d & 0x02) && (cia2.ciareg[0x0d] & 0x02) && nmiAck) {
    nmiAck = false;
    setPCToIntVec(getMem(0xfffa) + (getMem(0xfffb) << 8), false);
  }
  // check for CIA 2 SDR interrupt
  if ((cia2.latchdc0d & 0x08) && (cia2.ciareg[0x0d] & 0x08) && nmiAck) {
    nmiAck = false;
    setPCToIntVec(getMem(0xfffa) + (getMem(0xfffb) << 8), false);
  }
}

static uint8_t listbox[] =
    "\x55\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43"
    "\x43\x43\x43\x43\x43\x43\x43\x49"
    "\x42  \x10\x12\x5\x13\x13 \xa\xf\x19 \x4\xf\x17\xe  \x42"
    "\x4a\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43"
    "\x43\x43\x43\x43\x43\x43\x43\x4b";

static uint8_t listboxhelp[] =
    "\x55\x40\x40\x40\x40\x40\x40\x40\x40\x40\x40\x40\x40\x40\x49"
    "\x42\x20\x20\x20\x20\x20\x0f\x06\x06\x20\x20\x20\x20\x20\x42"
    "\x42\x20\x20\x20\x20\x20\x55\x44\x49\x20\x20\x20\x20\x20\x42"
    "\x42\x0c\x0f\x01\x04\x20\x47\x51\x48\x20\x0a\x0f\x19\x20\x42"
    "\x42\x20\x20\x20\x20\x20\x4a\x46\x4b\x20\x20\x20\x20\x20\x42"
    "\x42\x20\x20\x20\x20\x0e\x05\x18\x14\x20\x20\x20\x20\x20\x42"
    "\x4a\x40\x40\x40\x40\x40\x40\x40\x40\x40\x40\x40\x40\x40\x4b";

static uint8_t ingamebox[] =
    "\x55\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x49"
    "\x42\x20\x20\x20\x20\x12\x05\x13\x05\x14\x20\x20\x20\x20\x42"
    "\x42\x20\x20\x20\x20\x20\x55\x44\x49\x20\x20\x20\x20\x20\x42"
    "\x42\x20\x27\x20\x27\x20\x47\x51\x48\x20\x0a\x0f\x19\x20\x42"
    "\x42\x20\x20\x20\x20\x20\x4a\x46\x4b\x20\x20\x20\x20\x20\x42"
    "\x42\x20\x20\x13\x05\x0e\x04\x20\x0b\x05\x19\x20\x20\x20\x42"
    "\x42\x20\x20\x20\x20\x20\x20\x20\x20\x20\x20\x20\x20\x20\x42"
    "\x42\x06\x09\x12\x05\x20\x14\x0f\x20\x05\x18\x09\x14\x20\x42"
    "\x4a\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x43\x4b";

JoystickOnlyTextKeycode C64Sys::getNextKeycode() {
  if (listInGameKeycodes.empty()) {
    return {{39, 32, 39}, C64_KEYCODE_SPACE};
  }
  JoystickOnlyTextKeycode data = listInGameKeycodes[listInGameKeycodesIdx];
  listInGameKeycodesIdx =
      (listInGameKeycodesIdx + 1) % listInGameKeycodes.size();
  return data;
}

void C64Sys::checkJoystickOnlyStatemachine(bool jOMBpressed) {
  ExtCmd cmd = ExtCmd::NOEXTCMD;
  if (joystickOnlyModeState == JoystickOnlyModeState::NONE) {
    specialjoymode = false;
    if (jOMBpressed) {
      menuInput.reset(joystick->getValue());
      specialjoymode = true;
      const char *msg = "\x10\x12\x5\x13\x13 \xa\xf\x19 \x4\xf\x17\xe  ";
      memcpy(&listbox[22], msg, 16);
      vic.drawDOIBox(listbox, 9, 1, 20, 3, 1, 0, 65535, 1);
      vic.drawDOIBox(listboxhelp, 12, 6, 15, 7, 1, 0, 5, 0);
      liststartflag = true;
      joystickOnlyModeState = JoystickOnlyModeState::CHOOSEFILE;
    }
  } else if (joystickOnlyModeState == JoystickOnlyModeState::RUN) {
    specialjoymode = false;
    if (jOMBpressed) {
      menuInput.reset(joystick->getValue());
      specialjoymode = true;
      joystickOnlyModeState = JoystickOnlyModeState::INGAME;
      vic.drawDOIBox(ingamebox, 12, 1, 15, 9, 1, 0, 65535, 1);
    }
  } else if (joystickOnlyModeState == JoystickOnlyModeState::CHOOSEFILE) {
    menuInput.update(joystick->getValue());
    if (menuInput.downPressed()) {
      if (floppy.fsinitialized) {
        std::string filename;
        bool success = false;
        bool startflag = liststartflag;
        while (true) {
          success = floppy.listnextentry(filename, startflag);
          startflag = false; // advance on subsequent iterations
          if (filename.size() > 4 &&
              filename.compare(filename.size() - 4, 4, ".prg") == 0) {
            break;
          }
          if ((!success) || filename.empty()) {
            break;
          }
        }
        if (success) {
          if (filename.empty()) {
            liststartflag = true;
          } else {
            actfilename = filename;
            floppy.rmPrgFromFilename(filename);
            liststartflag = false;
            if (filename.length() < 16) {
              filename.append(16 - filename.length(), ' ');
            }
            uint8_t filenamec[17];
            uint8_t i = 0;
            for (char c : filename) {
              if (c >= 0x60) {
                filenamec[i++] = c - 0x60;
              } else {
                filenamec[i++] = c;
              }
            }
            memcpy(&listbox[22], filenamec, 16);
            vic.drawDOIBox(listbox, 9, 1, 20, 3, 1, 0, 65535, 1);
          }
        }
      }
    } else if (menuInput.leftPressed()) {
      if (floppy.fsinitialized) {
        cpuhalted = true;
        uint16_t addr = floppy.load(actfilename, ram);
        vic.display->reconfigureSPI();
        if (addr != 0) {
          joystickOnlyModeState = JoystickOnlyModeState::RUN;
          vic.doiactive[1] = false;
          externalCmds->setVarTab(addr);
          ram[0xd3] = 0;
          ram[0x0277] = 'R';
          ram[0x0278] = 'U';
          ram[0x0279] = 'N';
          ram[0x027A] = ':';
          ram[0x027B] = 0x0d;
          ram[0x00C6] = 5;
        }
        cpuhalted = false;
      }
    } else if (menuInput.rightPressed()) {
      switch (joystickmode) {
      case 0:
      case 2:
        cmd = ExtCmd::JOYSTICKMODE1;
        break;
      case 1:
        cmd = ExtCmd::JOYSTICKMODE2;
        break;
      }
    } else if (menuInput.upPressed()) {
      PlatformManager::getInstance().log(
          LOG_INFO, TAG, "joystick only menu: power off (joy=%02x)",
          menuInput.lastValue());
      joystickOnlyModeState = JoystickOnlyModeState::NONE;
      vic.doiactive[1] = false;
      cmd = ExtCmd::POWEROFF;
    } else if (menuInput.firePressed()) {
      PlatformManager::getInstance().log(
          LOG_INFO, TAG, "joystick only menu: closed by fire (joy=%02x)",
          menuInput.lastValue());
      joystickOnlyModeState = JoystickOnlyModeState::NONE;
      vic.doiactive[1] = false;
    }
  } else if (joystickOnlyModeState == JoystickOnlyModeState::INGAME) {
    menuInput.update(joystick->getValue());
    if (menuInput.downPressed()) {
      actInGameKeycodeChosen.store(true, std::memory_order_release);
      actInGameKeycodeCnt.store(3, std::memory_order_release);
    } else if (menuInput.leftPressed()) {
      auto [text, keycode] = getNextKeycode();
      actInGameKeycode = keycode;
      auto [ch1, ch2, ch3] = text;
      ingamebox[47] = ch1;
      ingamebox[48] = ch2;
      ingamebox[49] = ch3;
      vic.drawDOIBox(ingamebox, 12, 1, 15, 9, 1, 0, 65535, 1);
    } else if (menuInput.rightPressed()) {
      switch (joystickmode) {
      case 0:
      case 2:
        cmd = ExtCmd::JOYSTICKMODE1;
        break;
      case 1:
        cmd = ExtCmd::JOYSTICKMODE2;
        break;
      }
    } else if (menuInput.upPressed()) {
      PlatformManager::getInstance().log(LOG_INFO, TAG,
                                         "joystick only menu: reset (joy=%02x)",
                                         menuInput.lastValue());
      joystickOnlyModeState = JoystickOnlyModeState::NONE;
      vic.doiactive[1] = false;
      cmd = ExtCmd::RESET;
    } else if (menuInput.firePressed()) {
      PlatformManager::getInstance().log(
          LOG_INFO, TAG, "joystick only menu: closed by fire (joy=%02x)",
          menuInput.lastValue());
      joystickOnlyModeState = JoystickOnlyModeState::RUN;
      vic.doiactive[1] = false;
    }
  }
  if (cmd != ExtCmd::NOEXTCMD) {
    ExtCmdQueue::ExternalCmd extcmd;
    extcmd.cmd = cmd;
    ExtCmdQueue::getInstance().push(extcmd);
  }
}

void C64Sys::check4extcmd() {
  // check joystick only state machine
  if (!joyonlyDeactivated) {
    bool jOMBpressed = false;
    if ((joystickOnlyModeState == JoystickOnlyModeState::NONE) ||
        (joystickOnlyModeState == JoystickOnlyModeState::RUN)) {
      menuInput.updateOpenButton(joystick->getJoyOnlyModeButton());
      jOMBpressed = menuInput.openRequested();
    }
    checkJoystickOnlyStatemachine(jOMBpressed);
  }
  // execute external command?
  uint8_t type = externalCmds->executeNextExternalCmd();
  if (type == 0) {
    return;
  }
  // send notification
  uint8_t *data;
  size_t size;
  switch (type) {
  case 1:
    data = reinterpret_cast<uint8_t *>(&(externalCmds->type1notification));
    size = sizeof(externalCmds->type1notification);
    break;
  case 4:
    data = reinterpret_cast<uint8_t *>(&(externalCmds->type4notification));
    size = sizeof(externalCmds->type4notification);
    break;
  case 5:
    data = reinterpret_cast<uint8_t *>(&(externalCmds->type5notification));
    size = sizeof(externalCmds->type5notification);
    break;
  case 6:
    data = reinterpret_cast<uint8_t *>(&(externalCmds->type6notification));
    size = sizeof(externalCmds->type6notification);
    break;
  default:
    type = 0;
  }
  if (type > 0) {
    keyboard->sendExtCmdNotification(data, size);
    PlatformManager::getInstance().log(LOG_INFO, TAG, "notification sent");
  }
}

void C64Sys::run() {
  // pc *must* be set externally!
  cpuhalted = false;
#ifdef USE_DEBUGGER
  dbg.reset();
#endif
  detectreleasekey = true;
  numofcycles = 0;
  uint8_t badlinecycles = 0;
  adjustcycles = 0;
  // One rasterline of the PAL frame budget: 1000000 / 50 / 312 = 64 us. The
  // throttle keeps a deadline that runs on for every line instead of being
  // reset at the frame start, so the slack of a cheap rasterline is not lost
  // when the next one is expensive (see the throttle below).
  const int64_t linebudgetus = 1000000 / 50 / 312;
  const int64_t maxlagus = linebudgetus * 312;
  int64_t throttleDeadline = PlatformManager::getInstance().getTimeUS();
  while (true) {
    // cpu halted?
    if (cpuhalted) {
#ifdef USE_DEBUGGER
      // The REST thread expects an answer while the CPU is paused, so poll
      // the debug channel with a short interval instead of a long sleep.
      dbg.pollEmulatorSide();
      PlatformManager::getInstance().waitMS(2);
#else
      PlatformManager::getInstance().waitMS(500);
#endif
      check4extcmd();
      continue;
    }

#ifdef USE_DEBUGGER
    // Frozen by the debugger: do not advance the rasterline either, so the
    // complete machine stands still while inspecting it.
    if (dbg.isHalted()) {
      dbg.pollEmulatorSide();
      if (dbg.isHalted()) {
        PlatformManager::getInstance().waitMS(2);
        check4extcmd();
        continue;
      }
      // Resynchronise the frame throttle after the freeze, otherwise the
      // emulator would run one frame at full speed to "catch up".
      throttleDeadline = PlatformManager::getInstance().getTimeUS();
    }
#endif

    // profiling: time the sections of the line, but only when it is enabled
    bool measure = perf.load(std::memory_order_relaxed);
    int64_t tlinestart = 0;
    if (measure) {
      tlinestart = PlatformManager::getInstance().getTimeUS();
    }

    // prepare next rasterline; the VIC tells how many cycles it steals for
    // badlines and sprite DMA, they are missing in the CPU budget below
    badlinecycles = vic.nextRasterline();

    // calculate number of cycles to execute
    numofcycles = 0;
    int8_t numofcyclestoexe = 63 - badlinecycles - adjustcycles;
    if (numofcyclestoexe < 0) {
      numofcyclestoexe = 0;
    }

    // execute CPU cycles and check CIA timers
    while (numofcycles < numofcyclestoexe / 2) {
      if (cpuhalted) {
        break;
      }
#ifdef USE_DEBUGGER
      if (!dbg.beforeInstruction(pc)) {
        break;
      }
#endif
      execute(getMem(pc++));
      // check interrupt request (VIC or CIA) nach jedem Befehl
      if ((vic.vicreg[0x19] & 0x81) && (vic.vicreg[0x1a] & 1) && (!iflag)) {
        setPCToIntVec(getMem(0xfffe) + (getMem(0xffff) << 8), false);
      }
    }
    checkciatimers(31);

    int64_t tvicstart = 0;
    if (measure) {
      tvicstart = PlatformManager::getInstance().getTimeUS();
    }
    // draw rasterline
#if !defined(LINUX_TEXTTERM)
    vic.drawRasterline();
#endif
    int64_t tvicend = 0;
    if (measure) {
      tvicend = PlatformManager::getInstance().getTimeUS();
    }

    // execute CPU cycles and check CIA timers
    while (numofcycles < numofcyclestoexe) {
      if (cpuhalted) {
        break;
      }
#ifdef USE_DEBUGGER
      if (!dbg.beforeInstruction(pc)) {
        break;
      }
#endif
      execute(getMem(pc++));
      // check interrupt request (VIC or CIA) nach jedem Befehl
      if ((vic.vicreg[0x19] & 0x81) && (vic.vicreg[0x1a] & 1) && (!iflag)) {
        setPCToIntVec(getMem(0xfffe) + (getMem(0xffff) << 8), false);
      }
    }
    checkciatimers(32);
    // Carry the cycles an instruction overran this rasterline into the next
    // one. A rasterline is 63 CPU cycles in total; dropping the overrun would
    // shorten the effective line (e.g. to 66 cycles for a 11 cycle wait loop)
    // and keep the CPU phase locked to the raster counter, which lets a
    // "wait for $d012 to change" loop spin forever.
    int cycleOverrun = (int)numofcycles - (int)numofcyclestoexe;
    adjustcycles = (cycleOverrun > 0) ? (uint8_t)cycleOverrun : 0;

    // sprite collision interrupt?
    if ((vic.vicreg[0x19] & 0x86) && (vic.vicreg[0x1a] & 6) && (!iflag)) {
      setPCToIntVec(getMem(0xfffe) + (getMem(0xffff) << 8), false);
    }

    // restore key pressed?
    if (restorenmi && nmiAck) {
      nmiAck = false;
      restorenmi = false;
      setPCToIntVec(getMem(0xfffa) + (getMem(0xfffb) << 8), false);
    }

    // fill audio buffer
    int64_t tsidstart = 0;
    if (measure) {
      tsidstart = PlatformManager::getInstance().getTimeUS();
    }
    sid.fillBuffer(vic.rasterline);
    if (measure) {
      int64_t tsidend = PlatformManager::getInstance().getTimeUS();
      usecforvicpersecond.fetch_add((uint32_t)(tvicend - tvicstart),
                                    std::memory_order_release);
      usecforsidpersecond.fetch_add((uint32_t)(tsidend - tsidstart),
                                    std::memory_order_release);
      usecforcpupersecond.fetch_add((uint32_t)(tvicstart - tlinestart) +
                                        (uint32_t)(tsidstart - tvicend),
                                    std::memory_order_release);
    }

    // "throttle": wait only while the emulation is ahead of its schedule. The
    // deadline runs on instead of being reset at the frame start, so the slack
    // of a cheap rasterline (blanking) can be spent on an expensive one
    // (character data and sprites). On the CYD the frame needs more than the
    // 20 ms budget, and the old per frame reset wasted the slack of the cheap
    // lines: it waited ~1.4 ms per frame and then overran anyway.
    numofcyclespersecond.fetch_add(numofcycles, std::memory_order_release);
    int64_t now = PlatformManager::getInstance().getTimeUS();
    throttleDeadline += linebudgetus;
    if (throttleDeadline < now - maxlagus) {
      // more than one frame behind: drop the debt instead of running a burst
      // of full speed lines to catch up (e.g. after a slow patch)
      throttleDeadline = now - maxlagus;
    }
    if (throttleDeadline > now) {
      int64_t us = throttleDeadline - now;
      numofburnedcyclespersecond.fetch_add(us, std::memory_order_release);
      PlatformManager::getInstance().waitUS(us);
    }

    // get start time of frame, play audio
    if (vic.rasterline == 311) {
      sid.playAudio();
      // check for "external commands" once per frame
      check4extcmd();
    }
  }
}

#ifdef USE_DEBUGGER
// Reads a CIA register without the side effects of getCommonCIAReg(): the
// interrupt latch is not acknowledged and reading the TOD registers does not
// freeze the clock.
static uint8_t peekCiaReg(const CIA &cia, uint8_t idx) {
  switch (idx) {
  case 0x04:
    return cia.timerA & 0xff;
  case 0x05:
    return (cia.timerA >> 8) & 0xff;
  case 0x06:
    return cia.timerB & 0xff;
  case 0x07:
    return (cia.timerB >> 8) & 0xff;
  case 0x0d:
    return cia.latchdc0d;
  case 0x0e:
  case 0x0f:
    return cia.ciareg[idx] & ~0x10;
  default:
    return cia.ciareg[idx];
  }
}

uint8_t C64Sys::getBankingMask() const {
  uint8_t mask = 0;
  if (bankARAM) {
    mask |= 0x01;
  }
  if (bankDRAM) {
    mask |= 0x02;
  }
  if (bankERAM) {
    mask |= 0x04;
  }
  if (bankDIO) {
    mask |= 0x08;
  }
  return mask;
}

uint8_t C64Sys::peekMem(uint16_t addr) {
  // Reading memory through the debugger must never trigger a watchpoint.
  Debugger::Suppress suppress(dbg);
  if (bankDIO && (addr >= 0xd000) && (addr <= 0xdfff)) {
    // ** VIC ** (no read-clear, no rasterline latch update)
    if (addr <= 0xd3ff) {
      uint8_t vicidx = (addr - 0xd000) % 0x40;
      if (vicidx == 0x11) {
        uint8_t raster8 = (vic.rasterline >= 256) ? 0x80 : 0;
        return (vic.vicreg[0x11] & 0x7f) | raster8;
      }
      return vic.vicreg[vicidx];
    }
    // ** SID ** (register 0x1b/0x1c return a value only on a real chip)
    if (addr <= 0xd7ff) {
      uint8_t sididx = (addr - 0xd400) % 0x20;
      if ((sididx == 0x1b) || (sididx == 0x1c)) {
        return 0;
      }
      return sid.sidreg[sididx];
    }
    // ** Colorram **
    if (addr <= 0xdbff) {
      return vic.colormap[addr - 0xd800];
    }
    // ** CIA 1 **
    if (addr <= 0xdcff) {
      return peekCiaReg(cia1, (addr - 0xdc00) % 0x10);
    }
    // ** CIA 2 **
    return peekCiaReg(cia2, (addr - 0xdd00) % 0x10);
  }
  if (addr == 0x0000) {
    return portDdr;
  }
  if (addr == 0x0001) {
    return portPins();
  }
  // RAM and ROM banks do not have side effects.
  return getMem(addr);
}
#endif

void C64Sys::initMemAndRegs() {
  PlatformManager::getInstance().log(LOG_INFO, TAG, "initMemAndRegs");
  setMem(0, 0x2f);
  setMem(1, 0x37);
  setMem(0x8004, 0);
  sp = 0xFF;
  iflag = true;
  dflag = false;
  bflag = false;
  nmiAck = true;
  restorenmi = false;
  uint16_t addr = 0xfffc - 0xe000;
  pc = kernalrom[addr] + (kernalrom[addr + 1] << 8);
  menuInput.reset(0xff);
  joystickOnlyModeState = JoystickOnlyModeState::NONE;
  specialjoymode = false;
  listInGameKeycodesIdx = 1;
  ingamebox[47] = 39;
  ingamebox[48] = 32;
  ingamebox[49] = 39;
  actInGameKeycode = C64_KEYCODE_SPACE;
  actInGameKeycodeChosen.store(false, std::memory_order_release);
}

void C64Sys::init(uint8_t *ram) {
  PlatformManager::getInstance().log(LOG_INFO, TAG, "init");
  this->ram = ram;
  // The display comes first: on the CYD it shares the SPI pins with the SD
  // card and takes them with it when it is set up, so the file system has to
  // be brought up afterwards.
  charrom = RomSet::get().charset();
  try {
    vic.init(ram, charrom);
  } catch (const std::bad_alloc &e) {
    PlatformManager::getInstance().log(LOG_INFO, TAG, "error in vic.init(): %s",
                                       e.what());
  }
  sid.init();
  // the floppy sets the file system up, which the ROMs are read from
  floppy.init(8);
  RomSet::get().load(*floppy.sysfile);
  basicrom = RomSet::get().basic();
  kernalrom = RomSet::get().kernal();
  charrom = RomSet::get().charset();
  vic.setCharset(charrom);
#ifdef USE_DEBUGGER
  dbg.attach(this);
#endif
  this->externalCmds = new ExternalCmds();
  this->hooks = new Hooks();
  joystickmode = 0;
  kbjoystickmode = 0;
  deactivateTemp = false;
  joyonlyDeactivated = false;
  numofcycles = 0;
  numofcyclespersecond.store(0, std::memory_order_release);
  numofburnedcyclespersecond.store(0, std::memory_order_release);
  usecforcpupersecond.store(0, std::memory_order_release);
  usecforvicpersecond.store(0, std::memory_order_release);
  usecforsidpersecond.store(0, std::memory_order_release);
  perf.store(false, std::memory_order_release);
  batteryVoltage.store(0, std::memory_order_release);
  poweroff.store(false, std::memory_order_release);
  FileConfig::loadConfig(*floppy.sysfile, std::string(Config::PATH) +
                                              std::string(Config::CONFIGFILE));
  // apply file config
  int configVolume = FileConfig::getVolume();
  if (configVolume >= 0) {
    // config volume is in the range 0..99, emu volume in the range 0..255
    sid.setEmuVolume(static_cast<uint8_t>((configVolume * 255 + 49) / 99));
  }
  perf.store(FileConfig::getShowPerf(), std::memory_order_release);
  joyonlyDeactivated = FileConfig::getDeactivateJoyonly();
  joystick = Joystick::create();
  joystick->init();
  uint8_t configJoyport = static_cast<uint8_t>(FileConfig::getJoyPort());
  if ((configJoyport == 1) || (configJoyport == 2)) {
    ExtCmdQueue::ExternalCmd extCmd{};
    extCmd.cmd =
        (configJoyport == 1) ? ExtCmd::JOYSTICKMODE1 : ExtCmd::JOYSTICKMODE2;
    ExtCmdQueue::getInstance().push(extCmd);
  }
  initMemAndRegs();
  externalCmds->init(ram, this);
  hooks->init(ram, this);
  hooks->setActive(RomSet::get().floppyHooksUsable());
  vic.display->reconfigureSPI();
  std::vector<JoystickOnlyTextKeycode> listAdditionalInGameKeycodes =
      FileConfig::getJoystickOnlyKeycodes();
  listInGameKeycodes.insert(listInGameKeycodes.end(),
                            listAdditionalInGameKeycodes.begin(),
                            listAdditionalInGameKeycodes.end());
  std::string attachD64 = FileConfig::getAttachD64();
  if (!attachD64.empty() && floppy.fsinitialized) {
    // extcmd appends ".d64" itself
    const std::string suffix = ".d64";
    if ((attachD64.size() > suffix.size()) &&
        (attachD64.compare(attachD64.size() - suffix.size(), suffix.size(),
                           suffix) == 0)) {
      attachD64.erase(attachD64.size() - suffix.size());
    }
    if (attachD64.size() < sizeof(ExtCmdQueue::ExternalCmd::param) - 2) {
      PlatformManager::getInstance().log(LOG_INFO, TAG, "attach d64 file %s",
                                         attachD64.c_str());
      ExtCmdQueue::ExternalCmd extCmd{};
      extCmd.cmd = ExtCmd::ATTACHD64;
      memcpy(&extCmd.param[2], attachD64.c_str(), attachD64.size() + 1);
      ExtCmdQueue::getInstance().push(extCmd);
    } else {
      PlatformManager::getInstance().log(LOG_INFO, TAG,
                                         "attachD64 name too long");
    }
  }
  std::string autostartGame = FileConfig::getAutostartGame();
  if (!autostartGame.empty() && floppy.fsinitialized) {
    PlatformManager::getInstance().log(LOG_INFO, TAG,
                                       "load and start autostart program %s",
                                       autostartGame.c_str());
    ExtCmdQueue::ExternalCmd extCmd;
    extCmd.cmd = ExtCmd::WAIT;
    extCmd.param[0] = 150;
    ExtCmdQueue::getInstance().push(extCmd);
    extCmd.cmd = ExtCmd::AUTOSTART;
    size_t copied = autostartGame.copy((char *)&extCmd.param[2], 16);
    extCmd.param[2 + copied] = '\0';
    ExtCmdQueue::getInstance().push(extCmd);
  }
  keyboard = Keyboard::create();
  keyboard->init();
}

void C64Sys::exeSubroutine(uint16_t regpc) {
  uint8_t tsp = sp;
  pc = regpc;
  uint32_t cnt = 0;
  while (true) {
    if (cnt++ >= MAX_EXE_SUBROUTINE_ITERATIONS) {
      PlatformManager::getInstance().log(
          LOG_WARN, TAG,
          "exeSubroutine iteration limit reached, "
          "aborting (pc = %x, sp = %x)",
          pc, sp);
      break;
    }
    uint8_t nextopc = getMem(pc++);
    execute(nextopc);
    if ((sp == tsp) && (nextopc == 0x60)) { // rts
      break;
    }
  }
}

void C64Sys::exeSubroutine(uint16_t addr, uint8_t rega, uint8_t regx,
                           uint8_t regy) {
  bool tcflag = cflag;
  bool tzflag = zflag;
  bool tdflag = dflag;
  bool tbflag = bflag;
  bool tvflag = vflag;
  bool tnflag = nflag;
  bool tiflag = iflag;
  uint8_t ta = a;
  uint8_t tx = x;
  uint8_t ty = y;
  uint8_t tsp = sp;
  uint8_t tsr = sr;
  uint16_t tpc = pc;
  dflag = false;
  bflag = false;
  a = rega;
  x = regx;
  y = regy;
  ram[0x033c] = 0x20; // jsr
  ram[0x033d] = addr & 0xff;
  ram[0x033e] = addr >> 8;
  pc = 0x033c;
  uint32_t cnt = 0;
  while (true) {
    if (cnt++ >= MAX_EXE_SUBROUTINE_ITERATIONS) {
      PlatformManager::getInstance().log(
          LOG_WARN, TAG,
          "exeSubroutine iteration limit reached, "
          "aborting (pc = %x, sp = %x)",
          pc, sp);
      break;
    }
    uint8_t nextopc = getMem(pc++);
    execute(nextopc);
    if ((sp == tsp) && (nextopc == 0x60)) { // rts
      break;
    }
  }
  cflag = tcflag;
  zflag = tzflag;
  dflag = tdflag;
  bflag = tbflag;
  vflag = tvflag;
  nflag = tnflag;
  iflag = tiflag;
  a = ta;
  x = tx;
  y = ty;
  sp = tsp;
  sr = tsr;
  pc = tpc;
}

void C64Sys::scanKeyboard() {
  keyboard->scanKeyboard();
  if (actInGameKeycodeChosen.load(std::memory_order_acquire)) {
    uint8_t prev = actInGameKeycodeCnt.fetch_sub(1, std::memory_order_acq_rel);
    if (prev <= 1) {
      actInGameKeycodeChosen.store(false, std::memory_order_release);
    }
  }
}
