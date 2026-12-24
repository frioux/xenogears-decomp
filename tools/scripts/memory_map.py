#!/usr/bin/env python3
"""The memory map of the 25 binaries, and the check that each one fits in it.

    tools/scripts/memory_map.py [OUTDIR]    (default build/out)

Load addresses are the splat configs' (config/<bin>.yaml, the first code segment's vram);
config/memory_map.txt adds what each binary must end below. Both the matching build
(`make check` runs this) and `make shiftable` read them from here. Fails if any linked
image plus its bss reaches past its limit.

It also owns the addresses one link takes from another, which follow the link:

  * g_HeapStart (memory_map.txt's `symbol` line): where the main executable's bss ends,
    rounded to 16, which is where the overlays that `follows=` it load.
  * <bin>_BSS_START and <bin>_BSS_END of each of those overlays, which the executable's
    g_MainGameStates table clears between. The matching build takes them from the
    overlay's yaml (its `type: bss4` segment and bss_size), since the executable links
    first; the shiftable build takes them from the overlay's own link.

check() requires the executable's values to be the ones those links produced, and
include/system/memory_map.h's fixed load addresses to be the configs'.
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
        self.symbols = {}  # {binary: {symbol: linker expression}}
        for line in (ROOT / "config" / "memory_map.txt").read_text().splitlines():
            words = line.split("#")[0].split()
            if not words:
                continue
            if words[0] == "const":
                constants[words[1]] = int(words[2], 16)
            elif words[0] == "symbol":
                self.symbols.setdefault(words[1], {})[words[2]] = " ".join(words[3:])
            elif words[0] == "calls":
                self.calls.setdefault(words[1], []).append(words[2])
            else:
                rows.append(words)
        self.constants = constants
        for name, limit, *rest in rows:
            yaml = (ROOT / "config" / f"{name}.yaml").read_text()
            segments = yaml[yaml.index("\nsegments:"):]
            self.bases[name] = int(re.search(r"vram:\s*(0x[0-9A-Fa-f]+)", segments)[1], 16)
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

    def bss(self, name):
        """(start, end) of `name`'s bss as its yaml configures it."""
        yaml = (ROOT / "config" / f"{name}.yaml").read_text()
        start = int(re.search(r"vram:\s*(0x[0-9A-Fa-f]+),\s*type:\s*bss4", yaml)[1], 16)
        return start, start + int(re.search(r"^\s*bss_size:\s*(0x[0-9A-Fa-f]+)", yaml, re.M)[1], 16)

    def link_symbols(self, name):
        """{symbol: (linker expression, owning binary)}: what `name`'s link takes from
        memory_map.txt. In the matching build the owner of a bss bound is another binary,
        and the expression is its configured value."""
        out = {s: (e, name) for s, e in self.symbols.get(name, {}).items()}
        for follower, leader in self.follows.items():
            if leader == name:
                for bound, value in zip(("START", "END"), self.bss(follower)):
                    out[f"{follower}_BSS_{bound}"] = (f"{value:#010x}", follower)
        return out

    def check(self, out, bases=None):
        """Raise unless every binary linked into `out` is in bounds. Returns {name: spare bytes}."""
        spare, bad = {}, []
        elves = {name: Elf(out / f"{name}.elf") for name in self.bases}
        for name in self.bases:
            base = (bases or {}).get(name, self.bases[name])
            end = elf_end(elves[name])
            limit = self.limits[name]
            spare[name] = limit - end
            if end > limit:
                bad.append(f"{name}: {base:#010x}..{end:#010x} passes its limit {limit:#010x} by {end - limit:#x} bytes")
        if bad:
            raise SystemExit("memory map overflow:\n  " + "\n  ".join(bad))
        self._check_links(elves, bases or self.bases)
        return spare

    def _check_links(self, elves, bases):
        """Raise if a value one link took from another is not what that link produced."""
        bad = []
        values = {name: elves[name].values() for name in elves}
        for name in {*self.symbols, *self.follows.values()}:
            for symbol, (_, owner) in self.link_symbols(name).items():
                if owner != name and symbol in values[name] and values[name][symbol] != values[owner][symbol]:
                    bad.append(f"{name} has {symbol} = {values[name][symbol]:#010x}, "
                               f"{owner} links it at {values[owner][symbol]:#010x}")
        for follower, leader in self.follows.items():
            heap = values[leader]["g_HeapStart"]
            if bases.get(follower, self.bases[follower]) != heap:
                bad.append(f"{follower} is not linked at {leader}'s g_HeapStart {heap:#010x}")
        if bad:
            raise SystemExit("memory map:\n  " + "\n  ".join(bad))

    def check_header(self):
        """Raise unless include/system/memory_map.h agrees with the configs."""
        header = (ROOT / "include" / "system" / "memory_map.h").read_text()
        defines = {n: int(v, 16) for n, v in re.findall(r"^#define (\w+_ADDR)\s+(0x[0-9A-Fa-f]+)", header, re.M)}
        # the names that stand for a binary, or for several that load at one address
        names = {"EXE": ["slus_006.64"], "MENU": ["menu", "member_change_menu", "name_entry", "shop_menu",
                 "gear_shop_menu"], "LIB_GEAR": ["lib_gear"], "MOVIE_PLAYER": ["movie_player"],
                 "BATTLE_END": ["battle_end"], "BATTLE_SELECT": ["battle_select"],
                 "BATTLE_START": ["battle_start"], "BATTLE_EVENT": ["battle_event"],
                 "BATTLE_EFFECT": [f"battle_effect_{n}" for n in (0, 2, 3, 4, 5, 6)],
                 "DEBUG_OVERLAY": ["field_debug", "battle_debug"]}
        want = {f"{key}_LOAD_ADDR": {self.bases[n] for n in binaries} for key, binaries in names.items()}
        want["HEAP_END_ADDR"] = {self.constants["heap_end"]}
        bad = [f"{n} is {defines.get(n, 0):#010x}, the configs say {', '.join(f'{v:#010x}' for v in sorted(values))}"
               for n, values in want.items() if values != {defines.get(n)}]
        bad += [f"{n}: memory_map.py does not know which binary it is"
                for n in defines if n.endswith("_LOAD_ADDR") and n not in want]
        if bad:
            raise SystemExit("include/system/memory_map.h:\n  " + "\n  ".join(bad))


def elf_end(elf):
    """One past the last loaded or zero-initialised byte of a linked binary."""
    return max(s["addr"] + s["size"] for s in elf.sections if s["flags"] & SHF_ALLOC and s["addr"])


def main():
    out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build" / "out")
    memory = MemoryMap()
    memory.check_header()
    spare = memory.check(out)
    tight = min(spare, key=spare.get)
    print(f"memory map: {len(spare)} binaries fit (tightest: {tight}, {spare[tight]:#x} bytes spare)")


if __name__ == "__main__":
    main()
