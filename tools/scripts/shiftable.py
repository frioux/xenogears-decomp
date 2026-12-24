#!/usr/bin/env python3
"""Link the 25 binaries so that code and data can change size (`make shiftable`).

    tools/scripts/shiftable.py [--verify]       (in the build container, after `make build`)

It relinks the objects of the matching build into build/shift/out, leaving build/out
alone. --verify then requires every output to be byte-identical to build/out, which with
unchanged sources is what proves the mode. Each binary's linker script is derived from
splat's linker/<bin>.ld:

  * A symbol an object of the link defines is never assigned a number.
  * A name defined by a binary loaded alongside takes its value from that binary's
    linked ELF.
  * Any other address inside this binary or one loaded alongside (splat and the symbol
    configs name many addresses that no object defines) is written as the start of the
    input section holding it plus an offset, so it follows that section. These are
    listed in build/shift/anchored.tsv: each is a definition still missing from a source.
    An address past a binary's sections but inside its memory (unmodelled bss) is kept
    the same distance from the image's end.
  * Numbers outside every binary (scratchpad, hardware, stack, plain constants) stay.
  * _gp is the main exe's small-data start; the overlays take it from the exe.
  * The main overlays load where the exe's bss ends (rounded to 16), taken from the
    exe's link. While the exe's linked bss is longer than the real one (a placeholder
    bss_size), they load at the relocated position of that address instead.
  * The PS-X EXE header's entry, load address and size come from the link, its stack
    from config/memory_map.txt, and the file is padded to 2048 bytes.
  * config/memory_map.txt's limits are checked afterwards.

"Where the original has it" comes from shift_layout.tsv (untracked, kept across `make
clean`): the address of every input section in the original binaries. A build whose
outputs match config/checksum.sha rewrites it; a modified build reads it, so the first
`make shiftable` of a tree has to be on unmodified sources. An anchor keeps its offset
within its input section, so a change that moves things around *inside* one section
breaks the anchors into it: define those symbols instead.

The references are circular (the exe calls into overlays, overlays into the exe and each
other), so it links in passes. Pass 0 is the matching link with a __shift_* symbol in front
of every input section (which also gives the original layout). Each later pass links the exe first (its end is the main overlays' base), then the overlays, taking
cross-binary values from the latest ELF of each. Symbol values do not change sizes, so the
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
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from elfmini import SHT_PROGBITS, Elf
from memory_map import MemoryMap

ROOT = pathlib.Path(__file__).resolve().parents[2]
SHIFT = ROOT / "build" / "shift"
LAYOUT = ROOT / "shift_layout.tsv"
EXE = "slus_006.64"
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


def run(command):
    done = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
    if done.returncode:
        raise SystemExit(f"$ {shlex.join(map(str, command))}\n{done.stdout}{done.stderr}")


class Binary:
    def __init__(self, name, names, calls):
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
        called = re.findall(r"^// (\w+)\s*$", entries.read_text(), re.M) if entries.exists() else []
        self.deps = [d for d in dict.fromkeys(hosts + called + calls) if d != name and d in names]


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
        self.end = self.limit = end  # limit: the last address it can be said to own


class Project:
    def __init__(self):
        self.memory = MemoryMap()
        names = list(self.memory.bases)
        self.binaries = {n: Binary(n, names, self.memory.calls.get(n, [])) for n in names}
        self.header = SHIFT / "obj" / "header.s.o"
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

    def base(self, name, origin, linked):
        """Where a binary that follows another one loads."""
        leader, address = self.memory.follows[name], self.memory.bases[name]
        if origin[leader].end <= address:
            return (linked[leader].end + 15) & ~15
        anchor, offset = self.relocate(leader, address, origin, linked)
        return linked[leader].values[anchor] + offset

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

        def replace(pattern, new, what):
            nonlocal text
            text, found = re.subn(pattern, new, text, count=1, flags=re.M | re.S)
            if found != 1:
                raise SystemExit(f"linker/{name}.ld: cannot find {what}")

        gp = "main_SDATA_START" if name == EXE else f"{linked[EXE].gp:#010x}"
        replace(r"_gp = 0x[0-9A-Fa-f]+;", f"_gp = {gp};", "the _gp assignment")
        raise_base = pads.get(f"{name}@base", 0)  # the shift test's moved load addresses
        if (name in self.memory.follows and origin) or raise_base:
            base = self.base(name, origin, linked) if name in self.memory.follows else self.memory.bases[name]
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

    def imports(self, name, origin, linked):
        """{name: (expression, how)} for every name the binary's objects leave to the script."""
        binary = self.binaries[name]
        visible = [name] + binary.deps
        out, problems = {}, []
        for symbol in sorted(binary.wants):
            if symbol not in binary.numbers:
                continue  # the script's own symbols; a truly missing one fails the link
            number = binary.numbers[symbol]
            # 1. a binary alongside defines it
            # (a placeholder bss dump defines labels far outside its own memory: not those)
            found = [d for d in binary.deps
                     if symbol in self.binaries[d].defines and number < origin[d].window]
            if len(found) > 1:  # the one the configured address is in
                found = [d for d in found if origin[d].base <= number < origin[d].end]
            if found:
                values = {linked[d].values[symbol] for d in found}
                if len(values) > 1:
                    problems.append(f"{symbol}: {found} all define it")
                    continue
                out[symbol] = (f"{values.pop():#010x}", f"elf:{found[0]}")
                continue
            # 2. an address inside a binary: follow the input section holding it
            owners = [b for b in visible if origin[b].base <= number <= origin[b].limit]
            if name in owners:
                owners = [name]
            elif len(owners) > 1 and EXE in owners and number == origin[EXE].end:
                owners = [EXE]
            if len(owners) > 1:
                problems.append(f"{symbol} = {number:#010x}: no object defines it, and {owners} all cover it")
                continue
            if not owners:
                # 3. past a binary's sections, inside the memory it loads into: bss that
                # no source defines yet. It starts where the image ends, so follows that
                owners = [b for b in visible if origin[b].end < number < origin[b].window]
                if name in owners:
                    owners = [name]
                if not owners:
                    out[symbol] = (f"{number:#010x}", "constant")
                    continue
                if len(owners) > 1:
                    problems.append(f"{symbol} = {number:#010x}: no object defines it, and it may be "
                                    f"bss of any of {owners}")
                    continue
                owner = owners[0]
                anchor, offset = f"__shift_{ident(owner)}_end", number - origin[owner].end
                if owner == name:
                    out[symbol] = (f"{anchor} + {offset:#x}", f"tail:{anchor}+{offset:#x}")
                else:
                    out[symbol] = (f"{linked[owner].values[anchor] + offset:#010x}", f"tail:{anchor}+{offset:#x}")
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

    def link(self, name, directory, script, imports):
        """Link `name` into `directory` and write its binary."""
        work, out = directory / "linker", directory / "out"
        ld_path, syms_path = work / f"{name}.ld", work / f"{name}.syms.ld"
        ld_path.write_text(script)
        if imports is None:  # pass 0: the numbers, as the matching link has them
            tables = [f"linker/undefined_{kind}_auto.{name}.txt" for kind in ("syms", "funcs")]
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
                    and (not follows or linked[name].base == self.base(name, origin, linked)))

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
        self.memory.check(directory / "out", {n: l.base for n, l in linked.items()})
        return linked, used

    def pristine(self):
        """Whether build/out holds the original binaries."""
        sums = dict(line.split()[::-1] for line in (ROOT / "config" / "checksum.sha").read_text().splitlines())
        return all(hashlib.sha256((ROOT / path).read_bytes()).hexdigest() == digest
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
        origin = {name: Original(sections[name], ends[name]) for name in self.binaries}
        for name, binary in origin.items():
            binary.window = self.memory.limits[name]
        # a leader's memory stops where its followers load, whatever its placeholder bss says
        for name, leader in self.memory.follows.items():
            origin[leader].limit = min(origin[leader].limit, self.memory.bases[name])
            origin[leader].window = self.memory.bases[name]
        return origin

    def prepare(self):
        """Pass 0, checked against the matching build it has to reproduce.

        Returns (original layout, pass 0's links).
        """
        directory = SHIFT / "pass0"
        linked, _ = self.link_all(directory)
        self.compare(directory / "out", "pass 0")
        origin = self.original_layout(linked)
        if self.pristine():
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
    args = parser.parse_args()
    project = Project()
    origin, pass0 = project.prepare()
    linked, imports = project.link_all(SHIFT, origin, pass0)

    anchored = []
    counts = {"anchor": 0, "tail": 0}
    for name, table in imports.items():
        for symbol, (expression, how) in table.items():
            kind, _, anchor = how.partition(":")
            if kind in counts:
                counts[kind] += 1
                number = project.binaries[name].numbers[symbol]
                anchored.append(f"{name}\t{symbol}\t{number:#010x}\t{kind}\t{anchor}\n")
    (SHIFT / "anchored.tsv").write_text("binary\tsymbol\tconfigured\tkind\tanchor\n" + "".join(anchored))
    print(f"shiftable: {len(linked)} binaries in {SHIFT / 'out'}")
    print(f"  no source defines these; they follow by position (build/shift/anchored.tsv): "
          f"{counts['anchor']} inside an input section, {counts['tail']} past an image's end")
    if project.memory.unchecked:
        print(f"  WARNING: memory map: {project.memory.note()}")
    if args.verify:
        project.compare(SHIFT / "out", "build/shift/out")
        print(f"verify: all {len(linked)} binaries are identical to build/out")


if __name__ == "__main__":
    main()
