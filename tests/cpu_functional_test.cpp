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

/*
 Runs the emulated 6502 against Klaus Dormann's functional test suite.

     make test

 The suite is the standard way to check a 6502: it walks every documented
 opcode and addressing mode, the flag behaviour of each, and decimal mode
 arithmetic, trapping on the spot when something is wrong. It is a 64 KB image
 that is loaded at $0000, entered at $0400 and, once every test has passed,
 ends in a self-jump at $3469. A failure ends in a self-jump at some other
 address, so the trap address tells pass from fail.

 The test image is Copyright (C) 2012-2015 Klaus Dormann, distributed under
 the GNU General Public License version 3 or later, the same licence as this
 project. See tests/README.md for where it comes from.
*/

#include <cstdio>
#include <cstring>
#include <string>

#include "TestCpu.h"

// Where the image is loaded, where execution starts, and the address the suite
// spins on once every test has passed. All three come from the assembler
// listing that ships with the suite.
static const uint16_t TEST_LOAD_ADDR = 0x0000;
static const uint16_t TEST_START_ADDR = 0x0400;
static const uint16_t TEST_SUCCESS_ADDR = 0x3469;

// The suite runs tens of millions of instructions. This is generous enough to
// finish and small enough to notice a runaway.
static const long MAX_INSTRUCTIONS = 500L * 1000L * 1000L;

static int checks = 0;
static int failures = 0;

#define CHECK(cond, ...)                                                       \
  do {                                                                         \
    checks++;                                                                  \
    if (!(cond)) {                                                             \
      failures++;                                                              \
      printf("  FAIL %s:%d: ", __FILE__, __LINE__);                            \
      printf(__VA_ARGS__);                                                     \
      printf("\n");                                                            \
    }                                                                          \
  } while (0)

// Reads the whole image into RAM starting at TEST_LOAD_ADDR.
static bool loadImage(TestCpu &cpu, const std::string &path) {
  FILE *f = fopen(path.c_str(), "rb");
  if (f == nullptr) {
    return false;
  }
  size_t total =
      fread(cpu.mem + TEST_LOAD_ADDR, 1, sizeof(cpu.mem) - TEST_LOAD_ADDR, f);
  fclose(f);
  return total > 0;
}

int main(int argc, char **argv) {
  std::string path = (argc > 1) ? argv[1] : "6502_functional_test.bin";

  printf("6502: Klaus Dormann functional test suite\n");

  TestCpu cpu;
  if (!loadImage(cpu, path)) {
    printf("  FAIL: cannot read %s\n", path.c_str());
    printf("        the suite is vendored next to this test, run the test "
           "from the tests directory\n");
    return 1;
  }

  cpu.begin(TEST_START_ADDR);

  long executed = 0;
  uint16_t trapAt = 0;
  bool trapped = false;

  while (executed < MAX_INSTRUCTIONS) {
    uint16_t at = cpu.step();
    executed++;

    // Every trap in the suite, pass or fail, is a jump to itself.
    if (cpu.currentPc() == at) {
      trapAt = at;
      trapped = true;
      break;
    }
    if (cpu.isHalted()) {
      printf("  FAIL: hit an illegal opcode at $%04x after %ld instructions\n",
             at, executed);
      return 1;
    }
  }

  if (!trapped) {
    printf("  FAIL: ran %ld instructions without reaching a trap\n", executed);
    printf("        the suite never finished, so something is looping\n");
    return 1;
  }

  checks++;
  if (trapAt == TEST_SUCCESS_ADDR) {
    printf("  passed, %ld instructions executed\n", executed);
  } else {
    failures++;
    printf("  FAIL: trapped at $%04x after %ld instructions\n", trapAt,
           executed);
    printf("        that address is where the suite gave up; look it up in\n");
    printf("        6502_functional_test.lst to see which test failed\n");
  }

  printf("\n%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
