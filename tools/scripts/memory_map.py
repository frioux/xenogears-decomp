#!/usr/bin/env python3
"""The memory map of the 25 binaries, and the check that each one fits in it.

    tools/scripts/memory_map.py [OUTDIR]    (default build/out)

Load addresses are the splat configs' (config/<bin>.yaml, the first code segment's vram);
config/memory_map.txt adds what each binary must end below. Both the matching build
(`make check` runs this) and `make shiftable` read them from here. Fails if any linked
image plus its bss reaches past its limit.

A config whose bss_size is still a placeholder (the template's 0x20000, or the exe's
0x40000: far more than the real bss) is measured by its file image alone, and named in
the output: its bss is unchecked until the size is real.
"""
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from elfmini import SHF_ALLOC, Elf

ROOT = pathlib.Path(__file__).resolve().parents[2]


class MemoryMap:
    def __init__(self):
        self.bases, self.limits, self.follows, constants = {}, {}, {}, {}
        rows, self.calls = [], {}
        for line in (ROOT / "config" / "memory_map.txt").read_text().splitlines():
            words = line.split("#")[0].split()
            if not words:
                continue
            if words[0] == "const":
                constants[words[1]] = int(words[2], 16)
            elif words[0] == "calls":
                self.calls.setdefault(words[1], []).append(words[2])
            else:
                rows.append(words)
        self.constants = constants
        self.unchecked = []  # bss_size is a placeholder
        for name, limit, *rest in rows:
            yaml = (ROOT / "config" / f"{name}.yaml").read_text()
            segments = yaml[yaml.index("\nsegments:"):]
            self.bases[name] = int(re.search(r"vram:\s*(0x[0-9A-Fa-f]+)", segments)[1], 16)
            if re.search(r"bss_size:\s*0x[24]0000\b", segments):
                self.unchecked.append(name)
            for word in rest:
                key, _, value = word.partition("=")
                if key != "follows":
                    raise ValueError(f"memory_map.txt: {name}: unknown attribute {word}")
                self.follows[name] = value
        for name, limit, *_ in rows:
            if limit in self.bases:
                self.limits[name] = self.bases[limit]
            else:
                self.limits[name] = constants[limit]
        configs = {p.stem for p in (ROOT / "config").glob("*.yaml") if p.stem != "overlay-template"}
        if configs != set(self.bases):
            raise ValueError(f"memory_map.txt disagrees with config/*.yaml about: {configs ^ set(self.bases)}")

    def check(self, out, bases=None):
        """Raise unless every binary linked into `out` is in bounds. Returns {name: spare bytes}."""
        spare, bad = {}, []
        for name in self.bases:
            base = (bases or {}).get(name, self.bases[name])
            if name not in self.unchecked:
                end = elf_end(out / f"{name}.elf")
            elif name == "slus_006.64":  # a 0x800-byte PS-X EXE header leads the file
                end = base + (out / name).stat().st_size - 0x800
            else:
                end = base + (out / f"{name}.bin").stat().st_size
            limit = self.limits[name]
            spare[name] = limit - end
            if end > limit:
                bad.append(f"{name}: {base:#010x}..{end:#010x} passes its limit {limit:#010x} by {end - limit:#x} bytes")
        if bad:
            raise SystemExit("memory map overflow:\n  " + "\n  ".join(bad))
        return spare

    def note(self):
        return (f"bss NOT checked (placeholder bss_size) for: {', '.join(self.unchecked)}"
                if self.unchecked else "")


def elf_end(path):
    """One past the last loaded or zero-initialised byte of a linked binary."""
    return max(s["addr"] + s["size"] for s in Elf(path).sections if s["flags"] & SHF_ALLOC and s["addr"])


def main():
    out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build" / "out")
    memory = MemoryMap()
    spare = memory.check(out)
    tight = min(spare, key=spare.get)
    print(f"memory map: {len(spare)} binaries fit (tightest: {tight}, {spare[tight]:#x} bytes spare)")
    if memory.unchecked:
        print(f"memory map: {memory.note()}")


if __name__ == "__main__":
    main()
