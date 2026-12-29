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
#ifndef HOOKS_H
#define HOOKS_H

#include <cstdint>

class C64Sys; // forward declaration

class Hooks {
public:
  // Entry points of the KERNAL routines the emulator answers itself. Only the
  // original KERNAL has them at these addresses (RomSet looks for the SEI that
  // stands there), so the hooks are only armed when it was detected.
  static const uint16_t IECINHOOK = 0xee13;
  static const uint16_t IECOUTHOOK = 0xed40;
  static const uint16_t IECWAIT4CLKHOOK = 0xedcc;

private:
  uint8_t *ram;
  C64Sys *cpu;
  bool active = false;

public:
  void init(uint8_t *ram, C64Sys *cpu);
  /** Enables the hooks; RomSet::floppyHooksUsable() says whether they fit. */
  void setActive(bool on) { active = on; }

  /**
   * @brief Answers a call to one of the KERNAL routines the emulator handles.
   *
   * The KERNAL image the emulator runs has a BRK at the entry points of
   * IECIN, IECOUT and WaitForClock, so this is called from cmd6502brk() with
   * the pc that follows the BRK. Sets the pc to where the KERNAL routine would
   * have continued, so the bus code at that address never runs.
   *
   * @return true when the call was answered, false for every other BRK.
   */
  bool handlehooks(uint16_t pc);
};

#endif // HOOKS_H
