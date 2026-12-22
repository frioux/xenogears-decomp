#!/usr/bin/env python3
"""Give matched functions real names, everywhere at once.

    tools/scripts/rename_sym.py func_80012345=BattleInitActors ...
    tools/scripts/rename_sym.py -f names.txt     # one "[NAME] <old> <new> [- evidence]" per line
    tools/scripts/rename_sym.py -n ...           # dry run

Whole-word replaces <old> in config/symbol_addrs.*.txt, src/ and include/. The asm
under asm/ and expected/ is regenerated from symbol_addrs, so run
`make objdiff-config` (or `make check`) afterwards.

An <old> with no entry in any symbol_addrs file gets one, at the address its name carries
(func_/D_) or a build/**/*.map or linker/undefined_*_auto file gives: in the main exe's table
below the overlays, else in the table of the one binary whose src/ defines or uses it.

A pair is skipped, and the rest still applied, when:
  - <old> has no entry and no address can be found, or two binaries could own it,
  - <old> is a function that is still an INCLUDE_ASM stub or has no C definition (only
    functions that are 100% C get names; data has no such condition),
  - <new> is not a fresh identifier: a symbol or an identifier of the code already (comments,
    strings and struct members do not count), or func_/D_ shaped.
Exit status is 1 if anything was skipped.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "scripts"))
import park  # noqa: E402
from rename_data import MAIN, overlay_base  # noqa: E402
IDENT = re.compile(r"[A-Za-z_]\w*$")


def parse(argv):
    dry = "-n" in argv
    argv = [a for a in argv if a != "-n"]
    pairs = []
    if argv[:1] == ["-f"]:
        for line in Path(argv[1]).read_text().splitlines():
            words = line.split()
            if words[:1] == ["NAME"]:
                words = words[1:]
            if len(words) >= 2:
                pairs.append((words[0], words[1]))
    else:
        pairs = [tuple(a.split("=", 1)) for a in argv if "=" in a]
    if not pairs:
        sys.exit(__doc__)
    return dry, pairs


def identifiers(code):
    """The identifiers C code could collide with: not comments, strings or struct members."""
    code = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"', " ", code, flags=re.S)
    code = re.sub(r"(?:\.|->)\s*\w+", " ", code)
    # the members declared in a struct or union, innermost braces first
    body = re.compile(r"\b(?:struct|union)\b[^;{}()=]*\{[^{}]*\}")
    found = 1
    while found:
        code, found = body.subn(" int ", code)
    return set(re.findall(r"[A-Za-z_]\w*", code))


def address_of(name):
    named = re.match(r"(?:func|D)_([0-9A-F]{8})$", name)
    if named:
        return int(named.group(1), 16)
    for p in ROOT.glob("linker/undefined_*.txt"):
        m = re.search(r"^%s\s*=\s*(0x[0-9A-Fa-f]+)" % name, p.read_text(), re.M)
        if m:
            return int(m.group(1), 16)
    for p in ROOT.glob("build/**/*.map"):
        m = re.search(r"^\s+0x0*([0-9a-f]{8})\s+%s$" % name, p.read_text(), re.M)
        if m:
            return int(m.group(1), 16)
    return None


def owner(name, address, text):
    """(the binary whose symbol_addrs file should name `address`, None) or (None, why not)"""
    if address < overlay_base():
        return MAIN, None
    definition = re.compile(r"\b%s%s" % (name, park.PARAMS))
    for wanted in (definition, re.compile(r"\b%s\b" % name)):
        users = {p.relative_to(ROOT).parts[1] for p, t in text.items()
                 if p.suffix == ".c" and wanted.search(t)}
        if len(users) == 1:
            return users.pop(), None
        if users:
            return None, "0x%X is used from %s: add its entry by hand" % (address, sorted(users))
    return None, "0x%X is used by no src/<bin>: add its entry by hand" % address


def main():
    dry, pairs = parse(sys.argv[1:])
    files = [
        p
        for pattern in ("config/symbol_addrs.*.txt", "src/**/*.[ch]", "include/**/*.h")
        for p in ROOT.glob(pattern)
    ]
    text = {p: p.read_text() for p in files}
    src = "\n".join(t for p, t in text.items() if p.suffix == ".c")
    used = identifiers("\n".join(t for p, t in text.items() if p.suffix != ".txt"))
    symbols = set(
        re.findall(
            r"^(\w+)\s*=",
            "\n".join(t for p, t in text.items() if p.suffix == ".txt"),
            re.M,
        )
    )

    good, entries, skipped = {}, {}, 0
    for old, new in pairs:
        why, entry = None, None
        function = re.search(r"\b%s\s*\(|INCLUDE_ASM\([^)]*,\s*%s\s*\)" % (old, old), src)
        if not IDENT.match(old):
            why = "not an identifier"
        elif re.search(r"INCLUDE_ASM\([^)]*,\s*%s\s*\)" % old, src):
            why = "still an INCLUDE_ASM stub"
        elif function and not re.search(r"\b%s%s" % (old, park.PARAMS), src):
            why = "no C definition"
        elif not IDENT.match(new) or re.match(r"(func|D)_", new):
            why = "'%s' is not a real name" % new
        elif new in used or new in symbols or new in good.values():
            why = "'%s' is already used" % new
        elif old in good:
            why = "listed twice"
        elif old not in symbols:
            address = address_of(old)
            if address is None:
                why = "not in any symbol_addrs file, and no address in its name or a map"
            else:
                binary, why = owner(old, address, text)
                entry = binary and (ROOT / "config" / ("symbol_addrs.%s.txt" % binary), address)
        if why:
            print("SKIP %s -> %s: %s" % (old, new, why))
            skipped += 1
        else:
            good[old] = new
            if entry:
                entries[old] = entry

    if good:
        pattern = re.compile(r"\b(%s)\b" % "|".join(map(re.escape, good)))
        touched = 0
        original = dict(text)
        for old, (table, address) in entries.items():
            text[table] = "%s\n%s = 0x%X;\n" % (text[table].rstrip("\n"), old, address)
        for p, t in text.items():
            renamed = pattern.sub(lambda m: good[m.group(1)], t)
            if renamed != original[p]:
                touched += 1
                if not dry:
                    p.write_text(renamed)
        print(
            "%s %d names in %d files"
            % ("would rename" if dry else "renamed", len(good), touched)
        )
    sys.exit(1 if skipped else 0)


if __name__ == "__main__":
    main()
