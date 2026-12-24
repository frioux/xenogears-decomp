#!/usr/bin/env python3
"""Add to splat's undefined symbol lists what the links need and no disassembly spells.

    tools/scripts/host_syms.py      (after gears, before ninja; the Makefile runs it)

splat lists in linker/undefined_*_auto.<bin>.txt only the outside symbols that <bin>'s own
disassembly spells. C that names another one (a struct whose members alone the original
refers to, say) would not link. This appends PROVIDE(name = address), which the linker uses only
for a name nothing else defines, for each symbol of the tables <bin>'s yaml lists besides
its own symbol_addrs.<bin>.txt.

It then appends the addresses config/memory_map.txt gives the link (memory_map.py,
link_symbols), as plain assignments, which override any number splat listed.
"""
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from memory_map import MemoryMap

ROOT = pathlib.Path(__file__).resolve().parents[2]
MARK = "/* host_syms.py */\n"
SYMBOL = re.compile(r"\s*(\w+)\s*=\s*(0x[0-9A-Fa-f]+)\s*;")


def host_symbols(config, own):
    tables = re.findall(r"^\s*-\s*(config/(?:symbol_addrs|overlay_entries)\.\S+\.txt)\s*$", config, re.M)
    for table in tables:
        if table == own:
            continue
        for line in (ROOT / table).read_text().splitlines():
            if m := SYMBOL.match(line):
                yield m.groups()


def main():
    memory = MemoryMap()
    for path in sorted((ROOT / "config").glob("*.yaml")):
        name = path.stem
        target = ROOT / "linker" / f"undefined_syms_auto.{name}.txt"
        if not target.exists():
            continue
        base = target.read_text().split(MARK)[0]
        symbols = dict(host_symbols(path.read_text(), f"config/symbol_addrs.{name}.txt"))
        if symbols:
            base += MARK + "".join(f"PROVIDE({s} = {a});\n" for s, a in symbols.items())
        if links := memory.link_symbols(name):
            base += MARK + "".join(f"{s} = {e};\n" for s, (e, _) in links.items())
        target.write_text(base)


if __name__ == "__main__":
    main()
