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
#ifndef SNAPSHOT_H
#define SNAPSHOT_H

#include "Config.h"
#include <cstdint>
#include <string>

class C64Sys; // forward declaration

/**
 * @brief Save and restore a full emulator snapshot.
 *
 * Captures RAM, colour RAM, CPU registers and flags, VIC, CIA and SID state.
 * Only active when USE_SNAPSHOT is defined (desktop builds); on the boards
 * the functions are empty stubs.
 */
class Snapshot {
public:
  /** Save the current state into the internal buffer. */
  void save(C64Sys *cpu);

  /** Restore the state from the internal buffer. */
  void load(C64Sys *cpu);

  /**
   * @brief Serializes the current state into a versioned binary blob.
   *
   * The layout is documented in doc/REST-API.md. The 1541 emulation is not
   * part of it: the blob holds the machine the CPU sees, not the drive.
   */
  std::string exportState(C64Sys *cpu);

  /**
   * @brief Restores a state written by exportState().
   *
   * @return false if the blob is not a snapshot or is corrupted (bad magic,
   * unknown version or checksum mismatch); the emulator is left untouched then.
   */
  bool importState(C64Sys *cpu, const std::string &blob);

private:
#ifdef USE_SNAPSHOT
  std::string blob;
#endif // USE_SNAPSHOT
};

#endif // SNAPSHOT_H
