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
 Runs the emulated 6502 against the single step tests from
 SingleStepTests/65x02.

     make test

 The same program runs any corpus produced by tools/gen_65x02_subset.py:

   65x02_undocumented.bin  105 undocumented opcodes, including the 12
                           JAM/HLT slots and the undocumented NOPs. Klaus
                           Dormann's suite next door only walks the documented
                           ones, but C64 software and the fast loaders in
                           particular lean on these constantly.

   65x02_documented.bin    the 151 documented opcodes. Their results are
                           already covered by Dormann's suite, but it never
                           checks how many cycles an instruction takes, which
                           is what this corpus adds.

 Each case describes one instruction: the state before, the state after, the
 touched memory cells and the cycle count. The corpora are sampled subsets so
 the test runs offline without a JSON parser.

 Every case must match: the expected state is checked field by field, along
 with every memory cell the case says is touched and the cycle count.

 65x02 is MIT licensed, Copyright (c) 2024 Thomas Harte et al.
*/

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "TestCpu.h"

static const uint8_t MAGIC[4] = {'6', 'X', '0', '2'};
static const uint8_t EXPECTED_VERSION = 2;

// Status bits 4 (break) and 5 (unused) are not real flags. 65x02 sets them
// inconsistently in its expected output, so they are masked away.
static const uint8_t P_MASK = 0xCF;

// Print at most this many individual mismatches, the summary covers the rest.
static const int MAX_PRINTED = 20;

// The 12 opcodes that lock up an NMOS 6502. The core reports them through
// cpuhalted instead of executing something.
static bool isJam(uint8_t opcode) {
  switch (opcode) {
  case 0x02:
  case 0x12:
  case 0x22:
  case 0x32:
  case 0x42:
  case 0x52:
  case 0x62:
  case 0x72:
  case 0x92:
  case 0xb2:
  case 0xd2:
  case 0xf2:
    return true;
  default:
    return false;
  }
}

struct MemEntry {
  uint16_t addr;
  uint8_t value;
};

struct State {
  uint16_t pc;
  uint8_t s;
  uint8_t a;
  uint8_t x;
  uint8_t y;
  uint8_t p;
  std::vector<MemEntry> ram;
};

struct Case {
  uint8_t opcode;
  uint8_t cycles; // cycles the instruction costs, from the 65x02 "cycles" list
  State initial;
  State final;
};

static bool readBytes(FILE *f, void *dst, size_t count) {
  return fread(dst, 1, count, f) == count;
}

static bool readState(FILE *f, State &state) {
  uint8_t header[8];
  if (!readBytes(f, header, sizeof(header))) {
    return false;
  }
  state.pc = static_cast<uint16_t>(header[0] | (header[1] << 8));
  state.s = header[2];
  state.a = header[3];
  state.x = header[4];
  state.y = header[5];
  state.p = header[6];
  state.ram.resize(header[7]);

  for (size_t i = 0; i < state.ram.size(); i++) {
    uint8_t entry[3];
    if (!readBytes(f, entry, sizeof(entry))) {
      return false;
    }
    state.ram[i].addr = static_cast<uint16_t>(entry[0] | (entry[1] << 8));
    state.ram[i].value = entry[2];
  }
  return true;
}

// Runs one case and reports every difference it finds. Returns true when the
// core did not produce the expected state.
static bool checkCase(TestCpu &cpu, const Case &test, int index, int *printed) {
  memset(cpu.mem, 0, sizeof(cpu.mem));
  for (size_t i = 0; i < test.initial.ram.size(); i++) {
    cpu.mem[test.initial.ram[i].addr] = test.initial.ram[i].value;
  }

  cpu.begin(test.initial.pc);
  cpu.setP(test.initial.p);
  cpu.setA(test.initial.a);
  cpu.setX(test.initial.x);
  cpu.setY(test.initial.y);
  cpu.setSp(test.initial.s);

  cpu.step();

  const State &want = test.final;
  bool failed = false;

  auto check16 = [&](const char *field, unsigned got, unsigned wanted) {
    if (got != wanted) {
      failed = true;
      if ((*printed)++ < MAX_PRINTED) {
        printf("    %-4s $%04x, want $%04x\n", field, got, wanted);
      }
    }
  };
  auto check8 = [&](const char *field, unsigned got, unsigned wanted) {
    if (got != wanted) {
      failed = true;
      if ((*printed)++ < MAX_PRINTED) {
        printf("    %-4s $%02x, want $%02x\n", field, got, wanted);
      }
    }
  };

  // Print the case header before its first difference, not after it.
  bool mismatched =
      cpu.currentPc() != want.pc || cpu.getSp() != want.s ||
      cpu.getA() != want.a || cpu.getX() != want.x || cpu.getY() != want.y ||
      (cpu.getP() & P_MASK) != (want.p & P_MASK) ||
      cpu.isHalted() != isJam(test.opcode) ||
      (!isJam(test.opcode) && cpu.cyclesOfLastStep() != test.cycles);
  for (size_t i = 0; !mismatched && i < want.ram.size(); i++) {
    mismatched = cpu.mem[want.ram[i].addr] != want.ram[i].value;
  }
  if (mismatched && *printed < MAX_PRINTED) {
    printf("  case %d of opcode $%02x (%s)\n", index, test.opcode,
           cpu.nameOf(test.opcode));
  }

  check16("pc", cpu.currentPc(), want.pc);
  check8("sp", cpu.getSp(), want.s);
  check8("a", cpu.getA(), want.a);
  check8("x", cpu.getX(), want.x);
  check8("y", cpu.getY(), want.y);
  check8("p", cpu.getP() & P_MASK, want.p & P_MASK);
  check8("halt", cpu.isHalted() ? 1 : 0, isJam(test.opcode) ? 1 : 0);

  // A JAM opcode spends its cycles reading the bus forever; the core stops
  // instead, so there is no count to compare for those 12 opcodes.
  if (!isJam(test.opcode)) {
    check8("cyc", cpu.cyclesOfLastStep(), test.cycles);
  }

  for (size_t i = 0; i < want.ram.size(); i++) {
    uint16_t addr = want.ram[i].addr;
    if (cpu.mem[addr] != want.ram[i].value) {
      failed = true;
      if ((*printed)++ < MAX_PRINTED) {
        printf("    mem[%04x] $%02x, want $%02x\n", addr, cpu.mem[addr],
               want.ram[i].value);
      }
    }
  }

  return failed;
}

int main(int argc, char **argv) {
  std::string path = (argc > 1) ? argv[1] : "65x02_undocumented.bin";

  printf("65x02: %s\n", path.c_str());

  FILE *f = fopen(path.c_str(), "rb");
  if (f == nullptr) {
    printf("  FAIL: cannot read %s\n", path.c_str());
    printf("        the corpus is vendored next to this test, run the test "
           "from the tests directory\n");
    return 1;
  }

  uint8_t magic[4];
  uint8_t version;
  uint32_t caseCount;
  if (!readBytes(f, magic, sizeof(magic)) || memcmp(magic, MAGIC, 4) != 0 ||
      !readBytes(f, &version, 1) || version != EXPECTED_VERSION ||
      !readBytes(f, &caseCount, 4)) {
    printf("  FAIL: %s is not a version %d corpus, rebuild it with\n",
           path.c_str(), EXPECTED_VERSION);
    printf("        tests/tools/gen_65x02_subset.py\n");
    fclose(f);
    return 1;
  }

  TestCpu cpu;
  int failures = 0;
  int printed = 0;
  int cases[256];
  int failed[256];
  memset(cases, 0, sizeof(cases));
  memset(failed, 0, sizeof(failed));

  for (uint32_t i = 0; i < caseCount; i++) {
    Case test;
    if (!readBytes(f, &test.opcode, 1) || !readBytes(f, &test.cycles, 1) ||
        !readState(f, test.initial) || !readState(f, test.final)) {
      printf("  FAIL: %s ends after %u of %u cases\n", path.c_str(), i,
             caseCount);
      fclose(f);
      return 1;
    }

    // Every case runs: the corpus is only useful if it is applied whole.
    cases[test.opcode]++;
    if (checkCase(cpu, test, static_cast<int>(i), &printed)) {
      failed[test.opcode]++;
      failures++;
    }
  }
  fclose(f);

  // Per opcode summary, so a single broken instruction is obvious even when
  // the individual cases have stopped printing.
  int opcodes = 0;
  for (int op = 0; op < 256; op++) {
    if (cases[op] == 0) {
      continue;
    }
    opcodes++;
    if (failed[op] != 0) {
      printf("  $%02x %-14s %3d of %3d cases failed\n", op,
             cpu.nameOf(static_cast<uint8_t>(op)), failed[op], cases[op]);
    }
  }

  int realFailures = 0;
  for (int op = 0; op < 256; op++) {
    realFailures += failed[op];
  }

  printf("\n%d opcodes, %u cases, %d failures\n", opcodes, caseCount,
         realFailures);
  return realFailures == 0 ? 0 : 1;
}
