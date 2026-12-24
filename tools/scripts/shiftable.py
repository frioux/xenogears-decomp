#!/usr/bin/env python3
"""Link the 25 binaries so that code and data can change size (`make shiftable`).

    tools/scripts/shiftable.py [--verify]       (in the build container, after `make configure`)
    tools/scripts/shiftable.py --pad slus_006.64=0x1000

It compiles the objects of the matching build and links them into build/shift/out, leaving
the matching link's build/out alone. On modified sources the matching link may fail (a new
reference between binaries has no number there); that is ignored here. --verify then requires every output to be byte-identical to build/out, which with
unchanged sources is what proves the mode. --pad <bin>=<bytes> inserts that many zero bytes
ahead of <bin>'s code and writes to build/shift/padded instead: a build in which everything
behind them has moved, for `make boot-test PAD=...` (shift_test.py's mechanism). Each binary's linker script is derived from
splat's linker/<bin>.ld:

  * A symbol an object of the link defines is never assigned a number.
  * The addresses memory_map.py gives a link (g_HeapStart, the overlays' <bin>_BSS_START
    and _END) are taken from the link of the binary that owns them.
  * A name defined by a binary loaded alongside takes its value from that binary's
    linked ELF. That includes a name the original never referred to (a new function or
    global); calling into an overlay memory_map.txt does not link fails with the line to add.
  * An uninitialised global of a C unit whose storage is still in assembly takes no space of
    its own. One that no longer fits there gets its own, and the references follow it (the
    assembly's copy of the name is renamed in build/shift/obj); the build says so.
  * A section of an object that splat's script does not name (a unit's first string, data
    or uninitialised global) is named here, in its kind's run. The exe's new small data and
    bss go ahead of its old, which keeps the first and last words start() clears in place.
  * Any other address inside this binary or one loaded alongside (splat and the symbol
    configs name many addresses that no object defines: members of a data object, the
    second word of a table) is written as the start of the input section holding it plus
    an offset, so it follows that section. These are listed in build/shift/anchored.tsv:
    each is a definition still missing from a source.
  * Numbers outside every binary (scratchpad, hardware, stack, plain constants) stay.
  * _gp is the main exe's small-data start; the overlays take it from the exe.
  * The main overlays load at the exe's g_HeapStart, taken from the exe's link.
  * The PS-X EXE header's entry, load address and size come from the link, its stack
    from config/memory_map.txt, and the file is padded to 2048 bytes.
  * config/memory_map.txt's limits are checked afterwards.

"Where the original has it" comes from shift_layout.tsv (untracked, kept across `make
clean`): the address of every input section in the original binaries. A build whose
outputs match config/checksum.sha rewrites it; a modified build reads it, so the first
`make shiftable` of a tree has to be on unmodified sources. An anchor keeps its offset
within its input section, so a change that moves things around *inside* one section
breaks the anchors into it: define those symbols instead. The anchors into a section that
changed size are listed as a warning.

The references are circular (the exe calls into overlays, overlays into the exe and each
other), so it links in passes. Pass 0 is the matching link with a __shift_* symbol in front
of every input section (which also gives the original layout). Each later pass links the exe
first (its g_HeapStart is the main overlays' base), then the overlays, taking cross-binary
values from the latest ELF of each. Symbol values do not change sizes, so the
second pass has the final layout; passes repeat until no import changes.
"""
import argparse
import bisect
import concurrent.futures
import hashlib
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from elfmini import SHF_ALLOC, SHT_PROGBITS, Elf
from memory_map import MemoryMap

ROOT = pathlib.Path(__file__).resolve().parents[2]
SHIFT = ROOT / "build" / "shift"
LAYOUT = ROOT / "shift_layout.tsv"
EXE = "slus_006.64"
# The section names a C object may hold that splat's script has no line for, by the run of
# the script they join.
KINDS = {"RODATA": (".rodata", ".rdata"), "TEXT": (".text",), "DATA": (".data",),
         "SDATA": (".sdata",), "SBSS": (".sbss",), "BSS": (".bss", "COMMON", ".scommon")}
# the section indexes of an uninitialised global not yet placed (the second is MIPS's small one)
UNPLACED = {0xFFF2: "COMMON", 0xFF03: "COMMON"}
ASSIGN = re.compile(r"\s*(?:PROVIDE\()?\s*(\w+)\s*=\s*(0x[0-9A-Fa-f]+)\)?\s*;")
INPUT = re.compile(r"^([ \t]*)(build/\S+\.o)\((\.[^)]*)\);$", re.M)


def ident(name):
    return re.sub(r"\W", "_", name)


def output_name(name):
    return name if name == EXE else f"{name}.bin"


def ninja_command(target):
    """The command line ninja would run to make `target` in the matching build."""
    out = subprocess.run(["ninja", "-t", "commands", target], cwd=ROOT, check=True,
                         capture_output=True, text=True).stdout
    return shlex.split(out.strip().splitlines()[-1])


def objects_of_scripts():
    """Every object the linker scripts of splat name, once each."""
    scripts = sorted((ROOT / "linker").glob("*.ld"))
    return list(dict.fromkeys(m[2] for script in scripts for m in INPUT.finditer(script.read_text())))


def build():
    """Compile the objects, then try the matching link, which unmodified sources need
    and modified ones may not survive."""
    if subprocess.run(["ninja", *objects_of_scripts()], cwd=ROOT).returncode:
        raise SystemExit("shiftable: the sources do not compile")
    # a link that fails must not leave an earlier build's output to pass for this one's
    for line in (ROOT / "config" / "checksum.sha").read_text().splitlines():
        (ROOT / line.split()[1]).unlink(missing_ok=True)
    subprocess.run(["ninja", "-k", "0"], cwd=ROOT, capture_output=True)


def run(command):
    done = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
    if done.returncode:
        raise SystemExit(f"$ {shlex.join(map(str, command))}\n{done.stdout}{done.stderr}")


class Binary:
    def __init__(self, name, names, calls, overlays):
        self.name = name
        self.id = ident(name)
        self.script = (ROOT / "linker" / f"{name}.ld").read_text()
        if name == EXE:
            # the last segment is zero bytes padding the file to 2048: made after objcopy instead
            self.script, found = re.subn(
                r"\n\s*(\w+)_ROM_START = __romPos;\n\s*\1_VRAM = ADDR\(\.\1\);\n"
                r"(?:(?!_ROM_START = ).)*?\1_VRAM_END = \.;\n(?=\s*/DISCARD/)",
                "\n    __exe_t_size = ALIGN(SIZEOF(.main), 0x800);\n", self.script, flags=re.S)
            if found != 1:
                raise SystemExit(f"linker/{name}.ld: cannot find the padding segment")
        # (object, section name) of every input line of the script, in order
        self.inputs = [(m[2], m[3].split()[0]) for m in INPUT.finditer(self.script)]
        self.keys = {f"{o}({section})": k for k, (o, section) in enumerate(self.inputs)}
        if len(self.keys) != len(self.inputs):
            raise SystemExit(f"linker/{name}.ld lists an input section twice")
        objects = {o: Elf(ROOT / o) for o, _ in self.inputs}
        self.unnamed = self._unnamed(objects)
        self.replaced, self.outgrown = self._outgrown(objects)
        self.defines = set().union(*(e.defined_globals() for e in objects.values()))
        self.wants = set().union(*(e.undefined() for e in objects.values())) - self.defines
        self.numbers = {}
        for kind in ("syms", "funcs"):
            for line in (ROOT / "linker" / f"undefined_{kind}_auto.{name}.txt").read_text().splitlines():
                if m := ASSIGN.match(line):
                    # a plain assignment overrides a PROVIDE, which only fills a gap
                    if "PROVIDE" not in line or m[1] not in self.numbers:
                        self.numbers[m[1]] = int(m[2], 16)
        # the binaries loaded alongside: those whose symbol tables the yaml lists, and
        # those overlay_entries.<name>.txt says this one calls
        yaml = (ROOT / "config" / f"{name}.yaml").read_text()
        hosts = re.findall(r"^\s*-\s*config/symbol_addrs\.(\S+)\.txt\s*$", yaml, re.M)
        entries = ROOT / "config" / f"overlay_entries.{name}.txt"
        sections = {}  # {binary: the names overlay_entries lists under it}
        if entries.exists():
            parts = re.split(r"^// (\w+)\s*$", entries.read_text(), flags=re.M)
            for called, body in zip(parts[1::2], parts[2::2]):
                sections.setdefault(called, set()).update(re.findall(r"^(\w+)\s*=", body, re.M))
        self.deps = [d for d in dict.fromkeys(hosts + list(sections) + calls) if d != name and d in names]
        # A main overlay known only for its entry points supplies only those: these share
        # their memory, and one's dumped bss labels addresses with names of the exe's table
        # that are another's.
        self.only = {d: s for d, s in sections.items() if d in overlays and d not in hosts + calls}


    def _unnamed(self, objects):
        """{run: [input line]} for what the C objects hold and the script has no line for."""
        named = {}
        for m in INPUT.finditer(self.script):
            named.setdefault(m[2], set()).update(m[3].split())
        out = {}
        for obj, elf in objects.items():
            if not obj.startswith("build/src/"):
                continue
            held = [s["name"] for s in elf.sections if s["flags"] & SHF_ALLOC and s["size"]]
            held += sorted({UNPLACED[shndx] for *_, shndx in elf.symbols if shndx in UNPLACED})
            for section in held:
                for kind, names in KINDS.items():
                    if (section == names[0] or section.startswith(names[0] + ".") or section in names) \
                            and section not in named[obj]:
                        # ld moves the small ones of COMMON to .scommon
                        inputs = "COMMON .scommon" if section == "COMMON" else section
                        out.setdefault(kind, []).append(f"{obj}({inputs});")
        return out


    def _outgrown(self, objects):
        """A C unit's uninitialised global is only a claim where assembly defines the name
        too: the linker takes the assembly's storage, however big the C has become.

        Returns ({assembly object: copy without its definition of those that no longer
        fit}, [(name, bytes there, bytes needed)])."""
        common = {}
        for elf in objects.values():
            for name, _, size, _, shndx in elf.symbols:
                if shndx in UNPLACED:
                    common[name] = max(size, common.get(name, 0))
        replaced, outgrown = {}, []
        for obj, elf in objects.items():
            defined = [(name, value, shndx) for name, value, _, info, shndx in elf.symbols
                       if info >> 4 and 0 < shndx < len(elf.sections)]
            renames = []
            for name, value, shndx in defined:
                if name not in common:
                    continue
                room = min([v for _, v, s in defined if s == shndx and v > value]
                           + [elf.sections[shndx]["size"]]) - value
                if common[name] > room:
                    renames += ["--redefine-sym", f"{name}={name}__retail"]
                    outgrown.append((name, room, common[name]))
            if renames:
                copy = SHIFT / "obj" / obj
                copy.parent.mkdir(parents=True, exist_ok=True)
                objcopy = ninja_command(f"build/out/{self.name}.elf")[0].removesuffix("ld") + "objcopy"
                run([objcopy, *renames, obj, str(copy)])
                replaced[obj] = str(copy.relative_to(ROOT))
        return replaced, outgrown


class Linked:
    """One binary's linked ELF: its symbols, and where each input section landed."""

    def __init__(self, binary, path):
        elf = Elf(path)
        self.values = elf.values()
        # names defined in memory the file image holds, not in bss
        self.image = {n for n, _, _, _, x in elf.symbols
                      if 0 < x < len(elf.sections) and elf.sections[x]["type"] == SHT_PROGBITS}
        self.starts = [self.values[f"__shift_{binary.id}_{k}"] for k in range(len(binary.inputs))]
        self.end = self.values[f"__shift_{binary.id}_end"]
        self.gp = self.values["_gp"]
        # the load address: padding at the start of the image leaves it where it is
        self.base = next(s["addr"] for s in elf.sections
                         if s["name"] == (".main" if binary.name == EXE else f".{binary.name}"))


class Original:
    """Where one binary's input sections are in the original."""

    def __init__(self, sections, end):
        in_memory = sorted(((a, key) for key, a in sections if a >= 0x80000000), key=lambda r: r[0])
        self.addresses = [a for a, _ in in_memory]
        self.keys = [key for _, key in in_memory]
        self.base = self.addresses[0]
        self.end = end


class Project:
    def __init__(self):
        self.memory = MemoryMap()
        names = list(self.memory.bases)
        self.binaries = {n: Binary(n, names, self.memory.calls.get(n, []), self.memory.follows)
                         for n in names}
        self.header = SHIFT / "obj" / "header.s.o"
        self.modified = False  # set by prepare()
        self._assemble_header()

    def _assemble_header(self):
        text = (ROOT / "asm" / EXE / "header.s").read_text()
        words = {
            "Initial PC": "start",
            ".text start": "main_VRAM",
            ".text size": "__exe_t_size",
            "Initial $sp/r29 & $fp/r30 base": f"{self.memory.constants['stack']:#010x}",
        }
        for comment, value in words.items():
            text, found = re.subn(rf"(?m)^\.word \S+(\s*/\* {re.escape(comment)} \*/)$",
                                  lambda m: f".word {value}{m[1]}", text)
            if found != 1:
                raise SystemExit(f"header.s: no single word commented {comment!r}")
        self.header.parent.mkdir(parents=True, exist_ok=True)
        source = self.header.with_suffix("")
        source.write_text(text)
        command = ninja_command(f"build/asm/{EXE}/header.s.o")
        command[command.index("-o") + 1] = str(self.header)
        command[-1] = str(source)
        run(command)

    def relocate(self, owner, address, origin, linked):
        """(anchor symbol, offset): where `owner`'s original `address` is in its link."""
        ref = origin[owner]
        if address == ref.end:
            return f"__shift_{ident(owner)}_end", 0
        i = bisect.bisect_right(ref.addresses, address) - 1
        if ref.keys[i] not in self.binaries[owner].keys:
            raise SystemExit(f"{address:#010x} is in {ref.keys[i]} of the original, "
                             f"which linker/{owner}.ld no longer links")
        return f"__shift_{ident(owner)}_{self.binaries[owner].keys[ref.keys[i]]}", address - ref.addresses[i]

    def base(self, name, linked):
        """Where a binary that follows another one loads."""
        return linked[self.memory.follows[name]].values["g_HeapStart"]

    def script(self, name, origin, linked, pads):
        """The linker script of `name`, given the latest links of the others.

        Without `origin` (pass 0) everything is where the configs put it.
        """
        binary = self.binaries[name]
        text = binary.script
        count = 0

        def mark(m):
            nonlocal count
            line = f"{m[1]}. = ALIGN(., 4);\n{m[1]}__shift_{binary.id}_{count} = .;\n{m[0]}"
            count += 1
            return line

        text = INPUT.sub(mark, text)
        text = self._add_unnamed(name, text)
        for obj, copy in binary.replaced.items():
            text = text.replace(f" {obj}(", f" {copy}(")

        def replace(pattern, new, what):
            nonlocal text
            text, found = re.subn(pattern, new, text, count=1, flags=re.M | re.S)
            if found != 1:
                raise SystemExit(f"linker/{name}.ld: cannot find {what}")

        gp = "main_SDATA_START" if name == EXE else f"{linked[EXE].gp:#010x}"
        replace(r"_gp = 0x[0-9A-Fa-f]+;", f"_gp = {gp};", "the _gp assignment")
        raise_base = pads.get(f"{name}@base", 0)  # the shift test's moved load addresses
        if (name in self.memory.follows and origin) or raise_base:
            base = self.base(name, linked) if name in self.memory.follows else self.memory.bases[name]
            base += raise_base
            replace(r"^(\s*\.\w+ )0x[0-9A-Fa-f]+( : AT)", lambda m: f"{m[1]}{base:#010x}{m[2]}",
                    "the load address")
        if pad := pads.get(f"{name}@start", 0):
            replace(r"^(\s*)(\w+_RODATA_START = \.;\n)", lambda m: f"{m[1]}{m[2]}{m[1]}. += {pad:#x};\n",
                    "the start of .rodata")
        if pad := pads.get(name, 0):
            replace(r"^(\s*)(\w+_TEXT_START = \.;\n)", lambda m: f"{m[1]}{m[2]}{m[1]}. += {pad:#x};\n",
                    "the start of .text")
        if name == EXE:
            replace(rf"build/asm/{re.escape(EXE)}/header\.s\.o\(\.data\);",
                    f"{self.header.relative_to(ROOT)}(.data);", "the header input")
        replace(r"^(\s*)(/DISCARD/)", lambda m: f"{m[1]}__shift_{binary.id}_end = .;\n{m[1]}{m[2]}",
                "/DISCARD/")
        return text

    def _add_unnamed(self, name, text):
        """Name the sections splat's script has no line for, in their kind's run."""
        segment = "main" if name == EXE else name
        for kind, lines in self.binaries[name].unnamed.items():
            # an overlay has no small data of its own
            if f"{segment}_{kind}_END = .;" not in text:
                kind = kind.removeprefix("S")
            # The exe's small data and bss go first: start() clears from the last word of
            # .sdata to g_MainBssLastWord, the last word of the bss still in assembly.
            first = kind == "SDATA" or (name == EXE and kind == "BSS")
            mark = f"{segment}_{kind}_{'START' if first else 'END'} = .;"
            found = re.search(rf"(?m)^([ \t]*){re.escape(mark)}\n", text)
            if not found:
                raise SystemExit(f"linker/{name}.ld: cannot find {mark}")
            added = "".join(f"{found[1]}{line}\n" for line in lines) + f"{found[1]}. = ALIGN(., {16 if first else 4});\n"
            at = found.end() if first else found.start()
            text = text[:at] + added + text[at:]
        return text

    def imports(self, name, origin, linked):
        """{name: (expression, how)} for every name the binary's objects leave to the script."""
        binary = self.binaries[name]
        visible = [name] + binary.deps
        links = self.memory.link_symbols(name)
        out, problems = {}, []
        for symbol in sorted(binary.wants):
            # 1. memory_map.py's: an expression in this link, or another binary's value of it
            owner = next((b for b, table in self.memory.symbols.items() if symbol in table), None)
            if symbol in links:
                expression, owner = links[symbol]
                if owner != name:
                    expression = f"{linked[owner].values[symbol]:#010x}"
                out[symbol] = (expression, f"link:{owner}")
                continue
            if owner in visible:
                out[symbol] = (f"{linked[owner].values[symbol]:#010x}", f"link:{owner}")
                continue
            if symbol not in binary.numbers:
                # a reference the original did not have, or a symbol of the script's own,
                # which no object defines
                found = [d for d in binary.deps if symbol in self.binaries[d].defines]
                if len(found) == 1:
                    out[symbol] = (f"{linked[found[0]].values[symbol]:#010x}", f"elf:{found[0]}")
                elif found:
                    problems.append(f"{symbol}: {found} all define it")
                elif others := [n for n, b in self.binaries.items() if n != name and symbol in b.defines]:
                    problems.append(f"{symbol} is defined by {', '.join(others)}; if that is in memory when "
                                    f"{name} runs, add `calls {name} <binary>` to config/memory_map.txt")
                continue
            number = binary.numbers[symbol]
            # 2. a binary alongside defines it
            found = [d for d in binary.deps if symbol in self.binaries[d].defines
                     and symbol in binary.only.get(d, (symbol,))]
            if len(found) > 1:  # the one the configured address is in
                found = [d for d in found if origin[d].base <= number < origin[d].end]
            if found:
                values = {linked[d].values[symbol] for d in found}
                if len(values) > 1:
                    problems.append(f"{symbol}: {found} all define it")
                    continue
                out[symbol] = (f"{values.pop():#010x}", f"elf:{found[0]}")
                continue
            # 3. an address inside a binary: follow the input section holding it
            owners = [b for b in visible if origin[b].base <= number < origin[b].end]
            if name in owners:
                owners = [name]
            if len(owners) > 1:
                problems.append(f"{symbol} = {number:#010x}: no object defines it, and {owners} all cover it")
                continue
            if not owners:
                out[symbol] = (f"{number:#010x}", "constant")
                continue
            owner = owners[0]
            anchor, offset = self.relocate(owner, number, origin, linked)
            if owner == name:
                expression = f"{anchor} + {offset:#x}"
            else:
                expression = f"{linked[owner].values[anchor] + offset:#010x}"
            out[symbol] = (expression, f"anchor:{anchor}+{offset:#x}")
        if problems:
            raise SystemExit(f"{name}: cannot place these imports:\n  " + "\n  ".join(problems))
        return out

    def placeholders(self, name):
        """Stand-ins, for pass 0 of modified sources, for the references that have no number:
        inside `name`'s own memory, so that a jump to one is in range."""
        binary = self.binaries[name]
        return "".join(f"PROVIDE({symbol} = {self.memory.bases[name]:#010x});\n"
                       for symbol in sorted(binary.wants - set(binary.numbers)))

    def link(self, name, directory, script, imports):
        """Link `name` into `directory` and write its binary."""
        work, out = directory / "linker", directory / "out"
        ld_path, syms_path = work / f"{name}.ld", work / f"{name}.syms.ld"
        ld_path.write_text(script)
        if imports is None:  # pass 0: the numbers, as the matching link has them
            tables = [f"linker/undefined_{kind}_auto.{name}.txt" for kind in ("syms", "funcs")]
            if self.modified:  # pass 0 only places sections; imports come later
                syms_path.write_text(self.placeholders(name))
                tables.append(str(syms_path))
        else:
            syms_path.write_text("".join(f"{s} = {e};  /* {how} */\n" for s, (e, how) in imports.items()))
            tables = [str(syms_path)]
        command = ninja_command(f"build/out/{name}.elf")
        first = command.index("-T")
        elf = out / f"{name}.elf"
        head = command[:first]
        head[head.index("-Map") + 1] = str(out / f"{name}.map")
        head += ["-T", str(ld_path)] + [w for t in tables for w in ("-T", t)] + ["-o", str(elf)]
        run(head)
        binary = out / output_name(name)
        run([command[0].removesuffix("ld") + "objcopy", "-O", "binary", elf, binary])
        if name == EXE:
            size = binary.stat().st_size
            os.truncate(binary, (size + 0x7FF) & ~0x7FF)
        return Linked(self.binaries[name], elf)

    def link_all(self, directory, origin=None, seed=None, pads={}):
        """Build every binary into `directory`. Without `seed` this is pass 0.

        `origin` is original_layout()'s, `seed` the links the first pass takes values
        from. Returns ({name: Linked}, {name: imports}).
        """
        for sub in ("linker", "out"):
            (directory / sub).mkdir(parents=True, exist_ok=True)
        overlays = [n for n in self.binaries if n != EXE]
        linked = dict(seed or {})
        used = {}

        def one(name, latest):
            imports = self.imports(name, origin, latest) if seed else None
            script = self.script(name, origin, latest, pads)
            return name, self.link(name, directory, script, imports), imports

        def settled(name):
            follows = self.memory.follows.get(name)
            return (used[name] == self.imports(name, origin, linked)
                    and (not follows or linked[name].base == self.base(name, linked)))

        with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
            if not seed:  # pass 0: nothing to import; only _gp and the bases, as configured
                linked = {EXE: one(EXE, {})[1]}
                for name, result, _ in pool.map(lambda n: one(n, linked), overlays):
                    linked[name] = result
                return linked, {}
            for _ in range(5):
                _, linked[EXE], used[EXE] = one(EXE, linked)
                latest = dict(linked)
                for name, result, imports in pool.map(lambda n: one(n, latest), overlays):
                    linked[name], used[name] = result, imports
                if all(map(settled, self.binaries)):
                    break
            else:
                raise SystemExit("the links did not settle")
        try:
            self.memory.check(directory / "out", {n: l.base for n, l in linked.items()})
        except SystemExit:  # leave nothing a disc image could be written from
            shutil.rmtree(directory / "out")
            raise
        return linked, used

    def pristine(self):
        """Whether build/out holds the original binaries."""
        sums = dict(line.split()[::-1] for line in (ROOT / "config" / "checksum.sha").read_text().splitlines())
        return all((ROOT / path).exists() and hashlib.sha256((ROOT / path).read_bytes()).hexdigest() == digest
                   for path, digest in sums.items())

    def original_layout(self, pass0):
        """{name: Original}, from pass 0 of a pristine build, else from shift_layout.tsv."""
        if self.pristine():
            rows = []
            for name, binary in self.binaries.items():
                rows += [(name, pass0[name].starts[k], key) for key, k in binary.keys.items()]
                rows.append((name, pass0[name].end, "@end"))
            LAYOUT.write_text("".join(f"{n}\t{a:#010x}\t{key}\n" for n, a, key in rows))
        elif not LAYOUT.exists():
            raise SystemExit("build/out is not the original and there is no shift_layout.tsv: "
                             "run `make shiftable` once on unmodified sources")
        sections, ends = {}, {}
        for line in LAYOUT.read_text().splitlines():
            name, address, key = line.split("\t")
            if key == "@end":
                ends[name] = int(address, 16)
            else:
                sections.setdefault(name, []).append((key, int(address, 16)))
        return {name: Original(sections[name], ends[name]) for name in self.binaries}

    def resized_anchors(self, origin, linked, imports):
        """The anchors into a section whose span changed: right only if it grew at its end."""
        starts = {f"__shift_{ident(owner)}_{k}": (owner, key, k)
                  for owner, binary in self.binaries.items() for key, k in binary.keys.items()}
        found = {}
        for table in imports.values():
            for symbol, (_, how) in table.items():
                kind, _, rest = how.partition(":")
                anchor, _, offset = rest.partition("+")
                if kind != "anchor" or anchor not in starts or int(offset, 16) == 0:
                    continue
                owner, key, k = starts[anchor]
                ref, now = origin[owner], linked[owner]
                at = ref.keys.index(key)
                was = (ref.addresses[at + 1] if at + 1 < len(ref.keys) else ref.end) - ref.addresses[at]
                after = min((a for a in now.starts + [now.end] if a > now.starts[k]), default=None)
                if after is not None and after - now.starts[k] != was:
                    found.setdefault(f"{owner}'s {key}", set()).add(symbol)
        return [f"{where} changed size, and these are placed by offset into it (define them in C "
                f"unless the change was at its end): {', '.join(sorted(names))}" for where, names in found.items()]

    def prepare(self):
        """Pass 0, checked against the matching build it has to reproduce.

        Returns (original layout, pass 0's links).
        """
        directory = SHIFT / "pass0"
        self.modified = not self.pristine()
        linked, _ = self.link_all(directory)
        if not self.modified:
            self.compare(directory / "out", "pass 0")
        origin = self.original_layout(linked)
        if not self.modified:
            self.require_calls(linked)
        return origin, linked

    def require_calls(self, pass0):
        """Fail if a number is in fact another binary's symbol that memory_map.txt does not link."""
        missing = []
        for name, binary in self.binaries.items():
            for symbol in sorted(binary.wants & set(binary.numbers)):
                if any(symbol in self.binaries[d].defines for d in binary.deps):
                    continue
                for other, b in self.binaries.items():
                    if (symbol in b.defines and symbol in pass0[other].image
                            and pass0[other].values[symbol] == binary.numbers[symbol]):
                        missing.append(f"calls {name} {other}    # {symbol}")
        if missing:
            raise SystemExit("config/memory_map.txt is missing:\n  " + "\n  ".join(missing))

    def compare(self, out, what):
        differ = [n for n in self.binaries
                  if (out / output_name(n)).read_bytes() != (ROOT / "build" / "out" / output_name(n)).read_bytes()]
        if differ:
            raise SystemExit(f"{what} differs from build/out in: {', '.join(differ)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--verify", action="store_true", help="require build/shift/out == build/out")
    parser.add_argument("--pad", action="append", default=[], metavar="BIN=BYTES",
                        help="pad BIN's .text and write to build/shift/padded")
    args = parser.parse_args()
    for stale in (SHIFT / "out", SHIFT / "padded" / "out"):
        shutil.rmtree(stale, ignore_errors=True)
    build()
    project = Project()
    pads = {}
    for pad in args.pad:
        name, _, size = pad.partition("=")
        if name not in project.binaries or not size:
            parser.error(f"--pad {pad}: want <binary>=<bytes>")
        pads[name] = int(size, 0)
    if pads and args.verify:
        parser.error("--verify compares an unpadded link")
    origin, pass0 = project.prepare()
    linked, imports = project.link_all(SHIFT, origin, pass0)
    directory = SHIFT
    if pads:
        directory = SHIFT / "padded"
        linked, imports = project.link_all(directory, origin, linked, pads)

    anchored = []
    for name, table in imports.items():
        for symbol, (expression, how) in table.items():
            kind, _, anchor = how.partition(":")
            if kind == "anchor":
                number = project.binaries[name].numbers[symbol]
                anchored.append(f"{name}\t{symbol}\t{number:#010x}\t{anchor}\n")
    (directory / "anchored.tsv").write_text("binary\tsymbol\tconfigured\tanchor\n" + "".join(anchored))
    print(f"shiftable: {len(linked)} binaries in {directory / 'out'}")
    print(f"  no source defines these; they follow by position ({directory.relative_to(ROOT)}/anchored.tsv): {len(anchored)}")
    for name, binary in project.binaries.items():
        for symbol, room, size in binary.outgrown:
            print(f"  {name}: {symbol} ({size} bytes) no longer fits the {room} assembly gives it, moved")
    if project.modified:
        for warning in project.resized_anchors(origin, linked, imports):
            print(f"  warning: {warning}")
    if args.verify:
        project.compare(SHIFT / "out", "build/shift/out")
        print(f"verify: all {len(linked)} binaries are identical to build/out")


if __name__ == "__main__":
    main()
