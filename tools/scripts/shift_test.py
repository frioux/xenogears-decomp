#!/usr/bin/env python3
"""Insert padding, relink the shiftable build, and report what did not follow (`make shift-test`).

    tools/scripts/shift_test.py         (in the build container, after `make build`)

Experiments, each compared word by word with the unshifted shiftable build:

  <bin>+N          N bytes (0x40, 0x1000) at the start of .text of the main exe, of field
                   (a main overlay) and of menu (a menu-family overlay)
  <bin>@start+0x40 the same three, ahead of .rodata, so that what points into rodata
                   has something to follow too
  bases+0x40       every fixed load address raised by 0x40 (menu family, lib_gear, what
                   battle loads, the debug overlays): finds the literals that repeat them

Both links give the address of every input section, so every original address has a known
new one; a reference is a hit when what it referred to moved and the reference does not
say the new address.

A relocated reference is checked by its symbol: did the symbol move as far as its target?
An unrelocated one is looked at as a number: aligned words of data and rodata; in code,
jal/j targets, the address a lui and its addiu/ori/load/store make (also through an addu
index), a lone lui that is a load address, and gp-relative operands. A value is also
tried negated, when that is exactly a symbol. The PS-X EXE header is checked field by
field.

A relocation can also be wrong by being there: splat reads any word that looks like an
address as a symbol, and in a byte stream (compressed data, a font) the relink then
rewrites it. config/reloc_addrs.txt takes such a relocation back.

Classes:
  linker-script constant           relocated, but against a number (or a wrong anchor)
  literal in C                     no relocation, from a C object
  literal in assembly source       the same, in a function config/not_c.tsv lists
  raw pointer word in extracted data   no relocation, from an object splat extracted
  table in the exe                 an exe data word pointing into an overlay, its bss or
                                   the heap
  fixed address                    a number from include/system/memory_map.h: an address
                                   that does not depend on the link (only the bases+0x40
                                   experiment, which moves them by force, can hit it)
  header field                     the PS-X EXE header
  relocation in a byte stream      an extracted data word the relink rewrites, in an object
                                   that is compressed, listed as not holding pointers, or
                                   otherwise free of them

Written to build/shift/: report.tsv (the worklist), coincidental.tsv (hits that cannot
be pointers, with the reason), summary.tsv, and literals.tsv: every unrelocated RAM address
in code built from src/, including fixed ones no experiment moves (stack, debug buffers). A raw word has no type, so
some hits in report.tsv may still be data that merely looks like an address: those
pointing exactly at a symbol (`exact`) are the likely real ones.

Memory extents used to decide what an address refers to: a binary ends where its link says
its bss ends. Where binaries share memory, `also` lists the others the address could
mean. Nothing here runs the game: an address computed at run time from parts this does
not decode is not seen.
"""
import bisect
import collections
import re
import struct
import sys
import pathlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from elfmini import SHF_ALLOC, SHT_PROGBITS, Elf
from shiftable import EXE, ROOT, SHIFT, Project, ident, output_name

TARGETS = [EXE, "field", "menu"]
SIZES = [0x40, 0x1000]
# A byte stream that splat happened to read a pointer in is at least this long, in words,
# and has only that one: real tables this long are mostly pointers.
LONE_POINTER_WORDS = 64
# data symbols whose words are a byte stream, so never pointers
NOT_POINTERS = {
    "g_PublishedByLogoCompressed": "LZSS stream",
    "g_EmbeddedFontFile": "font file (glyph bitmaps)",
    "g_BuiltinArchiveTable": "archive directory (sector and size records)",
}
R_MIPS_32, R_MIPS_26, R_MIPS_HI16, R_MIPS_LO16, R_MIPS_GPREL16 = 2, 4, 5, 6, 7
# opcodes whose rs + signed 16-bit immediate is an address (or addiu), and ori
ADDRESS_OPS = {0x09, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x28, 0x29, 0x2A, 0x2B, 0x2E, 0x32, 0x3A}
ORI, LUI, GP = 0x0D, 0x0F, 28


def is_lzss(data):
    """Whether `data` is one LZSS stream (src/slus_006.64/util/LZSSDecompress.s), but for
    up to three bytes of padding."""
    if len(data) < 8:
        return False
    size, at, out = int.from_bytes(data[:4], "little"), 4, 0
    if not 0 < size <= 0x200000:
        return False
    while out < size:
        if at >= len(data):
            return False
        flags, at = data[at], at + 1
        for bit in range(8):
            if flags >> bit & 1:
                if at + 2 > len(data):
                    return False
                out, at = out + (data[at + 1] >> 4) + 3, at + 2
            else:
                out, at = out + 1, at + 1
    return out == size and len(data) - 3 <= at <= len(data)


def sext(value):
    return (value & 0xFFFF) - ((value & 0x8000) << 1)


class Image:
    """The loaded bytes of a linked ELF."""

    def __init__(self, path):
        elf = Elf(path)
        self.elf = elf
        self.parts = sorted((s["addr"], elf.contents(s)) for s in elf.sections
                            if s["type"] == SHT_PROGBITS and s["flags"] & SHF_ALLOC)
        self.bases = [base for base, _ in self.parts]

    def word(self, address):
        i = bisect.bisect_right(self.bases, address) - 1
        base, data = self.parts[i]
        return struct.unpack_from("<I", data, address - base)[0]


class Binary:
    """One binary in the unshifted build: its input sections, symbols and extent."""

    def __init__(self, project, name, linked):
        self.name = name
        binary = project.binaries[name]
        self.linked = linked
        self.image = Image(SHIFT / "out" / f"{name}.elf")
        objects = {}
        self.inputs = []  # (start, size, object, section name, relocations), in memory order
        for k, (path, section) in enumerate(binary.inputs):
            if name == EXE and path.endswith("/header.s.o"):
                continue
            elf = objects.setdefault(path, Elf(ROOT / path))
            for index, s in enumerate(elf.sections):
                if s["name"] == section and s["size"]:
                    self.inputs.append((linked.starts[k], s["size"], path, section,
                                        elf.relocations(index), k))
        self.inputs.sort(key=lambda r: r[0])
        self.starts = [r[0] for r in self.inputs]
        # (address, input line) of every input section, empty ones too
        self.marks = sorted((a, k) for k, a in enumerate(linked.starts) if a >= 0x80000000)
        self.mark_addresses = [a for a, _ in self.marks]
        values = self.image.elf.values()
        self.symbols = sorted((v, n) for n, v in values.items()
                              if v >= 0x80000000 and not n.startswith(("__shift_", "."))
                              and not n.endswith(("_START", "_END", "_VRAM", "_SIZE")))
        self.addresses = [v for v, _ in self.symbols]
        self.code = [(r[0], r[0] + r[1]) for r in self.inputs if r[3] == ".text"]
        self.base = linked.base
        self.load = next(s["addr"] for s in self.image.elf.sections if s["name"] == (".main" if name == EXE else f".{name}"))
        self.values = values
        self.end = None  # one past the last address the binary owns, set by the caller

    def names(self, address):
        i = bisect.bisect_right(self.addresses, address) - 1
        if i < 0:
            return "?"
        value = self.addresses[i]
        first = bisect.bisect_left(self.addresses, value)
        return f"{self.symbols[first][1]}+{address - value:#x}" if address != value else self.symbols[first][1]

    def is_symbol(self, address):
        i = bisect.bisect_left(self.addresses, address)
        return i < len(self.addresses) and self.addresses[i] == address


class Shift:
    """Where the unshifted build's addresses are in one shifted build."""

    def __init__(self, binaries, linked, images):
        self.binaries, self.linked, self.images = binaries, linked, images

    def load(self, name):
        """The shifted build's load address of `name`."""
        return next(s["addr"] for s in self.images[name].elf.sections
                    if s["name"] == (".main" if name == EXE else f".{name}"))

    def __call__(self, name, address):
        binary, new = self.binaries[name], self.linked[name]
        old = binary.linked
        if address >= old.end:  # bss no section holds, and the heap: after the image
            return address - old.end + new.end
        i = bisect.bisect_right(binary.mark_addresses, address) - 1
        if i < 0:
            return address
        k = binary.marks[i][1]
        return address - old.starts[k] + new.starts[k]


class Test:
    def __init__(self):
        self.project = Project()
        self.origin, pass0 = self.project.prepare()
        self.linked, self.imports = self.project.link_all(SHIFT, self.origin, pass0)
        self.project.compare(SHIFT / "out", "the unshifted shiftable build")
        self.binaries = {n: Binary(self.project, n, self.linked[n]) for n in self.project.binaries}
        self.by_id = {ident(n): n for n in self.binaries}
        self.not_c = {tuple(line.split("\t")[:2])[-1]
                      for line in (ROOT / "config" / "not_c.tsv").read_text().splitlines()
                      if line and not line.startswith("#")}
        self.configured = collections.defaultdict(set)
        for binary in self.project.binaries.values():
            for symbol, number in binary.numbers.items():
                self.configured[number].add(symbol)
        self._extents()

    def _extents(self):
        for binary in self.binaries.values():
            binary.end = binary.linked.end
        self.binaries[EXE].end += 1  # its end is the heap start, which is named
        # include/system/memory_map.h's addresses, as code holds them: themselves, without
        # the segment bits, and negated
        header = (ROOT / "include" / "system" / "memory_map.h").read_text()
        values = [int(v, 16) for v in re.findall(r"^#define \w+_ADDR\s+(0x[0-9A-Fa-f]+)", header, re.M)]
        self.fixed = set(values)

    # -- finding hits -------------------------------------------------------------------

    def visible(self, name):
        if name == EXE:
            return list(self.binaries)
        return [name] + self.project.binaries[name].deps

    def owner(self, name, symbol):
        """The binary a relocation against `symbol` in `name` refers to, or None."""
        if symbol == "_gp":
            return EXE
        if symbol in self.imports[name]:
            kind, _, rest = self.imports[name][symbol][1].partition(":")
            if kind in ("elf", "link"):
                return rest
            if kind in ("anchor", "tail"):
                anchor = rest.split("+")[0].removeprefix("__shift_")
                return self.by_id[anchor.rsplit("_", 1)[0]]
            return None
        return name

    def judge(self, name, shift, old, new):
        """(owner, expected, others) if the unrelocated number old->new failed to follow."""
        containing = [b for b in self.visible(name)
                      if self.binaries[b].base <= old < self.binaries[b].end]
        if any(old == self.binaries[b].load and shift.load(b) == old for b in containing):
            return None  # it is the load address of a binary that stayed put
        if name in containing:
            containing = [name]
        for b in containing:
            if old == self.binaries[b].load and new == shift.load(b):
                return None
        moved = [b for b in containing
                 if (shift.load(b) if old == self.binaries[b].load else shift(b, old)) != old]
        if not moved or any(new == shift(b, old) for b in moved):
            return None
        return moved[0], shift(moved[0], old), [b for b in containing if b != moved[0]]

    def relocated(self, name, shift, symbol):
        """(value, new value, (owner, expected, [])) if `symbol` did not move with its target."""
        binary = self.binaries[name]
        if symbol.startswith(".") or symbol not in binary.values:
            return None  # a section or local symbol: moves with its object
        old, new = binary.values[symbol], shift.linked[name].values[symbol]
        owner = self.owner(name, symbol)
        if owner is None:  # a number
            owners = [b for b in self.visible(name)
                      if self.binaries[b].base <= old < self.binaries[b].end]
            moved = [b for b in owners if shift(b, old) != old]
            if not moved or name in owners and name not in moved:
                return None
            owner = moved[0]
        expected = shift(owner, old)
        return None if new == expected else (old, new, (owner, expected, []))

    def scan(self, shift, images):
        for name, binary in self.binaries.items():
            new_starts = shift.linked[name].starts
            image = images[name]
            for start, size, path, section, relocations, k in binary.inputs:
                if section in (".bss", ".sbss"):
                    continue
                new_start = new_starts[k]
                words = range(0, size & ~3, 4)
                for off, reloc in sorted(relocations.items()):
                    if hit := self.relocated(name, shift, reloc[1]):
                        value, new, verdict = hit
                        yield (name, path, section, start + off, value, new, "relocation", reloc, verdict)
                if section == ".text":
                    yield from self.scan_code(shift, binary, image, start, new_start, words, path, relocations)
                    continue
                for off in words:
                    if off in relocations:
                        continue
                    old = binary.image.word(start + off)
                    new = image.word(new_start + off)
                    hit = self.judge(name, shift, old, new)
                    if hit:
                        yield (name, path, section, start + off, old, new, "word", None, hit)
                    elif old >= 0x40000000 and (hit := self.negated(name, shift, old, new)):
                        yield (name, path, section, start + off, -old & 0xFFFFFFFF, new, "negated word", None, hit)

    def negated(self, name, shift, old, new):
        value = -old & 0xFFFFFFFF
        for b in self.visible(name):
            binary = self.binaries[b]
            if binary.base <= value < binary.end and (value == binary.load or binary.is_symbol(value)):
                expected = shift.load(b) if value == binary.load else shift(b, value)
                if expected != value and -new & 0xFFFFFFFF != expected:
                    return b, expected, []
        return None

    def scan_code(self, shift, binary, image, start, new_start, words, path, relocations):
        name = binary.name
        gp, new_gp = binary.linked.gp, shift.linked[name].gp
        high = {}  # register -> (old upper half, new upper half, offset of the lui)
        lone, used = {}, set()  # unrelocated lui that are load addresses; those a low half used
        for off in words:
            if start + off in self.functions[name]:
                high = {}
            old = binary.image.word(start + off)
            new = image.word(new_start + off)
            relocated = off in relocations
            op, rs, rt, rd, imm = old >> 26, old >> 21 & 31, old >> 16 & 31, old >> 11 & 31, old & 0xFFFF
            site = (name, path, ".text", start + off)
            if op in (2, 3):
                if not relocated:
                    target = (start + off & 0xF0000000) | (old & 0x3FFFFFF) << 2
                    new_target = (new_start + off & 0xF0000000) | (new & 0x3FFFFFF) << 2
                    if hit := self.judge(name, shift, target, new_target):
                        yield (*site, target, new_target, "jal" if op == 3 else "j", None, hit)
                continue
            if op == LUI:
                high[rt] = (imm << 16, (new & 0xFFFF) << 16, off)
                loads = {self.binaries[b].load for b in self.visible(name)}
                if not relocated and (imm << 16 in loads or -(imm << 16) & 0xFFFFFFFF in loads):
                    lone[off] = (imm << 16, (new & 0xFFFF) << 16)
                continue
            if op in ADDRESS_OPS or op == ORI:
                pair = None
                if rs in high:
                    hi, new_hi, lui = high[rs]
                    used.add(lui)
                    # either half relocated: the relocation is what was checked
                    if not relocated and lui not in relocations:
                        if op == ORI:
                            pair = (hi | imm, new_hi | (new & 0xFFFF), "lui/ori")
                        else:
                            pair = (hi + sext(imm) & 0xFFFFFFFF, new_hi + sext(new) & 0xFFFFFFFF, "lui pair")
                elif rs == GP and op != ORI and not relocated:
                    pair = (gp + sext(imm) & 0xFFFFFFFF, new_gp + sext(new) & 0xFFFFFFFF, "gp-relative")
                if pair:
                    value, new_value, kind = pair
                    if hit := self.judge(name, shift, value, new_value):
                        yield (*site, value, new_value, kind, None, hit)
                    elif value >= 0x40000000 and (hit := self.negated(name, shift, value, new_value)):
                        yield (*site, -value & 0xFFFFFFFF, new_value, "negated " + kind, None, hit)
            # what the instruction writes no longer holds its lui's half
            if op == 0:
                funct = old & 63
                if funct in (0x21, 0x20) and (rs in high) != (rt in high):
                    high[rd] = high[rs if rs in high else rt]
                elif funct != 8:
                    high.pop(rd, None)
            elif op in (0x08, 0x09, 0x0A, 0x0B, 0x0C, ORI, 0x0E) or 0x20 <= op <= 0x26:
                high.pop(rt, None)
        for off, (value, new_value) in lone.items():
            if off in used:
                continue
            if hit := self.judge(name, shift, value, new_value):
                yield (name, path, ".text", start + off, value, new_value, "lone lui", None, hit)
            elif hit := self.negated(name, shift, value, new_value):
                yield (name, path, ".text", start + off, -value & 0xFFFFFFFF, new_value, "negated lone lui",
                       None, hit)

    def header(self, shift, out):
        old = (SHIFT / "out" / EXE).read_bytes()
        new = (out / EXE).read_bytes()
        expected = {"pc0": (0x10, shift(EXE, struct.unpack_from("<I", old, 0x10)[0])),
                    "gp0": (0x14, 0), "t_addr": (0x18, shift.load(EXE)),
                    "t_size": (0x1C, len(new) - 0x800), "s_addr": (0x30, struct.unpack_from("<I", old, 0x30)[0])}
        for field, (offset, want) in expected.items():
            value = struct.unpack_from("<I", new, offset)[0]
            if value != want:
                yield (EXE, "header", field, offset, struct.unpack_from("<I", old, offset)[0], value, "header",
                       None, (EXE, want, []))

    # -- relocations that should not be there ----------------------------------------------

    def byte_streams(self):
        """Report rows for data words splat extracted as pointers although the object holding
        them is a byte stream. Such a word "follows" a shift, which changes the data."""
        for name, binary in self.binaries.items():
            for start, size, path, section, relocations, _ in binary.inputs:
                if section == ".text" or not path.startswith("build/asm/"):
                    continue
                words = collections.defaultdict(list)  # object start -> relocated words in it
                for off, (kind, symbol) in relocations.items():
                    i = bisect.bisect_right(binary.addresses, start + off) - 1
                    first = max(binary.addresses[i], start) if i >= 0 else start
                    if kind == R_MIPS_32:
                        words[first].append((start + off, symbol))
                for first, sites in sorted(words.items()):
                    i = bisect.bisect_right(binary.addresses, first)
                    end = min(binary.addresses[i] if i < len(binary.addresses) else start + size, start + size)
                    data = b"".join(binary.image.word(a).to_bytes(4, "little") for a in range(first, end & ~3, 4))
                    label = binary.names(first).split("+")[0]
                    if label in NOT_POINTERS:
                        reason = NOT_POINTERS[label]
                    elif is_lzss(data):
                        reason = "parses as an LZSS stream"
                    elif len(sites) == 1 and len(data) >= 4 * LONE_POINTER_WORDS:
                        reason = f"the only pointer in {len(data) // 4} words"
                    else:
                        continue
                    for site, symbol in sites:
                        value = f"{binary.image.word(site):#010x}"
                        yield ("any", "relocation in a byte stream", name, path.removeprefix("build/"), section,
                               binary.names(site), f"{site:#010x}", reason, value, value, value, name,
                               binary.names(int(value, 16)), "interior", "", symbol)

    # -- literals, whether or not an experiment moves them ----------------------------------

    def literals(self):
        """Every unrelocated RAM address that C or assembly source code spells out."""
        for name, binary in self.binaries.items():
            for start, size, path, section, relocations, _ in binary.inputs:
                if section != ".text" or not path.startswith("build/src/"):
                    continue
                high, lone = {}, {}
                for off in range(0, size & ~3, 4):
                    if start + off in self.functions[name]:
                        high = {}
                    word = binary.image.word(start + off)
                    op, rs, rt, imm = word >> 26, word >> 21 & 31, word >> 16 & 31, word & 0xFFFF
                    if op == LUI and off not in relocations:
                        high[rt] = imm << 16
                        lone[off] = imm << 16
                        high[rt, "at"] = off
                    elif (op in ADDRESS_OPS or op == ORI) and rs in high and off not in relocations:
                        lone.pop(high[rs, "at"], None)
                        value = (high[rs] | imm) if op == ORI else high[rs] + sext(imm) & 0xFFFFFFFF
                        yield from self._literal(name, path, binary, start + off, value)
                        if rt == rs:
                            del high[rs]
                    elif op in (0x09, ORI, LUI) or 0x20 <= op <= 0x26:
                        high.pop(rt, None)
                for off, value in lone.items():
                    yield from self._literal(name, path, binary, start + off, value)

    def _literal(self, name, path, binary, site, value):
        loads = {b.load for b in self.binaries.values()}
        for spelled, address in (("", value), ("negated", -value & 0xFFFFFFFF)):
            # RAM past the kernel; a negated one only counts when it lands on a load address
            if not 0x80010000 <= address < 0x80800000 or address & 3 or spelled and address not in loads:
                continue
            yield (name, path.removeprefix("build/"), binary.names(site).split("+")[0], f"{site:#010x}",
                   f"{address:#010x}", spelled)

    # -- reporting ------------------------------------------------------------------------

    def classify(self, name, path, section, site, value, reloc, owner, function):
        if path == "header":
            return "header field"
        if reloc:
            return "linker-script constant"
        heap = value >= self.binaries[EXE].end - 1
        if value in self.fixed and path.startswith("build/src/"):
            return "fixed address"
        if name == EXE and section != ".text" and (owner != EXE or heap):
            return "table in the exe"
        if function in self.not_c:
            return "literal in assembly source"
        if path.startswith("build/src/"):
            return "literal in C"
        return "raw pointer word in extracted data"

    def _arrived(self, experiment, shift, pads):
        for key, size in pads.items():
            name, _, where = key.partition("@")
            binary = self.binaries[name]
            if where == "base":
                moved = shift.load(name) - binary.load
            elif where == "start":
                moved = shift(name, binary.inputs[0][0]) - binary.inputs[0][0]
            else:
                moved = shift(name, binary.code[0][0]) - binary.code[0][0]
            if moved != size:
                raise SystemExit(f"{experiment}: the padding did not arrive in {name}")

    def run(self):
        self.functions = {}
        for name, binary in self.binaries.items():
            self.functions[name] = {v for n, v, _, info, x in binary.image.elf.symbols
                                    if info & 15 == 2 and n}
        rows, coincidental = list(self.byte_streams()), []
        print(f"relocations in byte streams: {len(rows)}", flush=True)
        fixed = [n for n in self.binaries if n != EXE and n not in self.project.memory.follows]
        experiments = [(f"{t}+{n:#x}", {t: n}) for t in TARGETS for n in SIZES]
        experiments += [(f"{t}@start+0x40", {f"{t}@start": 0x40}) for t in TARGETS]
        experiments += [("bases+0x40", {f"{n}@base": 0x40 for n in fixed})]
        for experiment, pads in experiments:
            directory = SHIFT / "test" / experiment
            linked, _ = self.project.link_all(directory, self.origin, self.linked, pads)
            images = {n: Image(directory / "out" / f"{n}.elf") for n in self.binaries}
            shift = Shift(self.binaries, linked, images)
            self._arrived(experiment, shift, pads)
            hits = list(self.header(shift, directory / "out")) + list(self.scan(shift, images))
            for name, path, section, site, value, new, kind, reloc, (owner, expected, also) in hits:
                binary = self.binaries[name]
                where = binary.names(site) if path != "header" else section
                cls = self.classify(name, path, section, site, value, reloc, owner, where.split("+")[0])
                there = self.binaries[owner]
                pointed = there.names(value)
                if value >= there.linked.end and value in self.configured:
                    pointed = "/".join(sorted(self.configured[value]))
                exact = there.is_symbol(value) or value in self.configured
                symbol = where.split("+")[0]
                row = (experiment, cls, name, path.removeprefix("build/"), section, where, f"{site:#010x}",
                       kind, f"{value:#010x}", f"{new:#010x}", f"{expected:#010x}", owner, pointed,
                       "exact" if exact else "interior", ",".join(also), reloc[1] if reloc else "")
                reason = None
                if kind.endswith("word"):
                    if value & 3 and any(a <= value < b for a, b in there.code):
                        reason = "unaligned address inside code"
                    elif symbol in NOT_POINTERS:
                        reason = NOT_POINTERS[symbol]
                if reason:
                    coincidental.append((*row, reason))
                else:
                    rows.append(row)
            print(f"{experiment}: {len(hits)} hits", flush=True)
        return rows, coincidental


def write(path, rows, extra=""):
    header = ("experiment\tclass\tbinary\tobject\tsection\tin\taddress\tkind\tvalue\tshifted_value\t"
              f"expected\ttarget_binary\ttarget\tfit\talso\trelocation{extra}\n")
    path.write_text(header + "".join("\t".join(r) + "\n" for r in rows))


def main():
    test = Test()
    rows, coincidental = test.run()
    literals = list(test.literals())
    (SHIFT / "literals.tsv").write_text("binary\tobject\tfunction\taddress\tvalue\tspelled\n" + "".join(
        "\t".join(r) + "\n" for r in literals))
    write(SHIFT / "report.tsv", rows)
    write(SHIFT / "coincidental.tsv", coincidental, "\treason")

    counts = collections.Counter((r[0], r[1], r[2]) for r in rows)
    exact = collections.Counter((r[0], r[1], r[2]) for r in rows if r[13] == "exact")
    (SHIFT / "summary.tsv").write_text("experiment\tclass\tbinary\thits\texact\n" + "".join(
        f"{e}\t{c}\t{b}\t{n}\t{exact[e, c, b]}\n" for (e, c, b), n in sorted(counts.items())))
    for experiment in dict.fromkeys(r[0] for r in rows):
        classes = collections.defaultdict(collections.Counter)
        for (e, c, b), n in counts.items():
            if e == experiment:
                classes[c][b] += n
        total = sum(sum(v.values()) for v in classes.values())
        skipped = sum(1 for r in coincidental if r[0] == experiment)
        print(f"\n{experiment}: {total} hits ({skipped} coincidental listed apart)")
        for cls, binaries in sorted(classes.items(), key=lambda i: -sum(i[1].values())):
            most = ", ".join(f"{b} {n}" for b, n in binaries.most_common())
            print(f"  {cls}: {sum(binaries.values())} ({most})")
    print(f"\n{len(literals)} RAM addresses spelled out in source code, moved or not: {SHIFT / 'literals.tsv'}")
    print(f"worklist: {SHIFT / 'report.tsv'}")


if __name__ == "__main__":
    main()
