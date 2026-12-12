#!/usr/bin/env python3
"""
Builds tests/65x02_undocumented.bin from the SingleStepTests/65x02 corpus.

    tests/tools/gen_65x02_subset.py

The 65x02 repository (https://github.com/SingleStepTests/65x02, MIT licence,
Copyright (c) 2024 Thomas Harte et al) holds one JSON file per opcode with
10000 single-step cases each. Only the undocumented NMOS 6502 opcodes are
needed here: the 151 documented ones are covered by Klaus Dormann's suite in
cpu_functional_test.cpp.

The full set is about 1 GB, so this script samples a fixed number of cases per
opcode with a deterministic stride, and packs the initial and final processor
state into a compact binary file. The result is checked in, so the test itself
runs offline and needs neither a JSON parser nor network access.

Rerun this script only to refresh or resize the corpus.

This program is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free Software
Foundation; either version 3 of the License, or (at your option) any later
option.
"""

import argparse
import http.client
import json
import os
import shutil
import struct
import subprocess
import sys
import time
import urllib.request

BASE_URL = "https://raw.githubusercontent.com/SingleStepTests/65x02/main/6502/v1/{:02x}.json"

MAGIC = b"6X02"
# v2 adds the cycle count of each instruction (from the 65x02 "cycles" list).
# The list itself is not stored: the core models how many cycles an instruction
# takes, not the exact bus activity on every cycle.
VERSION = 2

# The 151 documented NMOS 6502 opcodes. Everything else in the 256 entry table
# is undocumented, including the 12 JAM/HLT slots and the various NOPs.
DOCUMENTED = {
    # 0x00
    0x00, 0x01, 0x05, 0x06, 0x08, 0x09, 0x0A, 0x0D, 0x0E,
    # 0x10
    0x10, 0x11, 0x15, 0x16, 0x18, 0x19, 0x1D, 0x1E,
    # 0x20
    0x20, 0x21, 0x24, 0x25, 0x26, 0x28, 0x29, 0x2A, 0x2C, 0x2D, 0x2E,
    # 0x30
    0x30, 0x31, 0x35, 0x36, 0x38, 0x39, 0x3D, 0x3E,
    # 0x40
    0x40, 0x41, 0x45, 0x46, 0x48, 0x49, 0x4A, 0x4C, 0x4D, 0x4E,
    # 0x50
    0x50, 0x51, 0x55, 0x56, 0x58, 0x59, 0x5D, 0x5E,
    # 0x60
    0x60, 0x61, 0x65, 0x66, 0x68, 0x69, 0x6A, 0x6C, 0x6D, 0x6E,
    # 0x70
    0x70, 0x71, 0x75, 0x76, 0x78, 0x79, 0x7D, 0x7E,
    # 0x80
    0x81, 0x84, 0x85, 0x86, 0x88, 0x8A, 0x8C, 0x8D, 0x8E,
    # 0x90
    0x90, 0x91, 0x94, 0x95, 0x96, 0x98, 0x99, 0x9A, 0x9D,
    # 0xA0
    0xA0, 0xA1, 0xA2, 0xA4, 0xA5, 0xA6, 0xA8, 0xA9, 0xAA, 0xAC, 0xAD, 0xAE,
    # 0xB0
    0xB0, 0xB1, 0xB4, 0xB5, 0xB6, 0xB8, 0xB9, 0xBA, 0xBC, 0xBD, 0xBE,
    # 0xC0
    0xC0, 0xC1, 0xC4, 0xC5, 0xC6, 0xC8, 0xC9, 0xCA, 0xCC, 0xCD, 0xCE,
    # 0xD0
    0xD0, 0xD1, 0xD5, 0xD6, 0xD8, 0xD9, 0xDD, 0xDE,
    # 0xE0
    0xE0, 0xE1, 0xE4, 0xE5, 0xE6, 0xE8, 0xE9, 0xEA, 0xEC, 0xED, 0xEE,
    # 0xF0
    0xF0, 0xF1, 0xF5, 0xF6, 0xF8, 0xF9, 0xFD, 0xFE,
}

UNDOCUMENTED = [op for op in range(256) if op not in DOCUMENTED]

# Which opcodes a corpus covers. "documented" is only interesting for timing:
# Klaus Dormann's suite already checks their results exhaustively, but it never
# checks how many cycles an instruction takes.
SETS = {
    "undocumented": UNDOCUMENTED,
    "documented": sorted(DOCUMENTED),
    "all": list(range(256)),
}


def download(url, dest):
    """Fetches url into dest. curl first, urllib as a fallback."""
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    if shutil.which("curl"):
        result = subprocess.run(
            ["curl", "-sSL", "-f", "--retry", "3", "-o", dest, url])
        if result.returncode == 0 and os.path.getsize(dest) > 0:
            return
    # urllib is fine in principle but drops long responses on some networks,
    # so it is only the fallback.
    with urllib.request.urlopen(url, timeout=120) as response:
        with open(dest, "wb") as f:
            shutil.copyfileobj(response, f)


def fetch(opcode, cache_dir):
    cached = os.path.join(cache_dir, "{:02x}.json".format(opcode))
    if os.path.exists(cached):
        with open(cached, "r", encoding="utf-8") as f:
            return json.load(f)

    url = BASE_URL.format(opcode)
    last_error = None
    for attempt in range(1, 4):
        print("  fetching {} (try {})".format(url, attempt), flush=True)
        try:
            download(url, cached)
            with open(cached, "r", encoding="utf-8") as f:
                return json.load(f)
        except (OSError, ValueError, http.client.HTTPException) as error:
            last_error = error
            if os.path.exists(cached):
                os.remove(cached)
            time.sleep(attempt * 2)

    raise SystemExit("giving up on {}: {}".format(url, last_error))


def pack_state(pc, s, a, x, y, p, ram):
    out = struct.pack("<HBBBBBB", pc, s, a, x, y, p, len(ram))
    for addr, value in ram:
        out += struct.pack("<HB", addr, value)
    return out


def main():
    here = os.path.dirname(os.path.abspath(__file__))

    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cases", type=int, default=200,
                        help="cases sampled per opcode (default: 200)")
    parser.add_argument("--opcodes", choices=sorted(SETS),
                        default="undocumented",
                        help="which opcodes to include (default: undocumented)")
    parser.add_argument("--out", default=None,
                        help="output file (default: tests/65x02_<opcodes>.bin)")
    parser.add_argument("--cache", default=os.path.join(here, ".cache"),
                        help="directory caching the downloaded JSON files")
    args = parser.parse_args()

    selected = SETS[args.opcodes]
    out = args.out or os.path.join(
        here, os.pardir, "65x02_{}.bin".format(args.opcodes))

    print("65x02: {} {} opcodes, {} cases each".format(
        len(selected), args.opcodes, args.cases))

    records = []
    for opcode in selected:
        tests = fetch(opcode, args.cache)
        count = len(tests)
        n = min(args.cases, count)
        # Evenly spread the sample over the whole file instead of taking the
        # first n, which would favour whatever the generator produced first.
        indices = [(i * count) // n for i in range(n)]
        for index in indices:
            test = tests[index]
            initial = test["initial"]
            final = test["final"]
            records.append(
                struct.pack("<BB", opcode, len(test["cycles"]))
                + pack_state(initial["pc"], initial["s"], initial["a"],
                             initial["x"], initial["y"], initial["p"],
                             initial["ram"])
                + pack_state(final["pc"], final["s"], final["a"],
                             final["x"], final["y"], final["p"],
                             final["ram"]))

    blob = MAGIC + struct.pack("<BI", VERSION, len(records)) + b"".join(records)
    with open(out, "wb") as f:
        f.write(blob)

    print("wrote {} ({} cases, {:.1f} KB)".format(
        out, len(records), len(blob) / 1024.0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
