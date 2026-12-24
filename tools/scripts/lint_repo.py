#!/usr/bin/env python3
"""Check the tracked files without a disc or a build (part of `make lint`, run by CI).

    tools/scripts/lint_repo.py

  * every tracked .py compiles and every tracked .sh parses
  * no tracked file is binary or oversized, apart from the toolchain: the repository
    holds no game assets and no disc contents, in any form
  * config/checksum.sha lists every binary
"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BINARIES = 25
# The largest source file is about 200 KB; this leaves room to grow and is far below
# what a transcribed asset would need to hide a movie, texture or sound bank.
MAX_BYTES = 512 * 1024
# The one larger text file, the idiom notes, with its own ceiling.
LARGE = {"tools/rounds/levers.md": 4 * 1024 * 1024}
# Compilers and tools that are checked in as binaries.
TOOLCHAIN = re.compile(r"tools/(gcc-[^/]+-psx/|gears/prebuilt/|objdiff/objdiff$)")


def tracked():
    """Paths of the tracked regular files (no symlinks, no submodules)."""
    out = subprocess.run(["git", "ls-files", "-s", "-z"], cwd=ROOT, check=True,
                         capture_output=True, text=True).stdout
    for entry in out.split("\0"):
        if entry.startswith("100"):
            yield entry.split("\t", 1)[1]


def is_text(data):
    if b"\0" in data:
        return False
    try:
        data.decode()
    except UnicodeDecodeError:
        return False
    return True


def main():
    problems = []
    for name in tracked():
        path = ROOT / name
        if not path.is_file():  # deleted but not yet staged
            continue
        if name.endswith(".py"):
            try:
                compile(path.read_bytes(), name, "exec")
            except (SyntaxError, ValueError) as error:
                problems.append(f"{name}: {error}")
        elif name.endswith(".sh"):
            shell = subprocess.run(["bash", "-n", str(path)], capture_output=True, text=True)
            if shell.returncode:
                problems.append(shell.stderr.strip())
        if TOOLCHAIN.match(name):
            continue
        limit = LARGE.get(name, MAX_BYTES)
        size = path.stat().st_size
        if size > limit:
            problems.append(f"{name}: {size} bytes, over the limit of {limit}")
        elif not is_text(path.read_bytes()):
            problems.append(f"{name}: binary file")

    lines = (ROOT / "config" / "checksum.sha").read_text().splitlines()
    entries = {m[1] for line in lines if (m := re.fullmatch(r"[0-9a-f]{64}\s+(build/out/\S+)", line))}
    if len(entries) != BINARIES or len(lines) != BINARIES:
        problems.append(f"config/checksum.sha: {len(entries)} binaries in {len(lines)} lines, expected {BINARIES}")

    for problem in problems:
        print(problem, file=sys.stderr)
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
