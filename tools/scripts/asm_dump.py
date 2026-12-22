#!/usr/bin/env python3
"""Compare one function of two object files the way the linker would see it.

    tools/scripts/asm_dump.py <original.dump> <compiled.dump> <unit> <Func> <left> <right>

A dump is the output of the shell command `dump_command(object)`. diff_func.sh and variants.py
use this module. Each instruction becomes one line with its relocations applied: a `%hi`/`%lo`
or `%gp_rel` operand, a `j`/`jal` and a jump table are spelled by the address they resolve to,
a branch by its offset in the function. So `g_Block+0x2` and `D_800C3E0E` compare equal when
they are the same address, and a branch or a switch case that goes elsewhere does not.

Addresses come from config/symbol_addrs.{slus_006.64,<bin>}.txt, linker/undefined_*_auto.<bin>.txt
and names that carry their address (D_, func_, jtbl_, .L). A symbol with no known address (a
unit's own `.rodata` or `.bss`) is spelled `{name+addend}`; it compares equal to anything in the
same place, and the verdict is then RELOC-ONLY, which check_bin.sh decides.

The command line writes the two listings to <left> and <right> and exits 0 (MATCH),
3 (RELOC-ONLY), 4 (MISMATCH), 5 (<Func> not in the original) or 6 (not in the compiled object).
"""
import collections
import difflib
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]

# text: the line compared; shape: the same with the operand a relocation can fill left out;
# symbol: the relocation's own spelling, for reading a diff
Line = collections.namedtuple("Line", "text shape symbol")
# start: offset in .text; insns: [(address, word, text)]
Function = collections.namedtuple("Function", "start insns")

HEADER = re.compile(r"^([0-9a-f]+) <([^>]+)>:$")
INSN = re.compile(r"^ *([0-9a-f]+):\t([0-9a-f]{8}) *\t(.*)$")
SYMBOL = re.compile(r"^([0-9a-f]{8}) .{7} (\S+)\t[0-9a-f]+ (\S+)$")
RELOC = re.compile(r"^([0-9a-f]{8}) (R_MIPS_\w+)\s+(\S+)$")
RODATA = re.compile(r"^ [0-9a-f]+ ((?:[0-9a-f]+ ){1,4})")
IMM = re.compile(r"(-?(?:0x[0-9a-f]+|\d+))(\(\w+\))?$")
TARGET = re.compile(r"[0-9a-f]+ <[^>]*>$")
NAMED = re.compile(r"(?:(?:D|func|jtbl)_|\.L)([0-9A-F]{8})$")


def dump_command(obj):
    """The shell command whose output `Object` reads."""
    return ("{ mips-linux-gnu-objdump -t -r %(o)s && mips-linux-gnu-objdump -d -z -j .text %(o)s && "
            "{ mips-linux-gnu-objdump -s -j .rodata %(o)s 2>/dev/null || true; }; }" % {"o": obj})


class Object:
    """One object file's functions, symbols, relocations and .rodata."""

    def __init__(self, dump):
        self.functions = {}
        self.symbols = {".text": 0}  # defined in .text: name -> offset
        self.relocs = {}  # .text offset -> (type, symbol)
        self.paired = {}  # offset of a HI16 -> offset of the LO16 that completes its addend
        self.rodata_relocs = {}
        self.rodata = bytearray()
        section, function, waiting = None, None, []
        for line in dump.splitlines():
            if line.startswith("RELOCATION RECORDS FOR"):
                section = line.split("[")[1].split("]")[0]
                continue
            if line.startswith("Contents of section"):
                section = "contents"
                continue
            symbol = SYMBOL.match(line)
            if symbol:
                if symbol.group(2) == ".text":
                    self.symbols[symbol.group(3)] = int(symbol.group(1), 16)
                continue
            reloc = RELOC.match(line)
            if reloc:
                at, kind, name = int(reloc.group(1), 16), reloc.group(2), reloc.group(3)
                if section == ".rodata":
                    self.rodata_relocs[at] = name
                elif section == ".text":
                    self.relocs[at] = (kind, name)
                    # the table lists each HI16 right before the LO16 the linker pairs it with
                    if kind == "R_MIPS_HI16":
                        waiting.append(at)
                    elif kind == "R_MIPS_LO16":
                        self.paired.update((hi, at) for hi in waiting)
                        waiting = []
                continue
            row = section == "contents" and RODATA.match(line)
            if row:
                self.rodata += bytes.fromhex(row.group(1).replace(" ", ""))
                continue
            header, insn = HEADER.match(line), INSN.match(line)
            if header:
                if not header.group(2).startswith("."):
                    function = self.functions[header.group(2)] = Function(int(header.group(1), 16), [])
            elif insn and function:
                function.insns.append((int(insn.group(1), 16), int(insn.group(2), 16), insn.group(3)))
        self.words = {at: word for f in self.functions.values() for at, word, _ in f.insns}


def symbol_table(binary):
    """{name: address} of one binary; its own tables override the main executable's."""
    out = {}
    for path in ["config/symbol_addrs.slus_006.64.txt", "config/symbol_addrs.%s.txt" % binary,
                 "linker/undefined_funcs_auto.%s.txt" % binary, "linker/undefined_syms_auto.%s.txt" % binary]:
        if (ROOT / path).is_file():
            for name, address in re.findall(r"^([\w.]+)\s*=\s*0x([0-9A-Fa-f]+)\s*;", (ROOT / path).read_text(), re.M):
                out[name] = int(address, 16)
    return out


class Original:
    """What the retail side of one function says: its address and its jump tables."""

    def __init__(self, unit, func):
        binary = unit.split("/")[0]
        self.addresses = symbol_table(binary)
        self.vram = self.addresses.get(func)
        self.tables = {}  # jtbl name -> the addresses of its cases
        for path in pathlib.Path(ROOT, "asm", binary).rglob("*.s"):
            text = path.read_text(errors="replace")
            for name, words in re.findall(r"^dlabel (jtbl_\w+)\n((?:.*\.word .*\n)+)", text, re.M):
                self.tables[name] = [int(a, 16) for a in re.findall(r"\.word \.L([0-9A-F]{8})", words)]
            if path.stem == func:
                glabel = re.search(r"^glabel %s\n\s*/\* \w+ (\w{8}) " % func, text, re.M)
                if glabel:
                    self.vram = int(glabel.group(1), 16)
        if self.vram is None:
            named = NAMED.match(func)
            if not named:
                sys.exit("asm_dump: no address for %s (no asm/%s/**/%s.s)" % (func, binary, func))
            self.vram = int(named.group(1), 16)

    def address(self, name):
        if name in self.addresses:
            return self.addresses[name]
        named = NAMED.match(name)
        return int(named.group(1), 16) if named else None


def signed16(value):
    return (value & 0x7FFF) - (value & 0x8000)


def table_refs(obj, function, original):
    """The jump tables a function refers to, in order of first use: (symbol, offset) of each
    `%lo` against a jtbl_ name or against .rodata words that point back into .text."""
    out = []
    for at, word, _ in function.insns:
        kind, symbol = obj.relocs.get(at, (None, None))
        if kind != "R_MIPS_LO16":
            continue
        ref = symbol, signed16(word)
        table = symbol in original.tables or symbol == ".rodata" and obj.rodata_relocs.get(ref[1]) == ".text"
        if table and ref not in out:
            out.append(ref)
    return out


def function_lines(obj, name, original, tables=()):
    """The Lines of function `name` in `obj`, or None. `tables` are the original function's
    jump tables [(address, [case offsets])], in order, for the compiled side to be held to."""
    function = obj.functions.get(name)
    if function is None:
        return None
    start, size = function.start, 4 * len(function.insns)
    vram = original.vram

    def address_of(symbol):
        """The linked address of a symbol of this object, or None."""
        if symbol == name:
            return vram
        address = original.address(symbol)
        if address is None and symbol != ".text" and symbol in obj.symbols:
            names = [n for n, v in obj.symbols.items() if v == obj.symbols[symbol]]
            address = next((a for a in map(original.address, names) if a is not None), None)
        return address

    def offset_of(symbol, addend):
        """(offset from the function's start, None) or (None, unresolved spelling)."""
        if symbol in obj.symbols:  # defined in this object's .text
            at = obj.symbols[symbol] + addend
            if start <= at < start + size:
                return at - start, None
            symbol, addend = next((n for n, v in obj.symbols.items() if v == at and n != ".text"), symbol), 0
        address = address_of(symbol)
        if address is None:
            return None, "{%s+0x%x}" % (symbol, addend)
        return address + addend - vram, None

    def hi_lo_addend(at, word):
        """The addend a HI16 shares with its LO16."""
        low = obj.paired.get(at)
        return ((word & 0xFFFF) << 16) + (signed16(obj.words[low]) if low in obj.words else 0)

    # this function's jump tables: (".rodata", offset) -> the original table it equals
    found, table_lines = {}, []
    for number, (symbol, offset) in enumerate(table_refs(obj, function, original)):
        if symbol in original.tables:
            cases = [a - vram for a in original.tables[symbol]]
        elif number < len(tables):
            address, wanted = tables[number]
            cases = []
            for entry in range(offset, offset + 4 * len(wanted), 4):
                if obj.rodata_relocs.get(entry) != ".text" or entry + 4 > len(obj.rodata):
                    cases.append(None)
                else:
                    cases.append(int.from_bytes(obj.rodata[entry:entry + 4], "little") - start)
            if cases == wanted:
                found[symbol, offset] = address
        else:
            continue
        table_lines.append("jump table %d: %s" % (number, " ".join("?" if c is None else "+0x%x" % c for c in cases)))

    out = []
    for at, word, text in function.insns:
        text = text.replace("\t", " ").strip()
        kind, symbol = obj.relocs.get(at, (None, None))
        opcode = word >> 26
        # objdump's aliases hide which of two encodings this is
        if text.startswith("move ") and word & 0x3F == 0x25:
            text = "move.or" + text[4:]
        elif text.startswith("li ") and opcode == 0x0D:
            text = "li.ori" + text[2:]
        if opcode in (2, 3):  # j, jal
            addend = (word & 0x03FFFFFF) << 2
            if kind is None:
                offset, unknown = (vram & 0xF0000000 | addend) - vram, None
            else:
                offset, unknown = offset_of(symbol, addend)
            where = unknown or ("<+0x%x>" % offset if 0 <= offset < size else "0x%08x" % (vram + offset))
            shape = text.split()[0]
            text = "%s %s" % (shape, where)
        elif TARGET.search(text):  # a branch
            if kind == "R_MIPS_PC16":
                offset, unknown = offset_of(symbol, 4 * (signed16(word) + 1))
            else:
                offset, unknown = at - start + 4 * (signed16(word) + 1), None
            shape = TARGET.sub("", text)
            text = shape + (unknown or "<+0x%x>" % offset)
        else:
            value = None
            if kind in ("R_MIPS_LO16", "R_MIPS_HI16", "R_MIPS_GPREL16"):
                addend = hi_lo_addend(at, word) if kind == "R_MIPS_HI16" else signed16(word)
                address = address_of(symbol)
                if symbol == ".text":  # a static function of this object
                    at_name = next((n for n, v in obj.symbols.items() if v == addend and n != ".text"), None)
                    if at_name and address_of(at_name) is not None:
                        address, addend = address_of(at_name), 0
                if symbol == ".rodata":
                    offset = addend
                    if (symbol, offset) in found:
                        address, addend = found[symbol, offset], 0
                if address is None:
                    value = "{%s+0x%x}" % (symbol, addend)
                elif kind == "R_MIPS_HI16":
                    value = "0x%x" % (((address + addend + 0x8000) >> 16) & 0xFFFF)
                elif kind == "R_MIPS_GPREL16":
                    value = "gp:%08x" % ((address + addend) & 0xFFFFFFFF)
                else:
                    low = (address + addend) & 0xFFFF
                    value = "0x%x" % low if opcode in (0x0D, 0x0F) else "%d" % signed16(low)
            elif kind:
                value = "{%s %s}" % (kind, symbol)
            immediate = IMM.search(text)
            shape = text[:immediate.start()] + (immediate.group(2) or "") if immediate else text
            if value and immediate:
                text = text[:immediate.start()] + value + (immediate.group(2) or "")
            elif value:
                text += " " + value
        out.append(Line(text, shape, symbol))
    return out + [Line(t, t.split(":")[0], None) for t in table_lines]


def original_lines(obj, name, original):
    """(the Lines of the original function or None, its jump tables for `function_lines`)"""
    lines = function_lines(obj, name, original)
    if lines is None:
        return None, []
    refs = table_refs(obj, obj.functions[name], original)
    return lines, [(original.address(s), [a - original.vram for a in original.tables[s]]) for s, _ in refs]


def same(a, b):
    return a.text == b.text or a.shape == b.shape and ("{" in a.text or "{" in b.text)


def compare(left, right):
    """(indexes of the left lines that differ, indexes of the right lines that differ)"""
    matcher = difflib.SequenceMatcher(None, [x.shape for x in left], [x.shape for x in right], autojunk=False)
    differ_left, differ_right = [], []
    for tag, a, b, c, d in matcher.get_opcodes():
        if tag == "equal":
            for i, j in zip(range(a, b), range(c, d)):
                if not same(left[i], right[j]):
                    differ_left.append(i)
                    differ_right.append(j)
        else:
            differ_left += range(a, b)
            differ_right += range(c, d)
    return differ_left, differ_right


def listing(lines, differing):
    """Text to show: the lines that differ also carry the symbol their object named."""
    marked = set(differing)
    return "".join("%s%s\n" % (x.text, "    ; %s" % x.symbol if i in marked and x.symbol else "")
                   for i, x in enumerate(lines))


def main():
    if len(sys.argv) != 7:
        sys.exit(__doc__)
    target, base, unit, func, left_path, right_path = sys.argv[1:]
    original = Original(unit, func)
    left, tables = original_lines(Object(pathlib.Path(target).read_text()), func, original)
    if left is None:
        return 5
    right = function_lines(Object(pathlib.Path(base).read_text()), func, original, tables)
    differ_left, differ_right = compare(left, right or [])
    pathlib.Path(left_path).write_text(listing(left, differ_left if right else []))
    pathlib.Path(right_path).write_text(listing(right or [], differ_right))
    if right is None:
        return 6
    if differ_left or differ_right:
        return 4
    # A symbol with no address passes only where both sides spell it the same.
    return 3 if any(a.text != b.text for a, b in zip(left, right)) else 0


if __name__ == "__main__":
    sys.exit(main())
