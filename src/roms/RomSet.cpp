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
#include "RomSet.h"

#include "Hooks.h"
#include "open/OpenRoms.h"
#include "platform/PlatformManager.h"
#include <new>
#include <string>

// scripts/embed_roms.py writes this header when the ROMs are in roms/ while
// the firmware is built. The boards without a file system cannot read the ROMs
// at runtime, so this is the way they get them.
#if defined(__has_include)
#if __has_include("local_roms_generated.h")
#include "local_roms_generated.h"
#define ROMS_COMPILED_IN 1
#endif
#endif

static const char *TAG = "RomSet";

// The KERNAL starts the IEC routines by disabling the interrupts. Turning that
// SEI into a BRK lets the emulator answer the call itself (Hooks) instead of
// waiting for a serial bus that is not there. Only the original KERNAL has all
// three of them at the expected addresses, so they double as a signature.
static const uint16_t HOOKADDRS[] = {Hooks::IECOUTHOOK, Hooks::IECWAIT4CLKHOOK,
                                     Hooks::IECINHOOK};
static const uint8_t HOOKSEI = 0x78;
static const uint8_t HOOKBRK = 0x00;

static const char *imageFile(RomSet::Image image) {
  switch (image) {
  case RomSet::Image::BASIC:
    return "basic.bin";
  case RomSet::Image::KERNAL:
    return "kernal.bin";
  case RomSet::Image::CHARSET:
    return "chargen.bin";
  case RomSet::Image::DOS1541:
    return "1541.bin";
  }
  return "rom.bin";
}

static uint32_t imageSize(RomSet::Image image) {
  switch (image) {
  case RomSet::Image::BASIC:
    return RomSet::BASIC_SIZE;
  case RomSet::Image::KERNAL:
    return RomSet::KERNAL_SIZE;
  case RomSet::Image::CHARSET:
    return RomSet::CHARSET_SIZE;
  case RomSet::Image::DOS1541:
    return RomSet::DOS1541_SIZE;
  }
  return 0;
}

// True when the KERNAL that was compiled into the firmware already carries the
// BRKs the floppy hooks need (scripts/embed_roms.py wrote them).
static bool compiledKernalPatched() {
#ifdef LOCAL_ROM_KERNAL_PATCHED
  return true;
#else
  return false;
#endif
}

// The image that was compiled into the firmware, or null if there is none.
static const uint8_t *compiledImage(RomSet::Image image, uint32_t &size) {
#ifdef ROMS_COMPILED_IN
#ifdef LOCAL_ROM_BASIC
  if (image == RomSet::Image::BASIC) {
    size = LOCAL_ROM_BASIC_SIZE;
    return local_roms_basic;
  }
#endif
#ifdef LOCAL_ROM_KERNAL
  if (image == RomSet::Image::KERNAL) {
    size = LOCAL_ROM_KERNAL_SIZE;
    return local_roms_kernal;
  }
#endif
#ifdef LOCAL_ROM_CHARGEN
  if (image == RomSet::Image::CHARSET) {
    size = LOCAL_ROM_CHARGEN_SIZE;
    return local_roms_chargen;
  }
#endif
#ifdef LOCAL_ROM_1541
  if (image == RomSet::Image::DOS1541) {
    size = LOCAL_ROM_1541_SIZE;
    return local_roms_1541;
  }
#endif
#endif
  return nullptr;
}

RomSet::RomSet()
    : basicrom(openroms_basic), kernalrom(openroms_kernal),
      charsetrom(openroms_chargen), dos1541rom(nullptr) {}

RomSet &RomSet::get() {
  static RomSet instance;
  return instance;
}

void RomSet::useReplacement(Image image, const std::string &reason) {
  // there is no free replacement for the drive ROM, so it simply stays absent
  if (image == Image::DOS1541) {
    return;
  }
  PlatformManager::getInstance().log(LOG_INFO, TAG,
                                     "roms: %s <- open-roms (%s)",
                                     imageFile(image), reason.c_str());
}

void RomSet::fallback(Image image, const std::string &reason,
                      std::unique_ptr<uint8_t[]> &buf, const uint8_t *&target) {
  uint32_t size = 0;
  const uint8_t *image_data = compiledImage(image, size);
  if (image_data != nullptr) {
    target = image_data;
    PlatformManager::getInstance().log(
        LOG_INFO, TAG, "roms: %s <- build (compiled in, %u bytes, %s)",
        imageFile(image), size, reason.c_str());
    return;
  }
  useReplacement(image, reason);
}

void RomSet::readImage(FileDriver &fs, Image image,
                       std::unique_ptr<uint8_t[]> &buf,
                       const uint8_t *&target) {
  const std::string path = std::string(dir) + imageFile(image);
  const uint32_t expectedSize = imageSize(image);
  // Do not even open it when the copy cannot fit with room to spare: the CYD
  // (no PSRAM) has less than 8 KB in its largest free block, so every ROM on
  // its card would only be tried and rejected. Half of the free block stays
  // free for the emulator.
  if (PlatformManager::getInstance().getLargestFreeBlock() <
      2 * static_cast<size_t>(expectedSize)) {
    fallback(image, "no room for the copy", buf, target);
    return;
  }
  if (!fs.open(path, "rb")) {
    fallback(image, "not found", buf, target);
    return;
  }
  if (fs.size() != static_cast<int64_t>(expectedSize)) {
    PlatformManager::getInstance().log(
        LOG_WARN, TAG,
        "roms: %s has %lld bytes, want %u, using the open-roms instead",
        path.c_str(), static_cast<long long>(fs.size()), expectedSize);
    fs.close();
    fallback(image, "wrong size", buf, target);
    return;
  }
  std::unique_ptr<uint8_t[]> image_data(new (std::nothrow)
                                            uint8_t[expectedSize]);
  if (!image_data) {
    fs.close();
    PlatformManager::getInstance().log(
        LOG_ERROR, TAG, "roms: no memory for %s, too big", path.c_str());
    fallback(image, "out of memory", buf, target);
    return;
  }
  const size_t numread = fs.read(image_data.get(), expectedSize);
  fs.close();
  if (numread != expectedSize) {
    PlatformManager::getInstance().log(
        LOG_ERROR, TAG, "roms: could only read %u of %u bytes of %s",
        static_cast<unsigned>(numread), expectedSize, path.c_str());
    fallback(image, "read error", buf, target);
    return;
  }
  PlatformManager::getInstance().log(LOG_INFO, TAG, "roms: %s <- %s (%u bytes)",
                                     imageFile(image), path.c_str(),
                                     static_cast<unsigned>(numread));
  buf = std::move(image_data);
  target = buf.get();
}

void RomSet::load(FileDriver &fs) {
  if (loaded) {
    return;
  }
  loaded = true;
  readImage(fs, Image::BASIC, basicBuf, basicrom);
  readImage(fs, Image::KERNAL, kernalBuf, kernalrom);
  readImage(fs, Image::CHARSET, charsetBuf, charsetrom);
  if (kernalBuf) {
    // read from the card: patch the RAM copy, the file stays untouched
    hooksUsable = patchKernal(kernalBuf.get());
  } else if (compiledKernalPatched()) {
    // the image was built with the BRKs already in it, see embed_roms.py
    hooksUsable = true;
    PlatformManager::getInstance().log(
        LOG_INFO, TAG,
        "roms: floppy hooks active (the built-in KERNAL is patched)");
  } else {
    PlatformManager::getInstance().log(
        LOG_INFO, TAG,
        "roms: floppy hooks inactive (the open-roms kernal has no IEC entry "
        "points)");
  }
}

bool RomSet::patchKernal(uint8_t *image) {
  for (uint16_t addr : HOOKADDRS) {
    if (image[addr - 0xe000] != HOOKSEI) {
      PlatformManager::getInstance().log(
          LOG_WARN, TAG,
          "roms: the kernal is not the original one ($%04x is $%02x, want "
          "$%02x), the floppy hooks stay inactive",
          addr, image[addr - 0xe000], HOOKSEI);
      return false;
    }
  }
  for (uint16_t addr : HOOKADDRS) {
    image[addr - 0xe000] = HOOKBRK;
  }
  PlatformManager::getInstance().log(
      LOG_INFO, TAG,
      "roms: floppy hooks active (the kernal was patched in RAM)");
  return true;
}

const uint8_t *RomSet::dos1541(FileDriver &fs) {
  if (!dos1541Read) {
    dos1541Read = true;
    readImage(fs, Image::DOS1541, dos1541Buf, dos1541rom);
    if (dos1541rom == nullptr) {
      PlatformManager::getInstance().log(
          LOG_WARN, TAG,
          "roms: no 1541 ROM, code that runs inside the drive is disabled");
    }
  }
  return dos1541rom;
}
