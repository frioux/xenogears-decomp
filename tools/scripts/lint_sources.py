#!/usr/bin/env python3
"""Catch the source mistakes that only show up as a confusing link error.

    tools/scripts/lint_sources.py            # scan src/
    tools/scripts/lint_sources.py -q         # only failures

Checks, all of which have cost real time in this repo:

1. A function that is both `INCLUDE_ASM`'d and defined in C. maspsx then fails
   with "symbol `X' is already defined", but `build.ninja` sends maspsx's stderr
   to /dev/null, so the only visible symptom is `ld: cannot find
   build/src/<unit>.c.o`.
2. A block comment that closes early, usually a note containing `*/`
   (`Normal*/Color`) or two comment blocks nested, leaving code (often a stray
   `}`) outside the comment.
3. A stub swallowed by a comment that does close, just too late: a comment
   above it missing its `*/` eats the next `INCLUDE_ASM` line, and the only
   symptom is `ld: undefined reference to func_X` from an asm data table.
4. A function defined in C whose name has no `symbol_addrs` entry in its own
   binary. Splat then names that function `func_<addr>`, so objdiff pairs the asm
   with nothing and the C with nothing: the function is matched and invisible
   (`FieldRunStreamedSequence`, `ArchiveCdSeekOrPause`, `ShopMenuSetPoly-
   GradientColor`, three rounds of renames lost this way).
5. The same name or vram in an overlay's `symbol_addrs` file and in
   `symbol_addrs.slus_006.64.txt`, which every overlay yaml loads: splat aborts
   that binary with "Duplicate symbol detected", gears ignores the exit code,
   and the build dies with `ld: cannot open linker script file linker/<bin>.ld`
   - an error that names neither the symbol nor the file.
6. A `NON_MATCHING` block that is not the shape park.py writes: the tools would
   read its body as matched C.
7. Inline assembly in a `.c` file (live or parked): an `asm volatile` block or a
   register pinned with `asm("$N")`. Assembly belongs in a header macro that
   reproduces a macro of the original source (AGENTS.md, section 6). The one
   exception: a pinned local is allowed in a function that carries a
   `// RECONSTRUCTED:` comment above its first one.
8. An `ASM_SOURCE` line whose `.s` file is missing (the symptom is again a
   missing `.o`), a `.s` under `src/` that no `ASM_SOURCE` line includes, and an
   `ASM_SOURCE` function that `config/not_c.tsv` does not list: assembly source
   is only for what tools/scripts/not_c.py can show is not C.

Exit status is 1 if anything is found, so it can gate a commit.
"""
import re
import sys
from pathlib import Path

import not_c
import park

ROOT = Path(__file__).resolve().parents[2]
DEF_RE = re.compile(
    r"^\s*(?:void|int|u_int|s_int|s32|u8|s8|u8|u_char|s_char|s16|s_short|u16|"
    r"u_short|short|long|u_long|float|double|char|u32|undefined8|undefined16|"
    r"undefined32|mem_addr)\s*\**\s*(\w+)\s*\([^;{]*\)\s*\{",
    re.M,
)
SOURCE_RE = re.compile(r'ASM_SOURCE\(\s*"([^"]+)"\s*,\s*(\w+)\s*\)')
STUB_RE = re.compile(r'INCLUDE_ASM\(\s*"[^"]+"\s*,\s*(\w+)\s*\)')
# A definition that is not `static`: only those need a symbol_addrs entry (a static
# helper has no symbol in retail, so splat never names it).
EXTERN_DEF_RE = re.compile(
    r"^(?!static)[A-Za-z_][A-Za-z0-9_ \*]*?\b(\w+)\s*\([^;{(]*\)\s*\{", re.M)
ASM_RE = re.compile(r"\b(?:__)?asm(?:__)?\s+(?:__)?volatile(?:__)?\b")
PIN_RE = re.compile(r'\bregister\b[^;{}()=]*?\b(?:__)?asm(?:__)?\s*\(\s*"\$')
ENTRY_RE = re.compile(r"(?m)^(\w+)\s*=\s*(0x[0-9A-Fa-f]+);")


def strip_comments(text):
    """Return text with comments blanked, plus a flag if a comment never closes."""
    out = []
    i, n = 0, len(text)
    unterminated = False
    while i < n:
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            if j < 0:
                unterminated = True
                out.append(" " * (n - i))
                break
            out.append(re.sub(r"[^\n]", " ", text[i:j + 2]))
            i = j + 2
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        else:
            out.append(text[i])
            i += 1
    return "".join(out), unterminated


def reconstructed(lines, i):
    """Whether lines[i] is a local of a function with `// RECONSTRUCTED:` above that line."""
    if not lines[i][:1].isspace():
        return False
    for line in reversed(lines[:i]):
        if "// RECONSTRUCTED:" in line:
            return True
        # column 0 is the function's opening line, or the end of the one before it
        if line[:1] not in ("", " ", "\t", "/", "#"):
            return False
    return False


def comment_blocks(text, min_size=0):
    """Yield (start_line, end_line, body) for each /* */ block at least min_size bytes."""
    i, n, line = 0, len(text), 1
    while i < n:
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            if j < 0:
                return
            start = line
            line += text[i:j + 2].count("\n")
            if j + 2 - i >= min_size:
                yield start, line, text[i:j + 2]
            i = j + 2
            continue
        if text[i] == "\n":
            line += 1
        i += 1


def main():
    quiet = "-q" in sys.argv
    problems = 0
    sym = {p.name[len("symbol_addrs."):-len(".txt")]:
           ENTRY_RE.findall(p.read_text())
           for p in (ROOT / "config").glob("symbol_addrs.*.txt")}
    assembly, included = not_c.load(), set()
    for src in sorted((ROOT / "src").rglob("*.c")):
        text = src.read_text(errors="replace")
        # 8. assembly source: the file is there, and the function is on the not-C list
        unit = str(src.relative_to(ROOT / "src"))[:-2]
        for folder, name in SOURCE_RE.findall(strip_comments(text)[0]):
            path = ROOT / folder / (name + ".s")
            included.add(path)
            if not path.is_file():
                problems += 1
                print(f"{src.relative_to(ROOT)}: ASM_SOURCE names {folder}/{name}.s, which does not exist")
            elif (re.search(r"^glabel\s+%s$" % name, path.read_text(), re.M)
                  and (unit, name) not in assembly):
                problems += 1
                print(f"{src.relative_to(ROOT)}: {name} is ASM_SOURCE but not in config/not_c.tsv "
                      f"(nothing shows it is not C)")
        # 6. the park tools only see a park written exactly as park.py writes it
        if len(park.parks(text)) != len(re.findall(r"^#if.*\bNON_MATCHING\b", text, re.M)):
            problems += 1
            print(f"{src.relative_to(ROOT)}: a NON_MATCHING block is not '#ifndef NON_MATCHING', "
                  f"one INCLUDE_ASM line, '#else' (see tools/scripts/park.py)")
        code, unterminated = strip_comments(park.strip_parks(text))
        rel = src.relative_to(ROOT)
        # 7. inline assembly, parked bodies included
        source = strip_comments(text)[0]
        lines = text.split("\n")
        for pattern, what in ((ASM_RE, "an inline asm block"), (PIN_RE, "a register pinned with asm")):
            for m in pattern.finditer(source):
                line = source.count(chr(10), 0, m.start())
                if pattern is PIN_RE and reconstructed(lines, line):
                    continue
                problems += 1
                print(f"{rel}:{line + 1}: {what} "
                      f"(match it as C, leave it INCLUDE_ASM, or use an original-source header macro)")
        if unterminated:
            problems += 1
            print(f"{rel}: a /* block comment never closes")
        stubs = set(STUB_RE.findall(code))
        for name in sorted(set(STUB_RE.findall(park.strip_parks(text))) - stubs):
            problems += 1
            print(f"{rel}: {name}'s INCLUDE_ASM is inside a comment "
                  f"(a comment above it never closed)")
        for name in sorted(stubs & set(DEF_RE.findall(code))):
            problems += 1
            print(f"{rel}: {name} is both INCLUDE_ASM'd and defined in C "
                  f"(maspsx: 'symbol already defined'; the linker reports a missing .o)")
        # A commented-out attempt is one function. A big /* */ block holding two or
        # more definitions has swallowed the function that follows it: its callers then
        # link with "undefined reference", and every other check above still passes
        # because strip_comments() blanks the swallowed definition (round 75:
        # menu/main/misc10's MenuApplyEquippedItemBonuses park ate MenuComputeCharacterStats).
        for start, end, body in comment_blocks(text, min_size=200):
            defs = DEF_RE.findall(body)
            if len(set(defs)) > 1:   # the same body stored twice is a duplicate, not a swallow
                problems += 1
                print(f"{rel}: the /* */ block at line {start} holds {len(defs)} "
                      f"function definitions ({', '.join(defs)}) - a comment that "
                      f"swallowed the function after it; close it before "
                      f"line {start}")
        # a `*/` sitting where no comment was open shows up as an unbalanced count
        if not quiet and code.count("/*") != code.count("*/"):
            pass
        # 4. a named C definition with no entry in its own binary's symbol file
        binary = src.relative_to(ROOT / "src").parts[0]
        known = {n for n, _ in sym.get(binary, [])}
        for name in sorted(set(EXTERN_DEF_RE.findall(code))):
            if name.startswith("func_") or name in known:
                continue
            problems += 1
            print(f"{rel}: {name} is defined in C but has no entry in "
                  f"config/symbol_addrs.{binary}.txt (splat will keep the asm's "
                  f"func_<addr> and objdiff will not pair them)")
    for path in sorted(set((ROOT / "src").rglob("*.s")) - included):
        problems += 1
        print(f"{path.relative_to(ROOT)}: no ASM_SOURCE line includes this file")
    # 5. a symbol_addrs entry that duplicates one the same yaml also loads
    slus = sym.get("slus_006.64", [])
    names = {n for n, _ in slus}
    addrs = {a.lower() for _, a in slus}
    for p in sorted((ROOT / "config").glob("*.yaml")):
        b = p.stem
        if b == "slus_006.64" or not (ROOT / "config" / f"symbol_addrs.{b}.txt").is_file():
            continue
        for n, a in sym.get(b, []):
            if n in names or a.lower() in addrs:
                problems += 1
                print(f"config/symbol_addrs.{b}.txt: {n} = {a} is also in "
                      f"symbol_addrs.slus_006.64.txt, which this overlay's yaml "
                      f"loads (splat stops with 'Duplicate symbol detected' and "
                      f"the build fails on a missing linker/{b}.ld)")
    if problems:
        print(f"-- {problems} problem(s)")
        return 1
    if not quiet:
        print("src/: clean")
    return 0


if __name__ == "__main__":
    sys.exit(main())
