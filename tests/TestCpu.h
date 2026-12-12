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
#ifndef TESTCPU_H
#define TESTCPU_H

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "CPU6502.h"

// A bare 6502 with 64 KB of RAM and nothing else attached.
//
// CPU6502 is abstract: run(), getMem() and setMem() are pure virtual because a
// real machine adds ROM, IO and banking on top of the core. For a host side
// unit test none of that is wanted, so this subclass implements the three
// methods against a flat memory array and additionally exposes the protected
// registers and the instruction dispatcher, which lets a test set up a single
// instruction, run it and inspect what it left behind.
class TestCpu : public CPU6502 {
public:
  uint8_t mem[65536];

  TestCpu() {
    memset(mem, 0, sizeof(mem));
    lastCycles = 0;
  }

  // --- CPU6502 interface --------------------------------------------------
  // Nothing to do: a test drives the CPU one instruction at a time via step().
  void run() override {}

  uint8_t getMem(uint16_t addr) override { return mem[addr]; }

  void setMem(uint16_t addr, uint8_t val) override { mem[addr] = val; }

  // --- setup --------------------------------------------------------------
  // Puts the CPU into the same defined state Klaus Dormann's functional test
  // suite expects: stack pointer at $fd, all registers and flags cleared,
  // interrupts disabled.
  void begin(uint16_t addr) {
    pc = addr;
    sp = 0xfd;
    a = x = y = 0;
    sr = 0x20;
    cflag = zflag = dflag = bflag = vflag = nflag = false;
    iflag = true;
    cpuhalted = false;
    numofcycles = 0;
    lastCycles = 0;
  }

  // --- execution ----------------------------------------------------------
  // Executes exactly one instruction and returns the address it was fetched
  // from. A self-jump (pc == return value) is how the functional suite signals
  // both success and failure, so the caller can trap on it.
  uint16_t step() {
    numofcycles = 0;
    uint16_t at = pc;
    execute(getMem(pc++));
    lastCycles = numofcycles;
    return at;
  }

  // Cycles charged for the instruction executed by the last step(). Kept
  // separate from step()'s return value so that the functional test reads
  // naturally and a later cycle test can be added without changing this API.
  uint8_t cyclesOfLastStep() const { return lastCycles; }

  bool isHalted() const { return cpuhalted; }

  // --- register accessors -------------------------------------------------
  uint16_t currentPc() const { return pc; }
  void setPc(uint16_t v) { pc = v; }

  uint8_t getSp() const { return sp; }
  void setSp(uint8_t v) { sp = v; }

  uint8_t getA() const { return a; }
  void setA(uint8_t v) { a = v; }

  uint8_t getX() const { return x; }
  void setX(uint8_t v) { x = v; }

  uint8_t getY() const { return y; }
  void setY(uint8_t v) { y = v; }

  bool getC() const { return cflag; }
  void setC(bool v) { cflag = v; }

  bool getZ() const { return zflag; }
  void setZ(bool v) { zflag = v; }

  bool getI() const { return iflag; }
  void setI(bool v) { iflag = v; }

  bool getD() const { return dflag; }
  void setD(bool v) { dflag = v; }

  bool getB() const { return bflag; }
  void setB(bool v) { bflag = v; }

  bool getV() const { return vflag; }
  void setV(bool v) { vflag = v; }

  bool getN() const { return nflag; }
  void setN(bool v) { nflag = v; }

  // Enters an interrupt (or a BRK) the same way the core does internally.
  void enterInterrupt(uint16_t vec, bool fromBrk) {
    setPCToIntVec(vec, fromBrk);
  }

  // Combined status register. srfromflags()/flagsfromsr() are private in
  // CPU6502, so the two helpers are spelled out here. Bit 5 is always set,
  // bit 4 (the break flag) is reported as stored.
  uint8_t getP() const {
    return (cflag ? 0x01 : 0) | (zflag ? 0x02 : 0) | (iflag ? 0x04 : 0) |
           (dflag ? 0x08 : 0) | (bflag ? 0x10 : 0) | (vflag ? 0x40 : 0) |
           (nflag ? 0x80 : 0);
  }

  void setP(uint8_t p) {
    cflag = (p & 0x01) != 0;
    zflag = (p & 0x02) != 0;
    iflag = (p & 0x04) != 0;
    dflag = (p & 0x08) != 0;
    bflag = (p & 0x10) != 0;
    vflag = (p & 0x40) != 0;
    nflag = (p & 0x80) != 0;
  }

  // Mnemonic as the core names it, for readable test output.
  const char *nameOf(uint8_t opcode) const { return cmdName[opcode]; }

private:
  uint8_t lastCycles;
};

#endif // TESTCPU_H
