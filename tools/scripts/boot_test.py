#!/usr/bin/env python3
"""Boot a disc image in PCSX-Redux and check that the game got as far as loading overlays.

    tools/scripts/boot_test.py <image.cue|image.bin>                 # compare with build/out
    tools/scripts/boot_test.py <image> --binaries disc               # compare with the originals
    tools/scripts/boot_test.py <image> --elfs build/shift/out       # a relinked build
    tools/scripts/boot_test.py <image> --frames 3600 --keep ram.bin

The emulator runs headless with its built-in OpenBIOS (no Sony BIOS file is needed) for
--frames vertical blanks at real-time speed, then main RAM is dumped and compared with the
binaries the game should have loaded by then. From power-on the retail game loads the `movie`
overlay (LZSS-compressed on the disc) where the main executable's bss ends, and `movie_player`
into a heap block, within the first 30 seconds; with the default 1800 frames a pass therefore
shows that the executable booted, found the archive table, and read and decompressed two files
through it. Only the leading, read-only part of each binary is compared (overlays put .rodata
and .text first), because data and bss change while the game runs.

The emulator is $PCSX_REDUX, or ~/Applications/PCSX-Redux.app. Load addresses come from the
`vram` of each config/<bin>.yaml, or with --elfs DIR from the linked <bin>.elf files in DIR
(a shiftable build, whose overlays move with the executable's bss), which is then also the
default --binaries. Exit status is 0 when every expected binary is found.

`make boot-test` boots the unshifted shiftable build from a disc image written by
build_disc.py; `make boot-test PAD=slus_006.64=0x1000` the same with 0x1000 bytes of padding
in front of the executable's code, which moves everything behind it.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from elfmini import Elf

ROOT = Path(__file__).resolve().parents[1].parent
DEFAULT_EMULATOR = Path.home() / "Applications/PCSX-Redux.app/Contents/MacOS/PCSX-Redux"
RAM_BASE = 0x80000000
EXE_HEADER = 0x800
# What the retail game has in memory 30 seconds after power-on, and how many leading bytes of
# each are read-only. The executable's code and rodata end where its .data starts.
EXPECTED = {"slus_006.64": 0x3E800, "movie": 0x3000, "movie_player": 0x3000}
THRESHOLD = 0.99


def vram(name):
    text = (ROOT / "config" / f"{name}.yaml").read_text()
    m = re.search(r"^\s*vram:\s*(0x[0-9A-Fa-f]+)", text, re.M)
    if not m:
        sys.exit(f"no vram in config/{name}.yaml")
    return int(m.group(1), 16)


def load_address(elfs, name):
    if not elfs:
        return vram(name)
    section = ".main" if name == "slus_006.64" else f".{name}"
    return next(s["addr"] for s in Elf(elfs / f"{name}.elf").sections if s["name"] == section)


def binary(directory, name):
    if name == "slus_006.64":
        for candidate in ("slus_006.64", "SLUS_006.64"):
            p = directory / candidate
            if p.exists():
                return p.read_bytes()[EXE_HEADER:]
        sys.exit(f"no executable in {directory}")
    return (directory / f"{name}.bin").read_bytes()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("image")
    ap.add_argument("--binaries", help="directory of the binaries to expect in RAM (default: --elfs, else build/out)")
    ap.add_argument("--elfs", help="directory of linked ELFs to take the load addresses from")
    ap.add_argument("--frames", type=int, default=1800)
    ap.add_argument("--keep", help="write the RAM dump here")
    args = ap.parse_args()

    emulator = Path(os.environ.get("PCSX_REDUX", DEFAULT_EMULATOR))
    if not emulator.exists():
        sys.exit(f"PCSX-Redux not found at {emulator}; set PCSX_REDUX")
    elfs = ROOT / args.elfs if args.elfs else None
    directory = ROOT / (args.binaries or args.elfs or "build/out")

    with tempfile.TemporaryDirectory() as tmp:
        ram_path = Path(args.keep).resolve() if args.keep else Path(tmp) / "ram.bin"
        env = dict(os.environ, XG_BOOT_FRAMES=str(args.frames), XG_BOOT_RAM=str(ram_path))
        deadline = args.frames / 50 + 120  # the emulator runs at console speed
        try:
            run = subprocess.run(
                [str(emulator), "-no-ui", "-safe", "-noupdate", "-fastboot", "-run",
                 "-iso", str(Path(args.image).resolve()),
                 "-dofile", str(Path(__file__).with_suffix(".lua"))],
                cwd=tmp, env=env, timeout=deadline,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
        except subprocess.TimeoutExpired:
            sys.exit(f"FAIL: emulator still running after {deadline:.0f} s (the game never reached frame {args.frames})")
        if not ram_path.exists():
            sys.stdout.write(run.stdout[-2000:])
            sys.exit("FAIL: no RAM dump was written")
        ram = ram_path.read_bytes()

    ok = True
    for name, length in EXPECTED.items():
        want = binary(directory, name)[:length]
        at = load_address(elfs, name) - RAM_BASE
        got = ram[at:at + len(want)]
        same = sum(a == b for a, b in zip(want, got)) / len(want)
        good = same >= THRESHOLD
        ok &= good
        print(f"{'ok  ' if good else 'FAIL'} {name:14s} at 0x{at + RAM_BASE:08X}: {same:.4%} of {len(want)} bytes")
    print("BOOT OK" if ok else "BOOT FAILED")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
