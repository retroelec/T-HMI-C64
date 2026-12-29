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
#ifndef ROMSET_H
#define ROMSET_H

#include "fs/FileDriver.h"
#include <cstdint>
#include <memory>
#include <string>

/**
 * @brief The C64 ROM images the emulator runs with.
 *
 * The original ROMs are not part of this project. They have to be provided as
 * binary files in the roms/ directory; an image that is missing there is
 * replaced by the free MEGA65 "open-roms" (see src/roms/open/README.md), which
 * boots and runs machine code programs but has only a very limited BASIC.
 */
class RomSet {
public:
  enum class Image { BASIC, KERNAL, CHARSET, DOS1541 };

  // Directory with the provided ROMs, relative to the file system root (the
  // driver prepends "/" on the boards with an SD card).
  static constexpr const char *DIR = "roms/";

  static constexpr uint32_t BASIC_SIZE = 8192;
  static constexpr uint32_t KERNAL_SIZE = 8192;
  static constexpr uint32_t CHARSET_SIZE = 4096;
  static constexpr uint32_t DOS1541_SIZE = 16384;

  static RomSet &get();

  /**
   * @brief Changes where the ROMs are looked for.
   *
   * Only the host side tests use this: they run in their own directory and
   * find the ROMs one level up.
   */
  void setDirectory(const char *newdir) { dir = newdir; }

  /**
   * @brief Reads roms/kernal.bin, roms/basic.bin and roms/chargen.bin.
   *
   * Has to be called once, after the file system is up. An image that is not
   * there, cannot be allocated or has the wrong size is taken from the ones
   * that were compiled into the firmware, and if there are none, from the
   * replacement. An image read from the card is patched in the RAM copy so
   * that the floppy hooks work (see patchKernal); the one that was compiled
   * into the firmware is patched when it is built.
   */
  void load(FileDriver &fs);

  /** @brief 8 KB BASIC, never null. */
  const uint8_t *basic() const { return basicrom; }
  /** @brief 8 KB KERNAL, never null. */
  const uint8_t *kernal() const { return kernalrom; }
  /** @brief 4 KB character generator, never null. */
  const uint8_t *charset() const { return charsetrom; }

  /**
   * @brief 16 KB drive ROM, or nullptr when it is not available.
   *
   * The drive ROM is only needed for user code that runs inside the drive, so
   * it is read on the first call instead of at startup. That keeps the memory
   * free on the boards without PSRAM as long as no d64 program uses it.
   */
  const uint8_t *dos1541(FileDriver &fs);

  /**
   * @brief True when the KERNAL in use carries the BRKs the floppy hooks need,
   * i.e. when it is the original one.
   */
  bool floppyHooksUsable() const { return hooksUsable; }

private:
  RomSet();

  /**
   * @brief Reads one ROM into RAM and points @p target at the copy.
   *
   * Leaves @p target null when the image is not there, has the wrong size or
   * does not fit into the memory.
   */
  void readImage(FileDriver &fs, Image image, std::unique_ptr<uint8_t[]> &buf,
                 const uint8_t *&target);
  /**
   * @brief Uses the image that was compiled into the firmware, if there is one.
   *
   * Without a prepared file system (the boards without an SD card) or without
   * the files on it, this is where the ROMs come from; scripts/embed_roms.py
   * writes them when the firmware is built with roms/ filled.
   * Falls back to the replacement ROMs when nothing was compiled in.
   */
  void fallback(Image image, const std::string &reason,
                std::unique_ptr<uint8_t[]> &buf, const uint8_t *&target);
  /** Logs that an image falls back to the replacement. */
  void useReplacement(Image image, const std::string &reason);
  /**
   * @brief Prepares a writable KERNAL image for the floppy hooks.
   *
   * Replaces the SEI at the entry points of IECIN, IECOUT and WaitForClock
   * with a BRK, so that the emulator can answer these calls itself. Only done
   * when the image really is the original KERNAL: at every one of the three
   * addresses the expected opcode has to be there, otherwise nothing is
   * written and the hooks stay inactive.
   *
   * @return true when the image carries the hooks and they work.
   */
  static bool patchKernal(uint8_t *image);

  std::unique_ptr<uint8_t[]> basicBuf;
  std::unique_ptr<uint8_t[]> kernalBuf;
  std::unique_ptr<uint8_t[]> charsetBuf;
  std::unique_ptr<uint8_t[]> dos1541Buf;

  // what the emulator reads: either the provided image or the replacement
  const uint8_t *basicrom;
  const uint8_t *kernalrom;
  const uint8_t *charsetrom;
  const uint8_t *dos1541rom;

  const char *dir = DIR;

  bool loaded = false;
  bool dos1541Read = false;
  bool hooksUsable = false;
};

#endif // ROMSET_H
