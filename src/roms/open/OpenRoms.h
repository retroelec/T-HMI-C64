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
#ifndef OPENROMS_H
#define OPENROMS_H

#include <cstdint>

// Free replacement for the C64 ROMs: the prebuilt MEGA65 "open-roms" images
// (LGPL-3.0+). See src/roms/open/README.md for the origin and the license.
extern const uint8_t openroms_kernal[];
extern const uint8_t openroms_basic[];
extern const uint8_t openroms_chargen[];

static constexpr uint16_t OPENROMS_KERNAL_SIZE = 8192;
static constexpr uint16_t OPENROMS_BASIC_SIZE = 8192;
static constexpr uint16_t OPENROMS_CHARGEN_SIZE = 4096;

#endif // OPENROMS_H
