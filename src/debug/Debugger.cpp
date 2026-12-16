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
#include "debug/Debugger.h"

#ifdef USE_DEBUGGER

#include "C64Sys.h"
#include "CPU6502.h"
#include "VIC.h"
#include "nlohmann/json.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

// ---------------------------------------------------------------------------
// 6502 disassembler
//
// The mnemonics are not duplicated here: CPU6502::cmdName already contains the
// name of every opcode handler, and its suffix encodes the addressing mode
// (e.g. "ldaIndirectX" -> LDA ($xx,X)). That keeps one single source of truth.
// ---------------------------------------------------------------------------

namespace {

enum AddrMode : uint8_t {
  IMP = 0, // implied
  ACC,     // accumulator
  IMM,     // #$xx
  ZP,      // $xx
  ZPX,     // $xx,X
  ZPY,     // $xx,Y
  ABS,     // $xxxx
  ABSX,    // $xxxx,X
  ABSY,    // $xxxx,Y
  IND,     // ($xxxx)
  INDX,    // ($xx,X)
  INDY,    // ($xx),Y
  REL,     // branch
};

uint8_t operandLength(uint8_t mode) {
  switch (mode) {
  case IMM:
  case ZP:
  case ZPX:
  case ZPY:
  case INDX:
  case INDY:
  case REL:
    return 2;
  case ABS:
  case ABSX:
  case ABSY:
  case IND:
    return 3;
  default:
    return 1;
  }
}

struct SuffixMode {
  const char *suffix;
  uint8_t mode;
};

// Order matters: the longer suffixes have to be tested first.
const SuffixMode SUFFIX_MODES[] = {
    {"IndirectX", INDX}, {"IndirectY", INDY}, {"ZeropageX", ZPX},
    {"ZeropageY", ZPY},  {"Zeropage", ZP},    {"AbsoluteX", ABSX},
    {"AbsoluteY", ABSY}, {"Absolute", ABS},   {"Immediate", IMM},
};

/// Translates the internal handler name into a standard mnemonic.
void mnemonicFromBase(const char *base, char *out, size_t outSize) {
  struct Alias {
    const char *from;
    const char *to;
  };
  // The illegal opcodes are named after the operations they perform in this
  // emulator; print the common 6502 community mnemonics instead.
  static const Alias ALIASES[] = {
      {"aso", "SLO"}, {"isb", "ISC"}, {"anc", "ANC"}, {"alr", "ASR"},
      {"xaa", "ANE"}, {"sbx", "SBX"}, {"las", "LAS"}, {"sha", "SHA"},
      {"shx", "SHX"}, {"shy", "SHY"}, {"tas", "SHS"}, {"skw", "SKW"},
      {"arr", "ARR"}, {"dcp", "DCP"}, {"rla", "RLA"}, {"sre", "SRE"},
      {"rra", "RRA"}, {"lax", "LAX"}, {"sax", "SAX"}, {"hlt", "JAM"},
  };
  if (strncmp(base, "nop", 3) == 0) {
    snprintf(out, outSize, "NOP");
    return;
  }
  for (const Alias &a : ALIASES) {
    if (strcmp(base, a.from) == 0) {
      snprintf(out, outSize, "%s", a.to);
      return;
    }
  }
  size_t i = 0;
  for (; (base[i] != '\0') && (i + 1 < outSize); i++) {
    char c = base[i];
    if ((c >= 'a') && (c <= 'z')) {
      c = static_cast<char>(c - 'a' + 'A');
    }
    out[i] = c;
  }
  out[i] = '\0';
}

void decodeOpcodeName(const char *name, char *mnemonic, size_t mnemonicSize,
                      uint8_t &mode) {
  char base[32];
  size_t nameLen = strlen(name);
  for (const SuffixMode &sm : SUFFIX_MODES) {
    size_t suffixLen = strlen(sm.suffix);
    if ((nameLen > suffixLen) &&
        (strcmp(name + nameLen - suffixLen, sm.suffix) == 0)) {
      size_t baseLen = nameLen - suffixLen;
      if (baseLen >= sizeof(base)) {
        baseLen = sizeof(base) - 1;
      }
      memcpy(base, name, baseLen);
      base[baseLen] = '\0';
      mnemonicFromBase(base, mnemonic, mnemonicSize);
      mode = sm.mode;
      return;
    }
  }
  // Accumulator mode: "aslA", "lsrA", "rolA", "rorA"
  if ((nameLen > 1) && (name[nameLen - 1] == 'A')) {
    memcpy(base, name, nameLen - 1);
    base[nameLen - 1] = '\0';
    mnemonicFromBase(base, mnemonic, mnemonicSize);
    mode = ACC;
    return;
  }
  // No suffix at all: relative branches, absolute JSR and implied opcodes.
  if ((name[0] == 'b') && (strcmp(name, "brk") != 0)) {
    mnemonicFromBase(name, mnemonic, mnemonicSize);
    mode = REL;
    return;
  }
  if (strcmp(name, "jsr") == 0) {
    mnemonicFromBase(name, mnemonic, mnemonicSize);
    mode = ABS;
    return;
  }
  mnemonicFromBase(name, mnemonic, mnemonicSize);
  mode = IMP;
}

} // namespace

// ---------------------------------------------------------------------------
// Emulator thread
// ---------------------------------------------------------------------------

void Debugger::reset() {
  traceNext = 0;
  traceTotal = 0;
  pendingValid = false;
  halted.store(false, std::memory_order_release);
  haltReason = HaltReason::NONE;
  stepRemaining = 0;
  framesRemaining = 0;
  framesPrevRaster = 0;
  haltAfterThis = false;
  watchHit = false;
  fetchAddr = 0;
  lastHookRaster = 0xffff;
  rasterHaltSuppressed = false;
}

bool Debugger::beforeInstruction(uint16_t opcodeAddr) {
  fetchAddr = opcodeAddr;
  finalizeTraceEntry();

  // Serve a pending REST request. This is a single atomic load when there is
  // none, which is the normal case.
  pollEmulatorSide();

  if (halted.load(std::memory_order_acquire)) {
    return false;
  }

  // Run a number of complete frames (the "run frames" request). Counting the
  // wraps of the rasterline keeps this exact and independent of how many
  // cycles a line leaves for the CPU. A watchpoint or breakpoint that fires
  // in between stops earlier and leaves the count alone, so continuing after
  // it still ends at the requested frame.
  if (framesRemaining > 0) {
    uint16_t raster = cpu->vic.rasterline;
    if (raster < framesPrevRaster) {
      if (--framesRemaining == 0) {
        doHalt(HaltReason::FRAMES);
        pollEmulatorSide();
        return false;
      }
    }
    framesPrevRaster = raster;
  }

  // A read/write watchpoint was hit while executing the previous instruction.
  if (watchHit) {
    watchHit = false;
    doHalt(HaltReason::WATCHPOINT);
    pollEmulatorSide();
    return false;
  }

  // Single step: stop at the end of a step before the next instruction is
  // executed. The flag is checked first so that the last requested instruction
  // is still executed.
  if (haltAfterThis) {
    haltAfterThis = false;
    doHalt(HaltReason::STEP);
    return false;
  }

  if (stepRemaining > 0) {
    stepRemaining--;
    if (stepRemaining == 0) {
      haltAfterThis = true;
    }
  }

  HaltReason reason = HaltReason::NONE;
  uint16_t bpAddr = 0;
  if (matchesBreakpoint(opcodeAddr, reason, bpAddr)) {
    doHalt(reason);
    pollEmulatorSide();
    return false;
  }

  startTraceEntry(opcodeAddr);
  return true;
}

void Debugger::pollEmulatorSide() {
  if (!requestFlag.load(std::memory_order_acquire)) {
    return;
  }
  std::lock_guard<std::mutex> lock(mtx);
  requestFlag.store(false, std::memory_order_release);
  if (!requestPending) {
    return;
  }
  replyJson.clear();
  replyData.clear();
  replyError.clear();
  try {
    replyJson = handle(requestOp, requestArgs);
  } catch (const std::exception &e) {
    replyError = e.what();
  } catch (...) {
    replyError = "unknown error while handling debug request";
  }
  requestDone = true;
  cv.notify_all();
}

void Debugger::memAccess(uint16_t addr, bool write) {
  if (suppressCnt.load(std::memory_order_relaxed) > 0) {
    return;
  }
  if (!watchActiveFlag.load(std::memory_order_relaxed)) {
    return;
  }
  for (const Breakpoint &bp : breakpoints) {
    bool match = false;
    if (write) {
      match = (bp.type == BreakType::MEMWRITE);
    } else {
      match = (bp.type == BreakType::MEMREAD);
    }
    if (match && (bp.addr == addr)) {
      watchHit = true;
      watchAddr = addr;
      watchWasWrite = write;
      return;
    }
  }
}

void Debugger::doHalt(HaltReason reason) {
  halted.store(true, std::memory_order_release);
  haltReason = reason;
  stepRemaining = 0;
  haltAfterThis = false;
}

// ---------------------------------------------------------------------------
// Instruction trace
// ---------------------------------------------------------------------------

void Debugger::startTraceEntry(uint16_t opcodeAddr) {
  Suppress suppress(*this);
  uint8_t op = cpu->peekMem(opcodeAddr);
  char mnemonic[16];
  uint8_t mode = IMP;
  decodeOpcodeName(cpu->getOpcodeName(op), mnemonic, sizeof(mnemonic), mode);
  pending.addr = opcodeAddr;
  pending.len = operandLength(mode);
  pending.bytes[0] = op;
  pending.bytes[1] = (pending.len > 1) ? cpu->peekMem(opcodeAddr + 1) : 0;
  pending.bytes[2] = (pending.len > 2) ? cpu->peekMem(opcodeAddr + 2) : 0;
  pending.cyc = cpu->getCyclesTotal();
  pendingValid = true;
}

void Debugger::finalizeTraceEntry() {
  if (!pendingValid) {
    return;
  }
  pendingValid = false;
  pending.a = cpu->getA();
  pending.x = cpu->getX();
  pending.y = cpu->getY();
  pending.sp = cpu->getSP();
  pending.sr = cpu->getLiveStatus();
  trace[traceNext] = pending;
  traceNext = (traceNext + 1) % TRACE_SIZE;
  traceTotal++;
}

// ---------------------------------------------------------------------------
// Breakpoints
// ---------------------------------------------------------------------------

bool Debugger::matchesBreakpoint(uint16_t opcodeAddr, HaltReason &reason,
                                 uint16_t &addr) {
  if (breakpoints.empty()) {
    return false;
  }
  bool hasRaster = false;
  for (const Breakpoint &bp : breakpoints) {
    if (bp.type == BreakType::RASTER) {
      hasRaster = true;
      break;
    }
  }
  uint16_t rasterline = 0;
  if (hasRaster) {
    rasterline = cpu->vic.rasterline;
    // A raster breakpoint stops once per rasterline and frame, not at every
    // instruction of that line.
    if (rasterline != lastHookRaster) {
      lastHookRaster = rasterline;
      rasterHaltSuppressed = false;
    }
  }

  for (size_t i = 0; i < breakpoints.size(); i++) {
    const Breakpoint &bp = breakpoints[i];
    bool hit = false;
    if (bp.type == BreakType::PC) {
      hit = (bp.addr == opcodeAddr);
    } else if (bp.type == BreakType::RASTER) {
      hit = (bp.addr == rasterline) && (!rasterHaltSuppressed);
    }
    if (hit) {
      if (bp.type == BreakType::RASTER) {
        rasterHaltSuppressed = true;
      }
      lastBpHitId = bp.id;
      lastBpHitAddr = bp.addr;
      reason = HaltReason::BREAKPOINT;
      addr = bp.addr;
      if (bp.temp) {
        breakpoints.erase(breakpoints.begin() + i);
      }
      return true;
    }
  }
  return false;
}

int Debugger::addBreakpoint(BreakType type, uint16_t addr, bool temp) {
  if (breakpoints.size() >= MAX_BREAKPOINTS) {
    return -1;
  }
  Breakpoint bp;
  bp.id = nextBreakpointId++;
  bp.type = type;
  bp.addr = addr;
  bp.temp = temp;
  breakpoints.push_back(bp);
  updateWatchFlag();
  return bp.id;
}

void Debugger::removeBreakpoint(int id) {
  for (size_t i = 0; i < breakpoints.size(); i++) {
    if (breakpoints[i].id == id) {
      breakpoints.erase(breakpoints.begin() + i);
      updateWatchFlag();
      return;
    }
  }
}

void Debugger::clearBreakpoints() {
  breakpoints.clear();
  updateWatchFlag();
}

void Debugger::updateWatchFlag() {
  bool active = false;
  for (const Breakpoint &bp : breakpoints) {
    if ((bp.type == BreakType::MEMREAD) || (bp.type == BreakType::MEMWRITE)) {
      active = true;
      break;
    }
  }
  watchActiveFlag.store(active, std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------
// Disassembler
// ---------------------------------------------------------------------------

std::string Debugger::disassemble(uint16_t addr) {
  Suppress suppress(*this);
  uint8_t op = cpu->peekMem(addr);
  char mnemonic[16];
  uint8_t mode = IMP;
  decodeOpcodeName(cpu->getOpcodeName(op), mnemonic, sizeof(mnemonic), mode);
  uint8_t len = operandLength(mode);
  uint8_t lo = (len > 1) ? cpu->peekMem(addr + 1) : 0;
  uint8_t hi = (len > 2) ? cpu->peekMem(addr + 2) : 0;
  uint16_t target = lo | (hi << 8);

  char text[64];
  switch (mode) {
  case IMP:
    snprintf(text, sizeof(text), "%s", mnemonic);
    break;
  case ACC:
    snprintf(text, sizeof(text), "%s A", mnemonic);
    break;
  case IMM:
    snprintf(text, sizeof(text), "%s #$%02X", mnemonic, lo);
    break;
  case ZP:
    snprintf(text, sizeof(text), "%s $%02X", mnemonic, lo);
    break;
  case ZPX:
    snprintf(text, sizeof(text), "%s $%02X,X", mnemonic, lo);
    break;
  case ZPY:
    snprintf(text, sizeof(text), "%s $%02X,Y", mnemonic, lo);
    break;
  case ABS:
    snprintf(text, sizeof(text), "%s $%04X", mnemonic, target);
    break;
  case ABSX:
    snprintf(text, sizeof(text), "%s $%04X,X", mnemonic, target);
    break;
  case ABSY:
    snprintf(text, sizeof(text), "%s $%04X,Y", mnemonic, target);
    break;
  case IND:
    snprintf(text, sizeof(text), "%s ($%04X)", mnemonic, target);
    break;
  case INDX:
    snprintf(text, sizeof(text), "%s ($%02X,X)", mnemonic, lo);
    break;
  case INDY:
    snprintf(text, sizeof(text), "%s ($%02X),Y", mnemonic, lo);
    break;
  case REL: {
    uint16_t dest = static_cast<uint16_t>(addr + 2 + static_cast<int8_t>(lo));
    snprintf(text, sizeof(text), "%s $%04X", mnemonic, dest);
    break;
  }
  default:
    snprintf(text, sizeof(text), "%s", mnemonic);
    break;
  }

  char line[96];
  if (len == 1) {
    snprintf(line, sizeof(line), "$%04X  %02X       %s", addr, op, text);
  } else if (len == 2) {
    snprintf(line, sizeof(line), "$%04X  %02X %02X    %s", addr, op, lo, text);
  } else {
    snprintf(line, sizeof(line), "$%04X  %02X %02X %02X %s", addr, op, lo, hi,
             text);
  }
  return std::string(line);
}

// ---------------------------------------------------------------------------
// Request handling (emulator thread)
// ---------------------------------------------------------------------------

std::string Debugger::handle(const std::string &op, const std::string &args) {
  if (op == "state") {
    return handleState();
  }
  if (op == "mem.read") {
    return handleMemoryRead(args);
  }
  if (op == "mem.write") {
    return handleMemoryWrite(args);
  }
  if (op == "disasm") {
    return handleDisassemble(args);
  }
  if (op == "trace.read") {
    return handleTraceRead(args);
  }
  if (op == "trace.clear") {
    traceNext = 0;
    traceTotal = 0;
    pendingValid = false;
    return R"({"ok":true})";
  }
  if (op == "bp.add") {
    return handleBreakpointAdd(args);
  }
  if (op == "bp.list") {
    return handleBreakpointList();
  }
  if (op == "bp.del") {
    nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
    removeBreakpoint(j.at("id").get<int>());
    return R"({"ok":true})";
  }
  if (op == "bp.clear") {
    clearBreakpoints();
    return R"({"ok":true})";
  }
  if (op == "snapshot.save") {
    return handleSnapshotSave();
  }
  if (op == "snapshot.load") {
    return handleSnapshotLoad(args);
  }
  if (op == "screen.text") {
    return handleScreenText();
  }
  if (op == "screen.bitmap") {
    return handleScreenBitmap();
  }
  if (op == "debug.step") {
    nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
    long count = j.value("count", 1);
    if (count < 1) {
      count = 1;
    }
    watchHit = false;
    haltAfterThis = false;
    haltReason = HaltReason::NONE;
    stepRemaining = count;
    halted.store(false, std::memory_order_release);
    return R"({"ok":true})";
  }
  if (op == "debug.frames") {
    nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
    long count = j.value("count", 1);
    if (count < 1) {
      count = 1;
    }
    if (count > 5000) {
      throw std::runtime_error("at most 5000 frames per request");
    }
    framesRemaining = count;
    framesPrevRaster = cpu->vic.rasterline;
    stepRemaining = 0;
    haltAfterThis = false;
    watchHit = false;
    haltReason = HaltReason::NONE;
    halted.store(false, std::memory_order_release);
    cpu->cpuhalted = false;
    nlohmann::json r;
    r["ok"] = true;
    r["frames"] = count;
    r["rasterline"] = framesPrevRaster;
    return r.dump();
  }
  if (op == "registers.set") {
    return handleRegisterSet(args);
  }
  if (op == "osd.set") {
    nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
    bool enabled = j.value("enabled", true);
    cpu->vic.setOsdEnabled(enabled);
    nlohmann::json r;
    r["ok"] = true;
    r["enabled"] = cpu->vic.osdEnabled();
    return r.dump();
  }
  if (op == "debug.run") {
    stepRemaining = 0;
    haltAfterThis = false;
    watchHit = false;
    haltReason = HaltReason::NONE;
    halted.store(false, std::memory_order_release);
    cpu->cpuhalted = false;
    return R"({"ok":true})";
  }
  if (op == "debug.halt") {
    doHalt(HaltReason::MANUAL);
    return R"({"ok":true})";
  }
  if (op == "debug.runto") {
    nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
    uint16_t addr = static_cast<uint16_t>(j.at("pc").get<unsigned int>());
    int id = addBreakpoint(BreakType::PC, addr, true);
    if (id < 0) {
      throw std::runtime_error("too many breakpoints");
    }
    stepRemaining = 0;
    haltAfterThis = false;
    watchHit = false;
    haltReason = HaltReason::NONE;
    halted.store(false, std::memory_order_release);
    cpu->cpuhalted = false;
    nlohmann::json r;
    r["ok"] = true;
    r["id"] = id;
    return r.dump();
  }
  throw std::runtime_error("unknown debug operation: " + op);
}

const char *Debugger::haltReasonName() const {
  switch (haltReason) {
  case HaltReason::NONE:
    return "none";
  case HaltReason::MANUAL:
    return "manual";
  case HaltReason::STEP:
    return "step";
  case HaltReason::BREAKPOINT:
    return "breakpoint";
  case HaltReason::WATCHPOINT:
    return "watchpoint";
  case HaltReason::FRAMES:
    return "frames";
  }
  return "none";
}

std::string Debugger::handleRegisterSet(const std::string &args) {
  nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
  auto take = [&j](const char *name, unsigned int &out) {
    if (!j.contains(name)) {
      return false;
    }
    long value = j.at(name).get<long>();
    if ((value < 0) || (value > 0xffff)) {
      throw std::runtime_error(std::string("register out of range: ") + name);
    }
    out = static_cast<unsigned int>(value);
    return true;
  };
  unsigned int value = 0;
  // This runs on the emulator thread at an instruction boundary, so the new
  // values are what the next instruction sees.
  if (take("a", value)) {
    cpu->setA(static_cast<uint8_t>(value));
  }
  if (take("x", value)) {
    cpu->setX(static_cast<uint8_t>(value));
  }
  if (take("y", value)) {
    cpu->setY(static_cast<uint8_t>(value));
  }
  if (take("sp", value)) {
    cpu->setSP(static_cast<uint8_t>(value));
  }
  if (take("p", value)) {
    cpu->setLiveStatus(static_cast<uint8_t>(value));
  }
  if (take("pc", value)) {
    cpu->setPC(static_cast<uint16_t>(value));
    // The state output disassembles at the address of the next instruction,
    // which has to be the new one already.
    fetchAddr = static_cast<uint16_t>(value);
  }
  return handleState();
}

std::string Debugger::handleState() {
  Suppress suppress(*this);
  nlohmann::json j;

  uint8_t op = cpu->peekMem(fetchAddr);
  uint8_t sr = cpu->getLiveStatus();
  j["pc"] = fetchAddr;
  j["pcNext"] = cpu->getPC();
  j["opcode"] = op;
  j["disasm"] = disassemble(fetchAddr);
  j["cycles"] = cpu->getCyclesTotal();
  j["halted"] = isHalted();
  j["haltReason"] = haltReasonName();
  // Tell the user which breakpoint/watchpoint stopped the machine.
  if (haltReason == HaltReason::BREAKPOINT) {
    j["event"] = {
        {"type", "breakpoint"}, {"id", lastBpHitId}, {"value", lastBpHitAddr}};
  } else if (haltReason == HaltReason::WATCHPOINT) {
    j["event"] = {{"type", watchWasWrite ? "write" : "read"},
                  {"value", watchAddr}};
  }
  j["a"] = cpu->getA();
  j["x"] = cpu->getX();
  j["y"] = cpu->getY();
  j["sp"] = cpu->getSP();
  j["sr"] = sr;
  j["flags"] = {
      {"n", (sr & 0x80) != 0}, {"v", (sr & 0x40) != 0}, {"b", (sr & 0x10) != 0},
      {"d", (sr & 0x08) != 0}, {"i", (sr & 0x04) != 0}, {"z", (sr & 0x02) != 0},
      {"c", (sr & 0x01) != 0},
  };
  uint8_t banking = cpu->getBankingMask();
  j["banking"] = {
      {"ramVisibleA000", (banking & 0x01) != 0},
      {"ramVisibleD000", (banking & 0x02) != 0},
      {"ramVisibleE000", (banking & 0x04) != 0},
      {"ioVisible", (banking & 0x08) != 0},
  };
  j["register1"] = cpu->getPortPins();

  nlohmann::json vic;
  vic["rasterline"] = cpu->vic.rasterline;
  vic["mem"] = cpu->vic.vicmem;
  vic["screenmemstart"] = cpu->vic.screenmemstart;
  vic["bitmapstart"] = cpu->vic.bitmapstart;
  vic["vspShift"] = cpu->vic.vspShift;
  vic["vscroll"] = cpu->vic.vscroll;
  vic["latchd011"] = cpu->vic.latchd011;
  auto &vicRegs = vic["regs"] = nlohmann::json::array();
  for (int i = 0; i < 0x40; i++) {
    vicRegs.push_back(cpu->vic.vicreg[i]);
  }
  j["vic"] = vic;

  nlohmann::json cia1;
  cia1["latch"] = cpu->cia1.latchdc0d;
  cia1["timerA"] = cpu->cia1.timerA;
  cia1["timerB"] = cpu->cia1.timerB;
  cia1["underflowTimerA"] = cpu->cia1.underflowTimerA;
  auto &regs1 = cia1["regs"] = nlohmann::json::array();
  for (int i = 0; i < 0x10; i++) {
    regs1.push_back(cpu->cia1.ciareg[i]);
  }
  j["cia1"] = cia1;

  nlohmann::json cia2;
  cia2["latch"] = cpu->cia2.latchdc0d;
  cia2["timerA"] = cpu->cia2.timerA;
  cia2["timerB"] = cpu->cia2.timerB;
  cia2["underflowTimerA"] = cpu->cia2.underflowTimerA;
  auto &regs2 = cia2["regs"] = nlohmann::json::array();
  for (int i = 0; i < 0x10; i++) {
    regs2.push_back(cpu->cia2.ciareg[i]);
  }
  j["cia2"] = cia2;

  return j.dump();
}

std::string Debugger::handleMemoryRead(const std::string &args) {
  Suppress suppress(*this);
  nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
  uint32_t addr = j.value("addr", 0u);
  uint32_t len = j.value("len", 16u);
  bool raw = j.value("raw", false);
  if (addr > 0xffff) {
    throw std::runtime_error("addr out of range (0x0000-0xffff)");
  }
  if (addr + len > 0x10000) {
    len = 0x10000 - addr;
  }
  if (len > 0x10000) {
    len = 0x10000;
  }
  nlohmann::json r;
  r["addr"] = addr;
  r["len"] = len;
  r["mode"] = raw ? "ram" : "bus";
  auto &data = r["data"] = nlohmann::json::array();
  if (raw) {
    uint8_t *ramPtr = cpu->getRamPtr();
    for (uint32_t i = 0; i < len; i++) {
      data.push_back(ramPtr[(addr + i) & 0xffff]);
    }
  } else {
    for (uint32_t i = 0; i < len; i++) {
      data.push_back(cpu->peekMem(static_cast<uint16_t>(addr + i)));
    }
  }
  return r.dump();
}

std::string Debugger::handleMemoryWrite(const std::string &args) {
  Suppress suppress(*this);
  nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
  uint32_t addr = j.value("addr", 0u);
  bool raw = j.value("raw", false);
  if (!j.contains("data") || !j["data"].is_array()) {
    throw std::runtime_error("missing data array");
  }
  const auto &data = j["data"];
  if (addr > 0xffff) {
    throw std::runtime_error("addr out of range (0x0000-0xffff)");
  }
  if (addr + data.size() > 0x10000) {
    throw std::runtime_error("data does not fit into memory");
  }
  uint8_t *ramPtr = cpu->getRamPtr();
  for (size_t i = 0; i < data.size(); i++) {
    uint8_t val = data[i].get<uint8_t>();
    if (raw) {
      ramPtr[(addr + i) & 0xffff] = val;
    } else {
      cpu->setMem(static_cast<uint16_t>(addr + i), val);
    }
  }
  nlohmann::json r;
  r["ok"] = true;
  r["addr"] = addr;
  r["len"] = data.size();
  r["mode"] = raw ? "ram" : "bus";
  return r.dump();
}

std::string Debugger::handleDisassemble(const std::string &args) {
  Suppress suppress(*this);
  nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
  uint32_t addr = j.value("addr", 0u);
  uint32_t count = j.value("count", 10u);
  if (count > 256) {
    count = 256;
  }
  nlohmann::json r;
  auto &list = r["instructions"] = nlohmann::json::array();
  uint16_t pc = static_cast<uint16_t>(addr);
  for (uint32_t i = 0; i < count; i++) {
    nlohmann::json ins;
    ins["addr"] = pc;
    ins["text"] = disassemble(pc);
    list.push_back(ins);
    uint8_t op = cpu->peekMem(pc);
    char mnemonic[16];
    uint8_t mode = IMP;
    decodeOpcodeName(cpu->getOpcodeName(op), mnemonic, sizeof(mnemonic), mode);
    pc = static_cast<uint16_t>(pc + operandLength(mode));
  }
  return r.dump();
}

std::string Debugger::handleTraceRead(const std::string &args) {
  Suppress suppress(*this);
  nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
  uint32_t count = j.value("count", 64u);
  if (count > TRACE_SIZE) {
    count = TRACE_SIZE;
  }
  if (count > traceTotal) {
    count = traceTotal;
  }
  nlohmann::json r;
  r["total"] = traceTotal;
  r["count"] = count;
  auto &list = r["entries"] = nlohmann::json::array();
  for (uint32_t i = 0; i < count; i++) {
    uint16_t idx = static_cast<uint16_t>((traceNext + TRACE_SIZE - count + i) %
                                         TRACE_SIZE);
    const TraceEntry &e = trace[idx];
    nlohmann::json entry;
    entry["addr"] = e.addr;
    entry["cyc"] = e.cyc;
    entry["disasm"] = disassemble(e.addr);
    entry["a"] = e.a;
    entry["x"] = e.x;
    entry["y"] = e.y;
    entry["sp"] = e.sp;
    entry["sr"] = e.sr;
    list.push_back(entry);
  }
  return r.dump();
}

std::string Debugger::handleBreakpointAdd(const std::string &args) {
  nlohmann::json j = nlohmann::json::parse(args.empty() ? "{}" : args);
  std::string type = j.at("type").get<std::string>();
  BreakType bt;
  if (type == "pc") {
    bt = BreakType::PC;
  } else if (type == "read") {
    bt = BreakType::MEMREAD;
  } else if (type == "write") {
    bt = BreakType::MEMWRITE;
  } else if (type == "raster") {
    bt = BreakType::RASTER;
  } else {
    throw std::runtime_error("unknown breakpoint type: " + type);
  }
  uint32_t value = j.at("value").get<uint32_t>();
  if (bt == BreakType::RASTER && value > 312) {
    throw std::runtime_error("rasterline out of range (0-312)");
  }
  if (bt != BreakType::RASTER && value > 0xffff) {
    throw std::runtime_error("address out of range (0x0000-0xffff)");
  }
  int id = addBreakpoint(bt, static_cast<uint16_t>(value), false);
  if (id < 0) {
    throw std::runtime_error("too many breakpoints");
  }
  nlohmann::json r;
  r["ok"] = true;
  r["id"] = id;
  return r.dump();
}

std::string Debugger::handleBreakpointList() {
  nlohmann::json r;
  auto &list = r["breakpoints"] = nlohmann::json::array();
  for (const Breakpoint &bp : breakpoints) {
    nlohmann::json e;
    e["id"] = bp.id;
    switch (bp.type) {
    case BreakType::PC:
      e["type"] = "pc";
      break;
    case BreakType::MEMREAD:
      e["type"] = "read";
      break;
    case BreakType::MEMWRITE:
      e["type"] = "write";
      break;
    case BreakType::RASTER:
      e["type"] = "raster";
      break;
    }
    e["value"] = bp.addr;
    e["temporary"] = bp.temp;
    list.push_back(e);
  }
  return r.dump();
}

std::string Debugger::handleSnapshotSave() {
  replyData = cpu->snapshot.exportState(cpu);
  if (replyData.empty()) {
    throw std::runtime_error("this build cannot save snapshots");
  }
  nlohmann::json r;
  r["ok"] = true;
  r["length"] = replyData.size();
  return r.dump();
}

std::string Debugger::handleSnapshotLoad(const std::string &blob) {
  if (!cpu->snapshot.importState(cpu, blob)) {
    throw std::runtime_error(
        "not a snapshot made by this emulator, or the checksum does not match");
  }
  // The trace and the pending instruction belong to the old timeline.
  traceNext = 0;
  traceTotal = 0;
  pendingValid = false;
  watchHit = false;
  nlohmann::json r;
  r["ok"] = true;
  r["pc"] = cpu->getPC();
  return r.dump();
}

std::string Debugger::handleScreenText() {
  Suppress suppress(*this);
  nlohmann::json j;
  j["cols"] = 40;
  j["rows"] = 25;
  j["screenmemstart"] = cpu->vic.screenmemstart;

  uint8_t d011 = cpu->vic.vicreg[0x11];
  uint8_t d016 = cpu->vic.vicreg[0x16];
  bool bitmapMode = (d011 & 0x20) != 0;
  bool extendedColor = (d011 & 0x40) != 0;
  bool multiColor = (d016 & 0x10) != 0;
  const char *mode = "text";
  if (bitmapMode && multiColor) {
    mode = "multicolor_bitmap";
  } else if (bitmapMode) {
    mode = "bitmap";
  } else if (extendedColor) {
    mode = "extended_color_text";
  } else if (multiColor) {
    mode = "multicolor_text";
  }
  j["mode"] = mode;

  // The screen matrix lives in the RAM of the selected VIC bank, not
  // necessarily at $0400, and it is not reached through the CPU's memory map.
  uint16_t base = cpu->vic.screenmemstart;
  uint8_t *ramPtr = cpu->getRamPtr();

  auto &chars = j["chars"] = nlohmann::json::array();
  auto &colors = j["colors"] = nlohmann::json::array();
  for (int row = 0; row < 25; row++) {
    auto charRow = nlohmann::json::array();
    auto colorRow = nlohmann::json::array();
    for (int col = 0; col < 40; col++) {
      int idx = row * 40 + col;
      charRow.push_back(ramPtr[(base + idx) & 0xffff]);
      colorRow.push_back(cpu->vic.colormap[idx] & 0x0f);
    }
    chars.push_back(charRow);
    colors.push_back(colorRow);
  }
  if (bitmapMode) {
    j["note"] = "the VIC is in a bitmap mode, chars is the raw bitmap data";
  }
  return j.dump();
}

std::string Debugger::handleScreenBitmap() {
  // 320x200 bytes, one C64 colour index per pixel.
  replyData.assign(reinterpret_cast<const char *>(cpu->vic.getBitmap()), 64000);
  nlohmann::json r;
  r["ok"] = true;
  r["width"] = 320;
  r["height"] = 200;
  return r.dump();
}

// ---------------------------------------------------------------------------
// REST thread
// ---------------------------------------------------------------------------

Debugger::Reply Debugger::call(const std::string &op, const std::string &args,
                               int timeoutMs) {
  Reply reply;
  std::unique_lock<std::mutex> lock(mtx);
  if (!cv.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                   [this] { return !requestPending; })) {
    reply.error = "emulator did not accept the request in time";
    return reply;
  }
  requestOp = op;
  requestArgs = args;
  requestDone = false;
  requestPending = true;
  requestFlag.store(true, std::memory_order_release);
  if (!cv.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                   [this] { return requestDone; })) {
    requestPending = false;
    reply.error = "timeout while waiting for the emulator";
    return reply;
  }
  reply.ok = replyError.empty();
  reply.json = replyJson;
  reply.data = replyData;
  reply.error = replyError;
  requestPending = false;
  return reply;
}

#endif // USE_DEBUGGER
