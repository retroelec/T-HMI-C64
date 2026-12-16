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
#ifndef DEBUGGER_H
#define DEBUGGER_H

// Config.h requires a platform macro, so include it only when one is present
// (see the same guard in CPU6502.h).
#if defined(PLATFORM_LINUX) || defined(_WIN32) || defined(ESP_PLATFORM)
#include "Config.h"
#endif

#ifdef USE_DEBUGGER

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

class C64Sys; // forward declaration

/**
 * @brief Desktop-only debugger (instruction trace, single step, breakpoints,
 * disassembler) and the thread bridge used by the REST API.
 *
 * The emulator runs the CPU in its own thread, the REST API server in another
 * one. Debug state must therefore only ever be touched by the emulator thread:
 * the REST thread submits a request (call()) and the emulator thread executes
 * it at the next instruction boundary (beforeInstruction()) or while it is
 * frozen (pollEmulatorSide()).
 *
 * All of this is compiled out on the ESP32 builds (see USE_DEBUGGER in
 * Config.h), so the instruction loop stays free of debug overhead there.
 */
class Debugger {
public:
  enum class BreakType : uint8_t {
    PC = 0,
    MEMREAD = 1,
    MEMWRITE = 2,
    RASTER = 3
  };

  enum class HaltReason : uint8_t {
    NONE = 0,
    MANUAL = 1,
    STEP = 2,
    BREAKPOINT = 3,
    WATCHPOINT = 4,
    FRAMES = 5,
  };

  struct Breakpoint {
    int id;
    BreakType type;
    uint16_t addr;
    bool temp; // removed automatically when hit (used by run-until)
  };

  struct TraceEntry {
    uint32_t cyc;     // cycle counter at the start of the instruction
    uint16_t addr;    // opcode address
    uint8_t len;      // instruction length in bytes
    uint8_t bytes[3]; // raw instruction bytes
    uint8_t a;
    uint8_t x;
    uint8_t y;
    uint8_t sp;
    uint8_t sr; // registers *after* the instruction
  };

  // Number of instructions kept in the trace ring buffer (~64 KB).
  static const uint16_t TRACE_SIZE = 4096;
  // Maximum number of breakpoints.
  static const uint16_t MAX_BREAKPOINTS = 32;

  /** Result of a REST request, served by the emulator thread. */
  struct Reply {
    bool ok = false;
    std::string json;
    // Raw bytes for the endpoints that answer with binary data (screen
    // bitmap, snapshot download).
    std::string data;
    std::string error;
  };

  /** RAII helper: suppresses watchpoint checks for the debugger's own reads. */
  class Suppress {
  public:
    explicit Suppress(Debugger &d) : dbg(d) { dbg.suppressCnt++; }
    ~Suppress() { dbg.suppressCnt--; }
    Suppress(const Suppress &) = delete;
    Suppress &operator=(const Suppress &) = delete;

  private:
    Debugger &dbg;
  };

  Debugger() = default;

  /** Connects the debugger to the emulator instance (called once). */
  void attach(C64Sys *cpu) { this->cpu = cpu; }

  /** Clears trace and halt state, keeps breakpoints. */
  void reset();

  // ----- emulator thread -----

  /**
   * @brief Instruction boundary hook, called before an instruction is
   * executed. pc points to the opcode that is about to be fetched.
   *
   * @return false if the CPU must not execute the instruction (halted).
   */
  bool beforeInstruction(uint16_t opcodeAddr);

  /** Serves a pending REST request. Cheap if there is none. */
  void pollEmulatorSide();

  /** Reports a memory access for read/write watchpoints. */
  void memAccess(uint16_t addr, bool write);

  /** True if a read/write watchpoint is active (cheap hot path check). */
  bool watchActive() const {
    return watchActiveFlag.load(std::memory_order_relaxed);
  }

  bool isHalted() const { return halted.load(std::memory_order_acquire); }

  /** Name of the current halt reason, for the status endpoint. */
  const char *haltReasonName() const;

  // ----- REST thread -----

  /**
   * @brief Submits a request to the emulator thread and waits for the result.
   *
   * @param op     operation name, see handle() in Debugger.cpp
   * @param args   JSON object with the arguments (may be empty)
   * @param timeoutMs maximum time to wait for the emulator thread
   */
  Reply call(const std::string &op, const std::string &args,
             int timeoutMs = 3000);

  // ----- helpers (usable from both sides, read only) -----

  /** Disassembles the instruction at addr (side-effect free memory read). */
  std::string disassemble(uint16_t addr);

private:
  C64Sys *cpu = nullptr;

  // --- instruction trace ---
  TraceEntry trace[TRACE_SIZE];
  uint16_t traceNext = 0;
  uint32_t traceTotal = 0;
  TraceEntry pending;
  bool pendingValid = false;

  // --- breakpoints ---
  std::vector<Breakpoint> breakpoints;
  int nextBreakpointId = 1;
  std::atomic<bool> watchActiveFlag{false};
  std::atomic<int> suppressCnt{0};

  // --- halt / step control (emulator thread only) ---
  std::atomic<bool> halted{false};
  HaltReason haltReason = HaltReason::NONE;
  long stepRemaining = 0;
  // Frames still to run for the run-frames request, counted by rasterline
  // wraps so that the frame length does not have to be known here.
  long framesRemaining = 0;
  uint16_t framesPrevRaster = 0;
  bool haltAfterThis = false;
  bool watchHit = false;
  uint16_t watchAddr = 0;
  bool watchWasWrite = false;
  uint16_t fetchAddr = 0;
  int lastBpHitId = 0;
  uint16_t lastBpHitAddr = 0;
  uint16_t lastHookRaster = 0xffff;
  bool rasterHaltSuppressed = false;

  void startTraceEntry(uint16_t opcodeAddr);
  void finalizeTraceEntry();
  bool matchesBreakpoint(uint16_t opcodeAddr, HaltReason &reason,
                         uint16_t &addr);
  void doHalt(HaltReason reason);
  int addBreakpoint(BreakType type, uint16_t addr, bool temp = false);
  void removeBreakpoint(int id);
  void clearBreakpoints();
  void updateWatchFlag();

  std::string handle(const std::string &op, const std::string &args);
  std::string handleState();
  std::string handleRegisterSet(const std::string &args);
  std::string handleMemoryRead(const std::string &args);
  std::string handleMemoryWrite(const std::string &args);
  std::string handleDisassemble(const std::string &args);
  std::string handleTraceRead(const std::string &args);
  std::string handleBreakpointAdd(const std::string &args);
  std::string handleBreakpointList();
  std::string handleSnapshotSave();
  std::string handleSnapshotLoad(const std::string &blob);
  std::string handleScreenText();
  std::string handleScreenBitmap();

  // --- request/response channel ---
  std::mutex mtx;
  std::condition_variable cv;
  bool requestPending = false;
  bool requestDone = false;
  std::string requestOp;
  std::string requestArgs;
  std::string replyJson;
  std::string replyData;
  std::string replyError;
  std::atomic<bool> requestFlag{false};
};

#endif // USE_DEBUGGER

#endif // DEBUGGER_H
