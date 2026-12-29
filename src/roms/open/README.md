# MEGA65 open-roms

`src/roms/open/OpenRoms.cpp` contains the byte arrays of the prebuilt images of
the [MEGA65 open-roms](https://github.com/MEGA65/open-roms) project. They are a
free, from scratch reimplementation of the C64 ROMs, not a copy of them, and
they are only used when no C64 ROMs are provided in `roms/`.

| array              | upstream file              | size | sha256 (first 16)  |
| ------------------ | -------------------------- | ---- | ------------------ |
| `openroms_kernal`  | `bin/kernal_generic.rom`   | 8192 | `88e86ed3d0c710ed` |
| `openroms_basic`   | `bin/basic_generic.rom`    | 8192 | `54a1464b4b27c9dc` |
| `openroms_chargen` | `bin/chargen_openroms.rom` | 4096 | `5e3451466841b93d` |

The full sha256 values are in the header of `OpenRoms.cpp`. The files were
taken from the `master` branch of the upstream repository in December 2026.

Notes from the upstream project:

- The BASIC and the KERNAL belong together; images of different builds or
  platforms must not be mixed. The CHARGEN on the other hand is
  interchangeable.
- The generic build uses the 50K memory model (it uses the RAM under the BASIC
  ROM), which the emulator supports.
- BASIC is far from complete: most BASIC commands, integer/float variables and
  the expression handling are missing. `PRINT 2+2` and `LOAD"name",8` are
  answered with an error, machine code programs run normally.

To update the arrays, download the three files from
`https://raw.githubusercontent.com/MEGA65/open-roms/master/bin/` and turn them
into the array form used in `OpenRoms.cpp` (12 bytes per line, one array per
file), then update the sizes and hashes in `OpenRoms.cpp` and in this file.

## License

The ROM images are dual licensed GPL-3.0+ / LGPL-3.0+; the project is under
GPL-3.0+ as well, so the LGPL-3.0 variant applies here. The license text is in
`LICENSE.LGPL-3.0.txt`.

Copyright (C) 2019 Paul Gardner-Stephen, 2019-2021 Roman Standzikowski
(FeralChild64) and the other contributors of the open-roms project. The PXL
font (not used here, this is the open-roms character set) was created by
Retrofan.
