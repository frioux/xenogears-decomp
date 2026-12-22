#!/usr/bin/env python3
"""Turn `objdump -d -r --no-show-raw-insn` output into comparable instruction lines.

    mips-linux-gnu-objdump -d -r --no-show-raw-insn obj.o | tools/scripts/asm_dump.py Func

Used by diff_func.sh and variants.py. Addresses are dropped and a branch target inside the
function is spelled <Func+0xNN> from its address, so that two objects compare even though the
function sits at different places in each. The `.L...` labels the original object carries are
not lines of their own and do not name targets.
"""
import re
import sys

HEADER = re.compile(r"^([0-9a-f]+) <([^>]+)>:$")
INSN = re.compile(r"^ *([0-9a-f]+):\t(.*)$")
RELOC = re.compile(r"^\s+[0-9a-f]+: (R_MIPS.*)$")
TARGET = re.compile(r"\b([0-9a-f]+) <([^>]+)>")
IMM = re.compile(r"(-?(?:0x[0-9a-f]+|\d+))(\(\w+\))?$")


def functions(dump):
    """{name: [lines]} of every function in one object's disassembly."""
    raw, name = {}, None
    for line in dump.splitlines():
        header = HEADER.match(line)
        if header:
            if not header.group(2).startswith("."):
                name = header.group(2)
                raw[name] = (int(header.group(1), 16), [])
        elif name and line.strip() and not line.startswith("Disassembly"):
            raw[name][1].append(line)
    return {name: _fold_addends(_strip(name, start, lines)) for name, (start, lines) in raw.items()}


def _strip(name, start, lines):
    last = max((int(m.group(1), 16) for m in map(INSN.match, lines) if m), default=start)

    def target(m):
        offset = int(m.group(1), 16) - start
        if 0 <= offset <= last - start:
            return "<%s+0x%x>" % (name, offset) if offset else "<%s>" % name
        return "<%s>" % m.group(2)

    out = []
    for line in lines:
        insn, reloc = INSN.match(line), RELOC.match(line)
        if reloc:
            out.append(reloc.group(1))
        else:
            text = insn.group(2) if insn else line.strip()
            text = re.sub(r"\b0 <[^>]+>$", "", text)
            out.append(TARGET.sub(target, text))
    return out


def _fold_addends(lines):
    """A reference to D_<addr> is the same bytes after linking however the C spells it:
    'D_800D3420' and 'D_800D3400[i].unk20' (reloc D_800D3400, addend 0x20 in the instruction)
    differ only in the object file. Fold each addend into the symbol so that typed
    struct/array accesses compare equal to the splat-named address."""
    hi, out = {}, []
    for line in lines:
        m = re.match(r"R_MIPS_(HI16|LO16)\s+D_([0-9A-F]{8})$", line)
        n = IMM.search(out[-1]) if m and out and not out[-1].startswith("R_MIPS") else None
        if n:
            v = int(n.group(1), 0)
            zero = "0x0" if m.group(1) == "HI16" else "0"
            out[-1] = out[-1][:n.start()] + zero + (n.group(2) or "")
            if m.group(1) == "HI16":
                hi[m.group(2)] = v << 16
                line = "R_MIPS_HI16\tD_*"
            else:
                v = (v & 0xFFFF) - ((v & 0x8000) << 1)
                line = "R_MIPS_LO16\tD_%08X" % ((int(m.group(2), 16) + hi.get(m.group(2), 0) + v) & 0xFFFFFFFF)
        out.append(line)
    return out


if __name__ == "__main__":
    print("\n".join(functions(sys.stdin.read()).get(sys.argv[1], [])))
