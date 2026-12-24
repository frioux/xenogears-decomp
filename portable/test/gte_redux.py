#!/usr/bin/env python3
"""Compare the software GTE (portable/gte/gte.c) with PCSX-Redux's.

Builds a small PS-X program that, for each case, loads all 64 GTE registers, runs one
command and stores all 64, runs it in the emulator, and does the same with the C library.
The register load order (including the writes with side effects) is the same on both.

Usage: portable/test/gte_redux.py [--cases N] [--seed S]
The emulator is ~/Applications/PCSX-Redux.app, or $PCSX_REDUX.
"""
import argparse
import os
import random
import struct
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path

import harness

DEFAULT_EMULATOR = Path.home() / "Applications/PCSX-Redux.app/Contents/MacOS/PCSX-Redux"
CODE, STUBS, INPUTS, RESULTS, DONE = 0x80010000, 0x80012000, 0x80040000, 0x80120000, 0x801F0000
MAGIC = 0x67746521
CASE_BYTES = 64 * 4
MAX_CASES = min((RESULTS - INPUTS) // CASE_BYTES, (DONE - RESULTS) // CASE_BYTES, (INPUTS - STUBS) // 8)
# IRGB (which overwrites IR1-3) and SXYP (which pushes the screen FIFO) first
DATA_ORDER = [28, 15] + [r for r in range(32) if r not in (28, 15)]

# opcode of every GTE command
COMMANDS = {
    "RTPS": 0x01, "NCLIP": 0x06, "OP": 0x0C, "DPCS": 0x10, "INTPL": 0x11, "MVMVA": 0x12, "NCDS": 0x13,
    "CDP": 0x14, "NCDT": 0x16, "NCCS": 0x1B, "CC": 0x1C, "NCS": 0x1E, "NCT": 0x20, "SQR": 0x28,
    "DCPL": 0x29, "DPCT": 0x2A, "AVSZ3": 0x2D, "AVSZ4": 0x2E, "RTPT": 0x30, "GPF": 0x3D, "GPL": 0x3E,
    "NCCT": 0x3F,
}

# the few MIPS instructions the program needs
ZERO, T0, T1, S0, S1, S2, S3, RA = 0, 8, 9, 16, 17, 18, 19, 31


def itype(op, rs, rt, immediate):
    return op << 26 | rs << 21 | rt << 16 | immediate & 0xFFFF


def lui(rt, value):
    return itype(15, 0, rt, value)


def ori(rt, rs, value):
    return itype(13, rs, rt, value)


def load_constant(rt, value):
    return [lui(rt, value >> 16), ori(rt, rt, value)]


def program(cases):
    words = [*load_constant(T0, 0x40000000), 0x40886000, 0, 0]  # mtc0 t0, SR: GTE on, interrupts off
    words += [*load_constant(S0, INPUTS), *load_constant(S1, RESULTS), *load_constant(S2, cases),
              *load_constant(S3, STUBS)]
    loop = len(words)
    for reg in range(32):
        words += [itype(35, S0, T0, reg * 4), 0, 0x48C00000 | T0 << 16 | reg << 11]  # ctc2
    for reg in DATA_ORDER:
        words += [itype(35, S0, T0, 128 + reg * 4), 0, 0x48800000 | T0 << 16 | reg << 11]  # mtc2
    words += [0, 0, S3 << 21 | RA << 11 | 9, 0, 0, 0]  # jalr s3
    for reg in range(32):
        words += [0x48000000 | T0 << 16 | reg << 11, 0, itype(43, S1, T0, reg * 4)]  # mfc2
    for reg in range(32):
        words += [0x48400000 | T0 << 16 | reg << 11, 0, itype(43, S1, T0, 128 + reg * 4)]  # cfc2
    words += [itype(9, S0, S0, CASE_BYTES), itype(9, S1, S1, CASE_BYTES), itype(9, S3, S3, 8),
              itype(9, S2, S2, -1)]
    words += [itype(5, S2, ZERO, loop - (len(words) + 1)), 0]
    words += [*load_constant(T0, DONE), *load_constant(T1, MAGIC), itype(43, T0, T1, 0)]
    words += [2 << 26 | ((CODE + (len(words)) * 4) >> 2 & 0x3FFFFFF), 0]
    return struct.pack(f"<{len(words)}I", *words)


def random_word(rng):
    kind = rng.random()
    if kind < 0.3:
        return rng.getrandbits(32)
    if kind < 0.4:
        return rng.choice([0, 1, 0x7FFF, 0x8000, 0xFFFF, 0x10000, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF,
                           0x7FFF7FFF, 0x80008000, 0x1000, 0x10001000])
    bits = rng.choice([4, 8, 12, 14])
    low, high = (rng.randint(-(1 << bits), 1 << bits) & 0xFFFF for _ in range(2))
    if kind < 0.7:
        return low | high << 16
    return rng.randint(-(1 << bits), 1 << bits) & 0xFFFFFFFF


def random_cases(rng, count):
    names = list(COMMANDS)
    cases = []
    for index in range(count):
        name = names[index % len(names)]
        command = COMMANDS[name] | rng.getrandbits(1) << 19 | rng.getrandbits(1) << 10
        if name == "MVMVA":
            command |= rng.getrandbits(6) << 13
        control = [random_word(rng) for _ in range(32)]
        data = [random_word(rng) for _ in range(32)]
        if rng.random() < 0.5:
            # a plausible projection, so that the divide and the screen limits are exercised
            control[5:8] = [rng.randint(-500, 500) & 0xFFFFFFFF, rng.randint(-500, 500) & 0xFFFFFFFF,
                            rng.randint(0, 4000)]
            control[26] = rng.randint(1, 1000)
        cases.append((name, command, control, data))
    return cases


def run_emulator(emulator, cases, directory):
    inputs = b"".join(struct.pack("<64I", *control, *data) for _, _, control, data in cases)
    stubs = b"".join(struct.pack("<2I", RA << 21 | 8, 0x4A000000 | command) for _, command, _, _ in cases)
    text = bytearray(INPUTS - CODE) + inputs
    code = program(len(cases))
    assert len(code) <= STUBS - CODE
    text[:len(code)] = code
    text[STUBS - CODE:STUBS - CODE + len(stubs)] = stubs
    text += bytes(-len(text) % 2048)
    header = bytearray(2048)
    header[:8] = b"PS-X EXE"
    struct.pack_into("<I", header, 0x10, CODE)
    struct.pack_into("<2I", header, 0x18, CODE, len(text))
    struct.pack_into("<I", header, 0x30, 0x801FFF00)
    exe = directory / "gte.ps-exe"
    exe.write_bytes(header + text)
    out = directory / "results.bin"
    env = dict(os.environ, XG_GTE_OUT=str(out), XG_GTE_RESULTS=str(RESULTS & 0x1FFFFF),
               XG_GTE_SIZE=str(len(cases) * CASE_BYTES), XG_GTE_DONE=str(DONE & 0x1FFFFF),
               XG_GTE_MAGIC=str(MAGIC))
    run = subprocess.run([str(emulator), "-no-ui", "-safe", "-noupdate", "-fastboot", "-run", "-interpreter",
                          "-loadexe", str(exe), "-dofile", str(Path(__file__).resolve().with_suffix(".lua"))],
                         cwd=directory, env=env, timeout=180, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, errors="replace")
    if not out.exists():
        sys.stdout.write(run.stdout[-3000:])
        sys.exit("FAIL: the emulator wrote no results")
    return out.read_bytes()


def run_library(lib, command, control, data):
    for reg in range(32):
        lib.GteWriteControl(reg, control[reg])
    for reg in DATA_ORDER:
        lib.GteWriteData(reg, data[reg])
    lib.GteCommand(command)
    return [lib.GteReadData(r) for r in range(32)] + [lib.GteReadControl(r) for r in range(32)]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--cases", type=int, default=MAX_CASES)
    parser.add_argument("--seed", type=int, default=0)
    args = parser.parse_args()
    if not 1 <= args.cases <= MAX_CASES:
        parser.error(f"--cases is 1 to {MAX_CASES}")
    emulator = Path(os.environ.get("PCSX_REDUX", DEFAULT_EMULATOR))
    if not emulator.exists():
        print(f"skipped: PCSX-Redux not found at {emulator}; set PCSX_REDUX")
        return 0

    lib = harness.build_library()
    cases = random_cases(random.Random(args.seed), args.cases)
    with tempfile.TemporaryDirectory() as tmp:
        results = run_emulator(emulator, cases, Path(tmp))

    wrong = Counter()
    failed = 0
    for i, (name, command, control, data) in enumerate(cases):
        expected = struct.unpack_from("<64I", results, i * CASE_BYTES)
        got = run_library(lib, command, control, data)
        differ = [r for r in range(64) if got[r] != expected[r]]
        if differ:
            failed += 1
            for r in differ:
                wrong[name, f"data{r}" if r < 32 else f"control{r - 32}"] += 1
            if failed <= 5:
                print(f"case {i} {name} {command:#09x}: " + ", ".join(
                    f"{'data' if r < 32 else 'control'}{r % 32} emulator {expected[r]:#x} C {got[r]:#x}"
                    for r in differ[:6]))
    for (name, reg), count in sorted(wrong.items()):
        print(f"  {name} {reg}: {count}")
    print(f"{len(cases) - failed} of {len(cases)} cases match ({len(COMMANDS)} commands)")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
