#!/usr/bin/env python3
"""Exit 0 when two compiles of a function differ only in relocation symbols and addends.

    reloc_only.py <original.o> <compiled.o> <unit> <function>

diff_func.sh calls this on a diff, inside the build container. The instruction words are
compared with just the relocated field masked, so every register, immediate and branch
offset has to agree. Targets that live behind a relocation are resolved and compared too:
`j` and `jal`, branches to a label the original object leaves undefined, and jump tables
(the original's from the splat .s files).
Anything that cannot be verified counts as a difference.
"""
import pathlib
import re
import struct
import subprocess
import sys

# the bits of an instruction word that each relocation type leaves alone
KEPT = {None: 0xFFFFFFFF, "R_MIPS_HI16": 0xFFFF0000, "R_MIPS_LO16": 0xFFFF0000,
        "R_MIPS_GPREL16": 0xFFFF0000, "R_MIPS_26": 0xFC000000, "R_MIPS_PC16": 0xFFFF0000}


class Obj:
    """One function of an object file: [word, reloc type, reloc symbol] per instruction."""

    def __init__(self, path, func, vram):
        self.path = path
        self.vram = vram
        self.symbols = {".text": 0}
        for value, name in re.findall(r"^([0-9a-f]{8}) .{7} \.text\t[0-9a-f]+ (\S+)$",
                                      self.objdump("-t"), re.M):
            self.symbols[name] = int(value, 16)
        self.start = self.symbols[func]
        self.code = []
        inside = False
        for line in self.objdump("-d", "-r", "-z", "-j", ".text").splitlines():
            header = re.match(r"[0-9a-f]+ <(.*)>:$", line)
            if header:
                inside = header.group(1) == func or inside and header.group(1).startswith(".")
            elif inside:
                reloc = re.match(r"\s*[0-9a-f]+: (R_MIPS_\w+)\s+(\S+)", line)
                word = re.match(r"\s*[0-9a-f]+:\t([0-9a-f]{8})\b", line)
                if reloc:
                    self.code[-1][1:] = reloc.groups()
                elif word:
                    self.code.append([int(word.group(1), 16), None, None])

    def objdump(self, *args):
        return subprocess.run(["mips-linux-gnu-objdump", *args, self.path], check=True,
                              capture_output=True, text=True).stdout

    def target(self, i):
        """Where the jump or branch at instruction `i` goes: (offset in the function, None),
        or (None, symbol name) when it leaves the function."""
        word, reloc, sym = self.code[i]
        label = re.match(r"\.L([0-9A-F]{8})$", sym or "")
        if sym and sym not in self.symbols and not label:
            return None, sym
        base = self.symbols[sym] - self.start if sym in self.symbols else label and int(label.group(1), 16) - self.vram
        if reloc == "R_MIPS_26":
            offset = base + ((word & 0x03FFFFFF) << 2)
        elif reloc == "R_MIPS_PC16":
            offset = base + 4 * (signed16(word) + 1)
        else:
            offset = 4 * (i + 1 + signed16(word))
        if 0 <= offset < 4 * len(self.code):
            return offset, None
        names = [n for n, v in self.symbols.items() if v == offset + self.start and not n.startswith(".")]
        return None, names[0] if names else sym

    def table(self, offset, count):
        """`count` entries of the jump table at `offset` in .rodata, as function offsets."""
        relocs = dict(re.findall(r"^([0-9a-f]{8}) R_MIPS_32\s+(\S+)", self.objdump("-r", "-j", ".rodata"), re.M))
        data = bytearray()
        for row in re.findall(r"^ [0-9a-f]+ ((?:[0-9a-f]+ ){1,4})", self.objdump("-s", "-j", ".rodata"), re.M):
            data += bytes.fromhex(row.replace(" ", ""))
        out = []
        for at in range(offset, offset + 4 * count, 4):
            if relocs.get("%08x" % at) != ".text":
                return None
            out.append(struct.unpack_from("<I", data, at)[0] - self.start)
        return out


def function_vram(binary, func):
    """The original's address of `func`, from the first line of its splat .s file."""
    for path in pathlib.Path("asm", binary).rglob(func + ".s"):
        m = re.search(r"^glabel %s\n\s*/\* \w+ (\w{8}) " % func, path.read_text(errors="replace"), re.M)
        if m:
            return int(m.group(1), 16)
    sys.exit("reloc_only: no asm/%s/**/%s.s" % (binary, func))


def original_table(binary, name):
    """The addresses in the original's jump table `name`, from asm/."""
    for path in pathlib.Path("asm", binary).rglob("*.s"):
        m = re.search(r"^dlabel %s\n((?:.*\.word .*\n)+)" % name, path.read_text(errors="replace"), re.M)
        if m:
            return [int(a, 16) for a in re.findall(r"\.word \.L([0-9A-F]{8})", m.group(1))]
    return None


def signed16(word):
    return (word & 0x7FFF) - (word & 0x8000)


def reloc_only(a, b, binary):
    if len(a.code) != len(b.code):
        return False
    tables = {}  # original table name -> its offset in the compiled .rodata
    hi = 0
    for i, ((wa, ta, sa), (wb, tb, sb)) in enumerate(zip(a.code, b.code)):
        # a branch is relative in one object and may be a relocation in the other
        branch = "R_MIPS_PC16" in (ta, tb)
        if not branch and (ta != tb or ta not in KEPT):
            return False
        mask = KEPT["R_MIPS_PC16" if branch else ta]
        if wa & mask != wb & mask:
            return False
        if (branch or ta == "R_MIPS_26") and a.target(i) != b.target(i):
            return False
        if ta == "R_MIPS_HI16" and sb == ".rodata":
            hi = (wb & 0xFFFF) << 16
        if ta == "R_MIPS_LO16" and sa.startswith("jtbl_"):
            if sb != ".rodata":
                return False
            tables[sa] = hi + signed16(wb)
    # every `jr` that is not a return is a switch, and needs its table checked
    switches = sum(w & 0xFC1FFFFF == 8 and w >> 21 & 31 != 31 for w, _, _ in a.code)
    if len(tables) < switches:
        return False
    for name, offset in tables.items():
        want = original_table(binary, name)
        if not want or b.table(offset, len(want)) != [w - a.vram for w in want]:
            return False
    return True


def main():
    original, compiled, unit, func = sys.argv[1:]
    binary = unit.split("/")[0]
    vram = function_vram(binary, func)
    sys.exit(0 if reloc_only(Obj(original, func, vram), Obj(compiled, func, vram), binary) else 1)


if __name__ == "__main__":
    main()
