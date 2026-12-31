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
#ifndef C64SYS_H
#define C64SYS_H

#include "CIA.h"
#include "CPU6502.h"
#include "Floppy.h"
#include "Hooks.h"
#include "JoystickOnlyTextKeycode.h"
#include "SID.h"
#include "Snapshot.h"
#include "VIC.h"
#include "debug/Debugger.h"
#include "joystick/JoystickDriver.h"
#include "joystick/JoystickMenuInput.h"
#include "keyboard/C64Keycodes.h"
#include "keyboard/CodeTripleDef.h"
#include "keyboard/KeyboardDriver.h"
#include <atomic>
#include <cstdint>

class ExternalCmds; // forward declaration

enum class JoystickOnlyModeState { NONE, CHOOSEFILE, RUN, INGAME };

class C64Sys : public CPU6502 {
private:
  uint8_t *ram;
  // the ROMs the machine runs with, from RomSet: either the images the user
  // provided or the free replacement
  const uint8_t *basicrom;
  const uint8_t *kernalrom;
  const uint8_t *charrom;
  JoystickDriver *joystick;

  bool bankARAM;
  bool bankDRAM;
  bool bankERAM;
  bool bankDIO;
  // The 6510 port at $00/$01. The latch keeps every bit as it was written,
  // $00 decides which of them reach the pins; the input bits are left high by
  // the board. That is why writing $01 before $00 gives a different bank than
  // the other way round, and why loaders use it to see the RAM under the ROMs
  // with the I/O area still visible.
  uint8_t register1 = 0x37;
  uint8_t portDdr = 0x2f;

  uint8_t portPins() const {
    return static_cast<uint8_t>((register1 & portDdr) | ~portDdr);
  }

  bool nmiAck;

  JoystickMenuInput menuInput;
  bool specialjoymode;
  bool liststartflag;
  std::string actfilename;
  std::vector<JoystickOnlyTextKeycode> listInGameKeycodes = {
      {{39, 32, 39}, C64_KEYCODE_SPACE}, {{39, 49, 39}, C64_KEYCODE_1},
      {{39, 50, 39}, C64_KEYCODE_2},     {{39, 25, 39}, C64_KEYCODE_Y},
      {{39, 14, 39}, C64_KEYCODE_N},     {{32, 6, 49}, C64_KEYCODE_F1},
      {{32, 6, 51}, C64_KEYCODE_F3}};
  uint8_t listInGameKeycodesIdx;

  uint8_t getDC01(uint8_t dc00, bool xchgports);
  inline void decodeRegister1(uint8_t val) __attribute__((always_inline));
  inline void checkciatimers(uint8_t cycles) __attribute__((always_inline));
  JoystickOnlyTextKeycode getNextKeycode();
  void checkJoystickOnlyStatemachine(bool jOMBpressed);
  void check4extcmd();

public:
  VIC vic;
  CIA cia1;
  CIA cia2;
  SID sid;
  Floppy floppy;
  ExternalCmds *externalCmds;
  Hooks *hooks;
  KeyboardDriver *keyboard;
  Snapshot snapshot;

#ifdef USE_DEBUGGER
  // Instruction trace, single step, breakpoints and the REST bridge.
  Debugger dbg;
#endif

  C64Sys() : cia1(true), cia2(false) {}

  uint8_t getA();
  void setA(uint8_t ap);
  uint8_t getX();
  void setX(uint8_t xp);
  uint8_t getY();
  void setY(uint8_t yp);
  uint8_t getSP();
  void setSP(uint8_t spval);
  uint8_t getSR();
  void setSR(uint8_t srval);
  uint16_t getPC();
  uint8_t *getRamPtr();

  std::atomic<uint32_t> numofcyclespersecond;
  std::atomic<uint32_t> numofburnedcyclespersecond;
  // microseconds the rasterline loop spends in its sections, only accumulated
  // while perf is enabled (the measurement itself costs a few percent)
  std::atomic<uint32_t> usecforcpupersecond;
  std::atomic<uint32_t> usecforvicpersecond;
  std::atomic<uint32_t> usecforsidpersecond;
  std::atomic<bool> perf;
  std::atomic<uint16_t> batteryVoltage;
  std::atomic<bool> poweroff;
  std::atomic<uint8_t> restJoyValue{0xff};

  CodeTripleS actInGameKeycode;
  std::atomic<bool> actInGameKeycodeChosen;
  std::atomic<int> actInGameKeycodeCnt;

  // set by class ExternalCmds
  uint8_t joystickmode;
  uint8_t kbjoystickmode;
  bool deactivateTemp;
  bool joyonlyDeactivated;
  bool detectreleasekey;
  JoystickOnlyModeState joystickOnlyModeState;

  bool restorenmi;

  // Cycles an instruction overran the rasterline budget by; they are missing
  // in the next line. Part of a snapshot so a state restored in the middle of
  // a line continues with the same timing (like numofcycles, which counts the
  // cycles used in the current line).
  uint8_t adjustcycles = 0;

  uint8_t getMem(uint16_t addr) override;
  void setMem(uint16_t addr, uint8_t val) override;

#ifdef USE_DEBUGGER
  /**
   * @brief Executes exactly one instruction at the current pc.
   *
   * Used by the host side tests to drive the machine one instruction at a
   * time; the emulation loop in run() does the same inline.
   */
  void executeInstruction() { execute(getMem(pc++)); }

  /**
   * @brief Side-effect free memory read for analysis purposes.
   *
   * Unlike getMem() this does not clear the VIC collision registers
   * ($d01e/$d01f), does not acknowledge CIA interrupts when reading $dc0d and
   * returns no random value for $d41b, so inspecting memory through the REST
   * API cannot change emulator state.
   */
  uint8_t peekMem(uint16_t addr);

  /** Bit 0: RAM visible at $a000, 1: $d000, 2: $e000, 3: I/O visible. */
  uint8_t getBankingMask() const;
  uint8_t getRegister1() const { return register1; }
  /** What $01 reads and what the PLA sees: the latch filtered by $00. */
  uint8_t getPortPins() const { return portPins(); }
  uint8_t getPortDdr() const { return portDdr; }
  const char *getOpcodeName(uint8_t opcode) const { return cmdName[opcode]; }
#endif
  void cmd6502brk() override;
  void cmd6502halt() override;
  void run() override;

  void initMemAndRegs();
  void init(uint8_t *ram);
  void setPC(uint16_t pc);
  void exeSubroutine(uint16_t addr, uint8_t rega, uint8_t regx, uint8_t regy);
  void exeSubroutine(uint16_t regpc);
  void scanKeyboard();

private:
  static const uint32_t MAX_EXE_SUBROUTINE_ITERATIONS = 1000000;
};

#endif // C64SYS_H
