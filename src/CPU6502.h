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
#ifndef CPU6502_H
#define CPU6502_H

// USE_DEBUGGER is defined in Config.h, but Config.h requires a platform macro
// (#error otherwise). A standalone user of the CPU core - like the host side
// tests - has none, so include it only when a platform is known; without one
// all debug hooks simply stay off.
#if defined(PLATFORM_LINUX) || defined(_WIN32) || defined(ESP_PLATFORM)
#include "Config.h"
#endif

#include <cstdint>

// The interpreter is the hottest code of the emulation, and it is big: about
// 38 KB, which competes with the rasteriser, the SID and the rest for the
// 32 KB instruction cache of the ESP32, so it ends up running from flash. The
// CYD has ~54 KB of IRAM left, so there the whole interpreter is placed in
// IRAM: no instruction fetch stalls at all. Both CPUs (C64Sys and Floppy)
// share these functions, so nothing is duplicated. On the desktop IRAM_ATTR
// does not exist and the macro is empty.
#if defined(ESP_PLATFORM)
#include <esp_attr.h>
#define CPU6502_RAM IRAM_ATTR
#else
#define CPU6502_RAM
#endif

class CPU6502 {
private:
  uint8_t zl;
  uint8_t zh;
  uint16_t z;

  inline void modeZeropage() __attribute__((always_inline));
  inline void modeZeropageX() __attribute__((always_inline));
  inline void modeZeropageY() __attribute__((always_inline));
  inline void modeAbsolute() __attribute__((always_inline));
  inline void modeAbsoluteX() __attribute__((always_inline));
  inline void modeAbsoluteY() __attribute__((always_inline));
  inline void modeIndirectX() __attribute__((always_inline));
  inline void modeIndirectY() __attribute__((always_inline));
  inline void setNZ(uint8_t r) __attribute__((always_inline));
  inline void atestandsetNZ() __attribute__((always_inline));
  inline void xtestandsetNZ() __attribute__((always_inline));
  inline void ytestandsetNZ() __attribute__((always_inline));
  inline void branchbase(bool flag) __attribute__((always_inline));
  inline void adcbase(uint8_t r) __attribute__((always_inline));
  inline void sbcbase(uint8_t r) __attribute__((always_inline));
  inline void incbase() __attribute__((always_inline));
  inline void decbase() __attribute__((always_inline));
  inline void cmpbase(uint8_t r1, uint8_t r2) __attribute__((always_inline));
  inline uint8_t aslbase0(uint8_t r) __attribute__((always_inline));
  inline void aslbase() __attribute__((always_inline));
  inline uint8_t lsrbase0(uint8_t r) __attribute__((always_inline));
  inline void lsrbase() __attribute__((always_inline));
  inline uint8_t rolbase0(uint8_t r) __attribute__((always_inline));
  inline void rolbase() __attribute__((always_inline));
  inline uint8_t rorbase0(uint8_t r) __attribute__((always_inline));
  inline void rorbase() __attribute__((always_inline));
  inline void bitBase() __attribute__((always_inline));
  inline void srfromflags();
  inline void flagsfromsr();
  inline void pushtostack(uint8_t r);
  inline uint8_t pullfromstack();
  void CPU6502_RAM cmd6502oraIndirectX();
  void CPU6502_RAM cmd6502oraZeropage();
  void CPU6502_RAM cmd6502aslZeropage();
  inline void php();
  void CPU6502_RAM cmd6502php();
  void CPU6502_RAM cmd6502oraImmediate();
  void CPU6502_RAM cmd6502aslA();
  void CPU6502_RAM cmd6502oraAbsolute();
  void CPU6502_RAM cmd6502aslAbsolute();
  void CPU6502_RAM cmd6502shell();
  void CPU6502_RAM cmd6502bpl();
  void CPU6502_RAM cmd6502oraIndirectY();
  void CPU6502_RAM cmd6502oraZeropageX();
  void CPU6502_RAM cmd6502aslZeropageX();
  void CPU6502_RAM cmd6502clc();
  void CPU6502_RAM cmd6502oraAbsoluteY();
  void CPU6502_RAM cmd6502oraAbsoluteX();
  void CPU6502_RAM cmd6502aslAbsoluteX();
  void CPU6502_RAM cmd6502jsr();
  void CPU6502_RAM cmd6502andIndirectX();
  void CPU6502_RAM cmd6502bitZeropage();
  void CPU6502_RAM cmd6502andZeropage();
  void CPU6502_RAM cmd6502rolZeropage();
  inline void plp();
  void CPU6502_RAM cmd6502plp();
  void CPU6502_RAM cmd6502andImmediate();
  void CPU6502_RAM cmd6502rolA();
  void CPU6502_RAM cmd6502bitAbsolute();
  void CPU6502_RAM cmd6502andAbsolute();
  void CPU6502_RAM cmd6502rolAbsolute();
  void CPU6502_RAM cmd6502bmi();
  void CPU6502_RAM cmd6502andIndirectY();
  void CPU6502_RAM cmd6502andZeropageX();
  void CPU6502_RAM cmd6502rolZeropageX();
  void CPU6502_RAM cmd6502sec();
  void CPU6502_RAM cmd6502andAbsoluteY();
  void CPU6502_RAM cmd6502andAbsoluteX();
  void CPU6502_RAM cmd6502rolAbsoluteX();
  void CPU6502_RAM cmd6502rti();
  void CPU6502_RAM cmd6502eorIndirectX();
  void CPU6502_RAM cmd6502eorZeropage();
  void CPU6502_RAM cmd6502lsrZeropage();
  void CPU6502_RAM cmd6502pha();
  void CPU6502_RAM cmd6502eorImmediate();
  void CPU6502_RAM cmd6502lsrA();
  void CPU6502_RAM cmd6502jmpAbsolute();
  void CPU6502_RAM cmd6502eorAbsolute();
  void CPU6502_RAM cmd6502lsrAbsolute();
  void CPU6502_RAM cmd6502bvc();
  void CPU6502_RAM cmd6502eorIndirectY();
  void CPU6502_RAM cmd6502eorZeropageX();
  void CPU6502_RAM cmd6502lsrZeropageX();
  void CPU6502_RAM cmd6502cli();
  void CPU6502_RAM cmd6502eorAbsoluteY();
  void CPU6502_RAM cmd6502eorAbsoluteX();
  void CPU6502_RAM cmd6502lsrAbsoluteX();
  void CPU6502_RAM cmd6502adcIndirectX();
  void CPU6502_RAM cmd6502adcZeropage();
  void CPU6502_RAM cmd6502rorZeropage();
  void CPU6502_RAM cmd6502pla();
  void CPU6502_RAM cmd6502adcImmediate();
  void CPU6502_RAM cmd6502rorA();
  void CPU6502_RAM cmd6502jmpIndirect();
  void CPU6502_RAM cmd6502adcAbsolute();
  void CPU6502_RAM cmd6502rorAbsolute();
  void CPU6502_RAM cmd6502bvs();
  void CPU6502_RAM cmd6502adcIndirectY();
  void CPU6502_RAM cmd6502adcZeropageX();
  void CPU6502_RAM cmd6502rorZeropageX();
  void CPU6502_RAM cmd6502sei();
  void CPU6502_RAM cmd6502adcAbsoluteY();
  void CPU6502_RAM cmd6502adcAbsoluteX();
  void CPU6502_RAM cmd6502rorAbsoluteX();
  void CPU6502_RAM cmd6502staIndirectX();
  void CPU6502_RAM cmd6502styZeropage();
  void CPU6502_RAM cmd6502staZeropage();
  void CPU6502_RAM cmd6502stxZeropage();
  void CPU6502_RAM cmd6502dey();
  void CPU6502_RAM cmd6502txa();
  void CPU6502_RAM cmd6502styAbsolute();
  void CPU6502_RAM cmd6502staAbsolute();
  void CPU6502_RAM cmd6502stxAbsolute();
  void CPU6502_RAM cmd6502bcc();
  void CPU6502_RAM cmd6502staIndirectY();
  void CPU6502_RAM cmd6502styZeropageX();
  void CPU6502_RAM cmd6502staZeropageX();
  void CPU6502_RAM cmd6502stxZeropageY();
  void CPU6502_RAM cmd6502tya();
  void CPU6502_RAM cmd6502staAbsoluteY();
  void CPU6502_RAM cmd6502txs();
  void CPU6502_RAM cmd6502staAbsoluteX();
  void CPU6502_RAM cmd6502ldyImmediate();
  void CPU6502_RAM cmd6502ldaIndirectX();
  void CPU6502_RAM cmd6502ldxImmediate();
  void CPU6502_RAM cmd6502ldyZeropage();
  void CPU6502_RAM cmd6502ldaZeropage();
  void CPU6502_RAM cmd6502ldxZeropage();
  void CPU6502_RAM cmd6502tay();
  void CPU6502_RAM cmd6502ldaImmediate();
  void CPU6502_RAM cmd6502tax();
  void CPU6502_RAM cmd6502ldyAbsolute();
  void CPU6502_RAM cmd6502ldaAbsolute();
  void CPU6502_RAM cmd6502ldxAbsolute();
  void CPU6502_RAM cmd6502bcs();
  void CPU6502_RAM cmd6502ldaIndirectY();
  void CPU6502_RAM cmd6502ldyZeropageX();
  void CPU6502_RAM cmd6502ldaZeropageX();
  void CPU6502_RAM cmd6502ldxZeropageY();
  void CPU6502_RAM cmd6502clv();
  void CPU6502_RAM cmd6502ldaAbsoluteY();
  void CPU6502_RAM cmd6502tsx();
  void CPU6502_RAM cmd6502ldyAbsoluteX();
  void CPU6502_RAM cmd6502ldaAbsoluteX();
  void CPU6502_RAM cmd6502ldxAbsoluteY();
  void CPU6502_RAM cmd6502cpyImmediate();
  void CPU6502_RAM cmd6502cmpIndirectX();
  void CPU6502_RAM cmd6502cpyZeropage();
  void CPU6502_RAM cmd6502cmpZeropage();
  void CPU6502_RAM cmd6502decZeropage();
  void CPU6502_RAM cmd6502iny();
  void CPU6502_RAM cmd6502cmpImmediate();
  void CPU6502_RAM cmd6502dex();
  void CPU6502_RAM cmd6502cpyAbsolute();
  void CPU6502_RAM cmd6502cmpAbsolute();
  void CPU6502_RAM cmd6502decAbsolute();
  void CPU6502_RAM cmd6502bne();
  void CPU6502_RAM cmd6502cmpIndirectY();
  void CPU6502_RAM cmd6502cmpZeropageX();
  void CPU6502_RAM cmd6502decZeropageX();
  void CPU6502_RAM cmd6502cld();
  void CPU6502_RAM cmd6502cmpAbsoluteY();
  void CPU6502_RAM cmd6502cmpAbsoluteX();
  void CPU6502_RAM cmd6502decAbsoluteX();
  void CPU6502_RAM cmd6502cpxImmediate();
  void CPU6502_RAM cmd6502sbcIndirectX();
  void CPU6502_RAM cmd6502cpxZeropage();
  void CPU6502_RAM cmd6502sbcZeropage();
  void CPU6502_RAM cmd6502incZeropage();
  void CPU6502_RAM cmd6502inx();
  void CPU6502_RAM cmd6502sbcImmediate();
  void CPU6502_RAM cmd6502nop();
  void CPU6502_RAM cmd6502cpxAbsolute();
  void CPU6502_RAM cmd6502sbcAbsolute();
  void CPU6502_RAM cmd6502incAbsolute();
  void CPU6502_RAM cmd6502beq();
  void CPU6502_RAM cmd6502sbcIndirectY();
  void CPU6502_RAM cmd6502sbcZeropageX();
  void CPU6502_RAM cmd6502incZeropageX();
  void CPU6502_RAM cmd6502sed();
  void CPU6502_RAM cmd6502sbcAbsoluteY();
  void CPU6502_RAM cmd6502sbcAbsoluteX();
  void CPU6502_RAM cmd6502incAbsoluteX();
  void CPU6502_RAM cmd6502nopImmediate();
  void CPU6502_RAM cmd6502nopZeropage();
  void CPU6502_RAM cmd6502nopZeropageX();
  void CPU6502_RAM cmd6502laxIndirectX();
  void CPU6502_RAM cmd6502laxZeropage();
  void CPU6502_RAM cmd6502laxAbsolute();
  void CPU6502_RAM cmd6502laxIndirectY();
  void CPU6502_RAM cmd6502laxZeropageY();
  void CPU6502_RAM cmd6502laxAbsoluteY();
  void CPU6502_RAM cmd6502lxaImmediate();
  void CPU6502_RAM cmd6502alrImmediate();
  void CPU6502_RAM cmd6502ancImmediate();
  void CPU6502_RAM cmd6502saxZeropage();
  void CPU6502_RAM cmd6502saxZeropageY();
  void CPU6502_RAM cmd6502saxAbsolute();
  void CPU6502_RAM cmd6502saxIndirectX();
  inline uint8_t isbincbase();
  void CPU6502_RAM cmd6502isbZeropage();
  void CPU6502_RAM cmd6502isbZeropageX();
  void CPU6502_RAM cmd6502isbIndirectX();
  void CPU6502_RAM cmd6502isbIndirectY();
  void CPU6502_RAM cmd6502isbAbsolute();
  void CPU6502_RAM cmd6502isbAbsoluteX();
  void CPU6502_RAM cmd6502isbAbsoluteY();
  void CPU6502_RAM cmd6502skwAbsolute();
  void CPU6502_RAM cmd6502skwAbsoluteX();
  void CPU6502_RAM cmd6502shaIndirectY();
  void CPU6502_RAM cmd6502shaAbsoluteY();
  void CPU6502_RAM cmd6502shxAbsoluteY();
  void CPU6502_RAM cmd6502rraZeropage();
  void CPU6502_RAM cmd6502rraZeropageX();
  void CPU6502_RAM cmd6502rraIndirectX();
  void CPU6502_RAM cmd6502rraIndirectY();
  void CPU6502_RAM cmd6502rraAbsolute();
  void CPU6502_RAM cmd6502rraAbsoluteX();
  void CPU6502_RAM cmd6502rraAbsoluteY();
  void CPU6502_RAM cmd6502asoZeropage();
  void CPU6502_RAM cmd6502asoZeropageX();
  void CPU6502_RAM cmd6502asoIndirectX();
  void CPU6502_RAM cmd6502asoIndirectY();
  void CPU6502_RAM cmd6502asoAbsolute();
  void CPU6502_RAM cmd6502asoAbsoluteX();
  void CPU6502_RAM cmd6502asoAbsoluteY();
  void CPU6502_RAM cmd6502sreZeropage();
  void CPU6502_RAM cmd6502sreZeropageX();
  void CPU6502_RAM cmd6502sreIndirectX();
  void CPU6502_RAM cmd6502sreIndirectY();
  void CPU6502_RAM cmd6502sreAbsolute();
  void CPU6502_RAM cmd6502sreAbsoluteX();
  void CPU6502_RAM cmd6502sreAbsoluteY();
  void CPU6502_RAM cmd6502dcpZeropage();
  void CPU6502_RAM cmd6502dcpZeropageX();
  void CPU6502_RAM cmd6502dcpIndirectX();
  void CPU6502_RAM cmd6502dcpIndirectY();
  void CPU6502_RAM cmd6502dcpAbsolute();
  void CPU6502_RAM cmd6502dcpAbsoluteX();
  void CPU6502_RAM cmd6502dcpAbsoluteY();
  void CPU6502_RAM cmd6502xaaImmediate();
  void CPU6502_RAM cmd6502sbxImmediate();
  void CPU6502_RAM cmd6502lasAbsolute();
  void CPU6502_RAM cmd6502rlaZeropage();
  void CPU6502_RAM cmd6502rlaZeropageX();
  void CPU6502_RAM cmd6502rlaIndirectX();
  void CPU6502_RAM cmd6502rlaIndirectY();
  void CPU6502_RAM cmd6502rlaAbsolute();
  void CPU6502_RAM cmd6502rlaAbsoluteX();
  void CPU6502_RAM cmd6502rlaAbsoluteY();
  void CPU6502_RAM cmd6502tas();
  void CPU6502_RAM cmd6502arr();
  void CPU6502_RAM cmd6502shy();

  // undocumented implied nop commands are defined virtual so them may be used
  // for logging, profiling etc.
  virtual void CPU6502_RAM cmd6502nop1a();
  virtual void CPU6502_RAM cmd6502nop3a();
  virtual void CPU6502_RAM cmd6502nop5a();
  virtual void CPU6502_RAM cmd6502nop7a();
  virtual void CPU6502_RAM cmd6502nopda();
  virtual void CPU6502_RAM cmd6502nopfa();

  // brk instruction may be used for kernal patching
  virtual void CPU6502_RAM cmd6502brk();

  virtual void CPU6502_RAM cmd6502halt();

  void (CPU6502::*cmdarr6502[256])() = {
      // 0x00
      &CPU6502::cmd6502brk, &CPU6502::cmd6502oraIndirectX,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502asoIndirectX,
      &CPU6502::cmd6502nopZeropage, &CPU6502::cmd6502oraZeropage,
      &CPU6502::cmd6502aslZeropage, &CPU6502::cmd6502asoZeropage,
      &CPU6502::cmd6502php, &CPU6502::cmd6502oraImmediate,
      &CPU6502::cmd6502aslA, &CPU6502::cmd6502ancImmediate,
      &CPU6502::cmd6502skwAbsolute, &CPU6502::cmd6502oraAbsolute,
      &CPU6502::cmd6502aslAbsolute, &CPU6502::cmd6502asoAbsolute,
      // 0x10
      &CPU6502::cmd6502bpl, &CPU6502::cmd6502oraIndirectY,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502asoIndirectY,
      &CPU6502::cmd6502nopZeropageX, &CPU6502::cmd6502oraZeropageX,
      &CPU6502::cmd6502aslZeropageX, &CPU6502::cmd6502asoZeropageX,
      &CPU6502::cmd6502clc, &CPU6502::cmd6502oraAbsoluteY,
      &CPU6502::cmd6502nop1a, &CPU6502::cmd6502asoAbsoluteY,
      &CPU6502::cmd6502skwAbsoluteX, &CPU6502::cmd6502oraAbsoluteX,
      &CPU6502::cmd6502aslAbsoluteX, &CPU6502::cmd6502asoAbsoluteX,
      // 0x20
      &CPU6502::cmd6502jsr, &CPU6502::cmd6502andIndirectX,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502rlaIndirectX,
      &CPU6502::cmd6502bitZeropage, &CPU6502::cmd6502andZeropage,
      &CPU6502::cmd6502rolZeropage, &CPU6502::cmd6502rlaZeropage,
      &CPU6502::cmd6502plp, &CPU6502::cmd6502andImmediate,
      &CPU6502::cmd6502rolA, &CPU6502::cmd6502ancImmediate,
      &CPU6502::cmd6502bitAbsolute, &CPU6502::cmd6502andAbsolute,
      &CPU6502::cmd6502rolAbsolute, &CPU6502::cmd6502rlaAbsolute,
      // 0x30
      &CPU6502::cmd6502bmi, &CPU6502::cmd6502andIndirectY,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502rlaIndirectY,
      &CPU6502::cmd6502nopZeropageX, &CPU6502::cmd6502andZeropageX,
      &CPU6502::cmd6502rolZeropageX, &CPU6502::cmd6502rlaZeropageX,
      &CPU6502::cmd6502sec, &CPU6502::cmd6502andAbsoluteY,
      &CPU6502::cmd6502nop3a, &CPU6502::cmd6502rlaAbsoluteY,
      &CPU6502::cmd6502skwAbsoluteX, &CPU6502::cmd6502andAbsoluteX,
      &CPU6502::cmd6502rolAbsoluteX, &CPU6502::cmd6502rlaAbsoluteX,
      // 0x40
      &CPU6502::cmd6502rti, &CPU6502::cmd6502eorIndirectX,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502sreIndirectX,
      &CPU6502::cmd6502nopZeropage, &CPU6502::cmd6502eorZeropage,
      &CPU6502::cmd6502lsrZeropage, &CPU6502::cmd6502sreZeropage,
      &CPU6502::cmd6502pha, &CPU6502::cmd6502eorImmediate,
      &CPU6502::cmd6502lsrA, &CPU6502::cmd6502alrImmediate,
      &CPU6502::cmd6502jmpAbsolute, &CPU6502::cmd6502eorAbsolute,
      &CPU6502::cmd6502lsrAbsolute, &CPU6502::cmd6502sreAbsolute,
      // 0x50
      &CPU6502::cmd6502bvc, &CPU6502::cmd6502eorIndirectY,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502sreIndirectY,
      &CPU6502::cmd6502nopZeropageX, &CPU6502::cmd6502eorZeropageX,
      &CPU6502::cmd6502lsrZeropageX, &CPU6502::cmd6502sreZeropageX,
      &CPU6502::cmd6502cli, &CPU6502::cmd6502eorAbsoluteY,
      &CPU6502::cmd6502nop5a, &CPU6502::cmd6502sreAbsoluteY,
      &CPU6502::cmd6502skwAbsoluteX, &CPU6502::cmd6502eorAbsoluteX,
      &CPU6502::cmd6502lsrAbsoluteX, &CPU6502::cmd6502sreAbsoluteX,
      // 0x60
      &CPU6502::cmd6502rts, &CPU6502::cmd6502adcIndirectX,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502rraIndirectX,
      &CPU6502::cmd6502nopZeropage, &CPU6502::cmd6502adcZeropage,
      &CPU6502::cmd6502rorZeropage, &CPU6502::cmd6502rraZeropage,
      &CPU6502::cmd6502pla, &CPU6502::cmd6502adcImmediate,
      &CPU6502::cmd6502rorA, &CPU6502::cmd6502arr, &CPU6502::cmd6502jmpIndirect,
      &CPU6502::cmd6502adcAbsolute, &CPU6502::cmd6502rorAbsolute,
      &CPU6502::cmd6502rraAbsolute,
      // 0x70
      &CPU6502::cmd6502bvs, &CPU6502::cmd6502adcIndirectY,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502rraIndirectY,
      &CPU6502::cmd6502nopZeropageX, &CPU6502::cmd6502adcZeropageX,
      &CPU6502::cmd6502rorZeropageX, &CPU6502::cmd6502rraZeropageX,
      &CPU6502::cmd6502sei, &CPU6502::cmd6502adcAbsoluteY,
      &CPU6502::cmd6502nop7a, &CPU6502::cmd6502rraAbsoluteY,
      &CPU6502::cmd6502skwAbsoluteX, &CPU6502::cmd6502adcAbsoluteX,
      &CPU6502::cmd6502rorAbsoluteX, &CPU6502::cmd6502rraAbsoluteX,
      // 0x80
      &CPU6502::cmd6502nopImmediate, &CPU6502::cmd6502staIndirectX,
      &CPU6502::cmd6502nopImmediate, &CPU6502::cmd6502saxIndirectX,
      &CPU6502::cmd6502styZeropage, &CPU6502::cmd6502staZeropage,
      &CPU6502::cmd6502stxZeropage, &CPU6502::cmd6502saxZeropage,
      &CPU6502::cmd6502dey, &CPU6502::cmd6502nopImmediate, &CPU6502::cmd6502txa,
      &CPU6502::cmd6502xaaImmediate, &CPU6502::cmd6502styAbsolute,
      &CPU6502::cmd6502staAbsolute, &CPU6502::cmd6502stxAbsolute,
      &CPU6502::cmd6502saxAbsolute,
      // 0x90
      &CPU6502::cmd6502bcc, &CPU6502::cmd6502staIndirectY,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502shaIndirectY,
      &CPU6502::cmd6502styZeropageX, &CPU6502::cmd6502staZeropageX,
      &CPU6502::cmd6502stxZeropageY, &CPU6502::cmd6502saxZeropageY,
      &CPU6502::cmd6502tya, &CPU6502::cmd6502staAbsoluteY, &CPU6502::cmd6502txs,
      &CPU6502::cmd6502tas, &CPU6502::cmd6502shy, &CPU6502::cmd6502staAbsoluteX,
      &CPU6502::cmd6502shxAbsoluteY, &CPU6502::cmd6502shaAbsoluteY,
      // 0xa0
      &CPU6502::cmd6502ldyImmediate, &CPU6502::cmd6502ldaIndirectX,
      &CPU6502::cmd6502ldxImmediate, &CPU6502::cmd6502laxIndirectX,
      &CPU6502::cmd6502ldyZeropage, &CPU6502::cmd6502ldaZeropage,
      &CPU6502::cmd6502ldxZeropage, &CPU6502::cmd6502laxZeropage,
      &CPU6502::cmd6502tay, &CPU6502::cmd6502ldaImmediate, &CPU6502::cmd6502tax,
      &CPU6502::cmd6502lxaImmediate, &CPU6502::cmd6502ldyAbsolute,
      &CPU6502::cmd6502ldaAbsolute, &CPU6502::cmd6502ldxAbsolute,
      &CPU6502::cmd6502laxAbsolute,
      // 0xb0
      &CPU6502::cmd6502bcs, &CPU6502::cmd6502ldaIndirectY,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502laxIndirectY,
      &CPU6502::cmd6502ldyZeropageX, &CPU6502::cmd6502ldaZeropageX,
      &CPU6502::cmd6502ldxZeropageY, &CPU6502::cmd6502laxZeropageY,
      &CPU6502::cmd6502clv, &CPU6502::cmd6502ldaAbsoluteY, &CPU6502::cmd6502tsx,
      &CPU6502::cmd6502lasAbsolute, &CPU6502::cmd6502ldyAbsoluteX,
      &CPU6502::cmd6502ldaAbsoluteX, &CPU6502::cmd6502ldxAbsoluteY,
      &CPU6502::cmd6502laxAbsoluteY,
      // 0xc0
      &CPU6502::cmd6502cpyImmediate, &CPU6502::cmd6502cmpIndirectX,
      &CPU6502::cmd6502nopImmediate, &CPU6502::cmd6502dcpIndirectX,
      &CPU6502::cmd6502cpyZeropage, &CPU6502::cmd6502cmpZeropage,
      &CPU6502::cmd6502decZeropage, &CPU6502::cmd6502dcpZeropage,
      &CPU6502::cmd6502iny, &CPU6502::cmd6502cmpImmediate, &CPU6502::cmd6502dex,
      &CPU6502::cmd6502sbxImmediate, &CPU6502::cmd6502cpyAbsolute,
      &CPU6502::cmd6502cmpAbsolute, &CPU6502::cmd6502decAbsolute,
      &CPU6502::cmd6502dcpAbsolute,
      // 0xd0
      &CPU6502::cmd6502bne, &CPU6502::cmd6502cmpIndirectY,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502dcpIndirectY,
      &CPU6502::cmd6502nopZeropageX, &CPU6502::cmd6502cmpZeropageX,
      &CPU6502::cmd6502decZeropageX, &CPU6502::cmd6502dcpZeropageX,
      &CPU6502::cmd6502cld, &CPU6502::cmd6502cmpAbsoluteY,
      &CPU6502::cmd6502nopda, &CPU6502::cmd6502dcpAbsoluteY,
      &CPU6502::cmd6502skwAbsoluteX, &CPU6502::cmd6502cmpAbsoluteX,
      &CPU6502::cmd6502decAbsoluteX, &CPU6502::cmd6502dcpAbsoluteX,
      // 0xe0
      &CPU6502::cmd6502cpxImmediate, &CPU6502::cmd6502sbcIndirectX,
      &CPU6502::cmd6502nopImmediate, &CPU6502::cmd6502isbIndirectX,
      &CPU6502::cmd6502cpxZeropage, &CPU6502::cmd6502sbcZeropage,
      &CPU6502::cmd6502incZeropage, &CPU6502::cmd6502isbZeropage,
      &CPU6502::cmd6502inx, &CPU6502::cmd6502sbcImmediate, &CPU6502::cmd6502nop,
      &CPU6502::cmd6502sbcImmediate, &CPU6502::cmd6502cpxAbsolute,
      &CPU6502::cmd6502sbcAbsolute, &CPU6502::cmd6502incAbsolute,
      &CPU6502::cmd6502isbAbsolute,
      // 0xf0
      &CPU6502::cmd6502beq, &CPU6502::cmd6502sbcIndirectY,
      &CPU6502::cmd6502halt, &CPU6502::cmd6502isbIndirectY,
      &CPU6502::cmd6502nopZeropageX, &CPU6502::cmd6502sbcZeropageX,
      &CPU6502::cmd6502incZeropageX, &CPU6502::cmd6502isbZeropageX,
      &CPU6502::cmd6502sed, &CPU6502::cmd6502sbcAbsoluteY,
      &CPU6502::cmd6502nopfa, &CPU6502::cmd6502isbAbsoluteY,
      &CPU6502::cmd6502skwAbsoluteX, &CPU6502::cmd6502sbcAbsoluteX,
      &CPU6502::cmd6502incAbsoluteX, &CPU6502::cmd6502isbAbsoluteX};

protected:
  // Mnemonics of all opcodes. Only the debugger uses them, but keeping the
  // table here keeps it in sync with the handler names and costs no runtime
  // on the boards (a const table in flash).
  const char *cmdName[256] = {
      // 0x00
      "brk", "oraIndirectX", "hlt", "asoIndirectX", "nopZeropage",
      "oraZeropage", "aslZeropage", "asoZeropage", "php", "oraImmediate",
      "aslA", "ancImmediate", "skwAbsolute", "oraAbsolute", "aslAbsolute",
      "asoAbsolute",
      // 0x10
      "bpl", "oraIndirectY", "hlt", "asoIndirectY", "nopZeropageX",
      "oraZeropageX", "aslZeropageX", "asoZeropageX", "clc", "oraAbsoluteY",
      "nop1a", "asoAbsoluteY", "skwAbsoluteX", "oraAbsoluteX", "aslAbsoluteX",
      "asoAbsoluteX",
      // 0x20
      "jsr", "andIndirectX", "hlt", "rlaIndirectX", "bitZeropage",
      "andZeropage", "rolZeropage", "rlaZeropage", "plp", "andImmediate",
      "rolA", "ancImmediate", "bitAbsolute", "andAbsolute", "rolAbsolute",
      "rlaAbsolute",
      // 0x30
      "bmi", "andIndirectY", "hlt", "rlaIndirectY", "nopZeropageX",
      "andZeropageX", "rolZeropageX", "rlaZeropageX", "sec", "andAbsoluteY",
      "nop3a", "rlaAbsoluteY", "skwAbsoluteX", "andAbsoluteX", "rolAbsoluteX",
      "rlaAbsoluteX",
      // 0x40
      "rti", "eorIndirectX", "hlt", "sreIndirectX", "nopZeropage",
      "eorZeropage", "lsrZeropage", "sreZeropage", "pha", "eorImmediate",
      "lsrA", "alrImmediate", "jmpAbsolute", "eorAbsolute", "lsrAbsolute",
      "sreAbsolute",
      // 0x50
      "bvc", "eorIndirectY", "hlt", "sreIndirectY", "nopZeropageX",
      "eorZeropageX", "lsrZeropageX", "sreZeropageX", "cli", "eorAbsoluteY",
      "nop5a", "sreAbsoluteY", "skwAbsoluteX", "eorAbsoluteX", "lsrAbsoluteX",
      "sreAbsoluteX",
      // 0x60
      "rts", "adcIndirectX", "hlt", "rraIndirectX", "nopZeropage",
      "adcZeropage", "rorZeropage", "rraZeropage", "pla", "adcImmediate",
      "rorA", "arr", "jmpIndirect", "adcAbsolute", "rorAbsolute", "rraAbsolute",
      // 0x70
      "bvs", "adcIndirectY", "hlt", "rraIndirectY", "nopZeropageX",
      "adcZeropageX", "rorZeropageX", "rraZeropageX", "sei", "adcAbsoluteY",
      "nop7a", "rraAbsoluteY", "skwAbsoluteX", "adcAbsoluteX", "rorAbsoluteX",
      "rraAbsoluteX",
      // 0x80
      "nopImmediate", "staIndirectX", "nopImmediate", "saxIndirectX",
      "styZeropage", "staZeropage", "stxZeropage", "saxZeropage", "dey",
      "nopImmediate", "txa", "xaaImmediate", "styAbsolute", "staAbsolute",
      "stxAbsolute", "saxAbsolute",
      // 0x90
      "bcc", "staIndirectY", "hlt", "shaIndirectY", "styZeropageX",
      "staZeropageX", "stxZeropageY", "saxZeropageY", "tya", "staAbsoluteY",
      "txs", "tas", "shy", "staAbsoluteX", "shxAbsoluteY", "shaAbsoluteY",
      // 0xa0
      "ldyImmediate", "ldaIndirectX", "ldxImmediate", "laxIndirectX",
      "ldyZeropage", "ldaZeropage", "ldxZeropage", "laxZeropage", "tay",
      "ldaImmediate", "tax", "lxaImmediate", "ldyAbsolute", "ldaAbsolute",
      "ldxAbsolute", "laxAbsolute",
      // 0xb0
      "bcs", "ldaIndirectY", "hlt", "laxIndirectY", "ldyZeropageX",
      "ldaZeropageX", "ldxZeropageY", "laxZeropageY", "clv", "ldaAbsoluteY",
      "tsx", "lasAbsolute", "ldyAbsoluteX", "ldaAbsoluteX", "ldxAbsoluteY",
      "laxAbsoluteY",
      // 0xc0
      "cpyImmediate", "cmpIndirectX", "nopImmediate", "dcpIndirectX",
      "cpyZeropage", "cmpZeropage", "decZeropage", "dcpZeropage", "iny",
      "cmpImmediate", "dex", "sbxImmediate", "cpyAbsolute", "cmpAbsolute",
      "decAbsolute", "dcpAbsolute",
      // 0xd0
      "bne", "cmpIndirectY", "hlt", "dcpIndirectY", "nopZeropageX",
      "cmpZeropageX", "decZeropageX", "dcpZeropageX", "cld", "cmpAbsoluteY",
      "nopda", "dcpAbsoluteY", "skwAbsoluteX", "cmpAbsoluteX", "decAbsoluteX",
      "dcpAbsoluteX",
      // 0xe0
      "cpxImmediate", "sbcIndirectX", "nopImmediate", "isbIndirectX",
      "cpxZeropage", "sbcZeropage", "incZeropage", "isbZeropage", "inx",
      "sbcImmediate", "nop", "sbcImmediate", "cpxAbsolute", "sbcAbsolute",
      "incAbsolute", "isbAbsolute",
      // 0xf0
      "beq", "sbcIndirectY", "hlt", "isbIndirectY", "nopZeropageX",
      "sbcZeropageX", "incZeropageX", "isbZeropageX", "sed", "sbcAbsoluteY",
      "nopfa", "isbAbsoluteY", "skwAbsoluteX", "sbcAbsoluteX", "incAbsoluteX",
      "isbAbsoluteX"};

  bool cflag;
  bool zflag;
  bool dflag;
  bool bflag;
  bool vflag;
  bool nflag;
  // interrupt flag
  bool iflag;

  uint8_t a;
  uint8_t x;
  uint8_t y;
  uint8_t sp;
  uint8_t sr;
  uint16_t pc;

  void CPU6502_RAM execute(uint8_t idx);
  void setPCToIntVec(uint16_t intvect, bool intfrombrk);
  void CPU6502_RAM cmd6502rts();

public:
  // number of cycles since last adjustment
  uint8_t numofcycles;

  // stop cpu
  bool cpuhalted;

#ifdef USE_DEBUGGER
  /**
   * @brief Sets the live flag variables from a status register byte.
   *
   * The counterpart of getLiveStatus(). Needed to restore the flags of a
   * snapshot: the `sr` member alone does not change what the CPU executes
   * with.
   */
  void setLiveStatus(uint8_t srval);
  // Number of executed cycles since reset, maintained by execute().
  uint32_t cyclestotal = 0;

  uint32_t getCyclesTotal() const { return cyclestotal; }

  /**
   * @brief Status register built from the live flag variables.
   *
   * The `sr` member is only refreshed by php/plp/rti, so it must not be used
   * for inspection: reading it would show a stale value most of the time.
   */
  uint8_t getLiveStatus() const {
    uint8_t srval = 0x20;
    if (cflag) {
      srval |= 0x01;
    }
    if (zflag) {
      srval |= 0x02;
    }
    if (iflag) {
      srval |= 0x04;
    }
    if (dflag) {
      srval |= 0x08;
    }
    if (bflag) {
      srval |= 0x10;
    }
    if (vflag) {
      srval |= 0x40;
    }
    if (nflag) {
      srval |= 0x80;
    }
    return srval;
  }
#endif

  // pure virtual methods
  virtual void run() = 0;
  virtual uint8_t getMem(uint16_t addr) = 0;
  virtual void setMem(uint16_t addr, uint8_t val) = 0;
};

#endif // CPU6502_H
