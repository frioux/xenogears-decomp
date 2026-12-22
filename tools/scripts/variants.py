#!/usr/bin/env python3
"""Score many candidate bodies of one function against retail in one compiler run.

    tools/scripts/variants.py <unit> <Func> <candidates> [--top N] [--diff NAME] [--cc DIR] [--g 0|8]
    tools/scripts/variants.py field/main/misc3 FieldSetupFadeTimer /tmp/bodies/

<candidates> is a directory with one `*.c` file per variant (the name is the file's), or one
file holding several, each introduced by a line `//== name`. A variant is a whole definition of
<Func>, live or parked. Declarations it needs go in the unit, above the function: every variant
is compiled, renamed, into the same translation unit, with the unit's compiler and flags from
build.ninja (which gears writes from gears.toml); --cc and --g score them under another compiler
or -G instead. 900 variants of a small function take about 5 s.

Each is compared instruction by instruction with the original, as diff_func.sh compares
(relocations applied, jump tables included), and listed best first: the number of differing
lines, then the difference in instruction count. RELOC-ONLY ranks with MATCH: it differs only in
symbols whose address is unknown. Confirm with diff_func.sh once the body is in the unit. A
variant that does not compile is reported and the rest still run. Exit status 0 if any variant
matches.

Requires report mode (`make objdiff-config`).
"""
import argparse
import difflib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "scripts"))
import asm_dump  # noqa: E402
import park  # noqa: E402


def candidates(path):
    """[(name, text)] of the variants in a directory or a file."""
    path = Path(path)
    if path.is_dir():
        return [(p.stem, p.read_text()) for p in sorted(path.glob("*.c"))]
    parts = re.split(r"(?m)^//==[ \t]*(.*)\n", path.read_text())
    if len(parts) == 1:
        return [(path.stem, parts[0])]
    return list(zip(parts[1::2], parts[2::2]))


def unit_prefix(unit, func):
    """(the unit's text up to the definition of func, whether that definition is parked)"""
    text = (ROOT / "src" / (unit + ".c")).read_text()
    parked = park.find(text, func)
    if parked and parked.broken:
        sys.exit("variants: %s is PARK_BROKEN; make the park compile first" % func)
    head, body = (text[:parked.start], parked.body) if parked else ("", text)
    found = re.search(park.DEF % re.escape(func), body, re.M)
    if not found:
        sys.exit("variants: no definition of %s in src/%s.c" % (func, unit))
    return head + body[:found.start()], parked is not None


def flags(unit):
    """The unit's preset, as build.ninja spells it: file-wide defaults and per-edge overrides."""
    lines = (ROOT / "build.ninja").read_text().split("\n")
    values = dict(line.split(" = ", 1) for line in lines if re.match(r"\w+ = ", line))
    edges = ["build build/src/%s.c.%s:" % (unit, ext) for ext in ("s", "o")]
    if not any(line.startswith(edges[0]) for line in lines):
        sys.exit("variants: %s is not in build.ninja" % unit)
    inside = False
    for line in lines:
        if line.startswith("build "):
            inside = line.startswith(tuple(edges))
        elif inside and " = " in line:
            key, value = line.strip().split(" = ", 1)
            values[key] = value
    return values


def container(script):
    """Run a shell script at the repository root, in the build container if this is not x86 Linux."""
    command = ["bash", "-c", script]
    uname = subprocess.run(["uname", "-sm"], capture_output=True, text=True).stdout.split()
    if uname != ["Linux", "x86_64"]:
        command = ["docker", "run", "--rm", "--platform=linux/amd64", "-v%s:/xenogears-decomp" % ROOT,
                   "ethos:latest", "bash", "-c", ". /.venv/bin/activate && " + script]
    return subprocess.run(command, cwd=ROOT, capture_output=True, text=True, stdin=subprocess.DEVNULL)


def compile_all(work, prefix, func, variants, values, defines, expected):
    """Compile variants {key: text} in one unit, in the directory `work` (relative to the root).
    Returns (the compiled object, the original object, {key: first error} of those that had to
    be left out)."""
    v = values
    script = " && ".join([
        "mips-linux-gnu-cpp -Iinclude -I build %s -DSKIP_ASM %s -o {w}/all.i {w}/all.c"
        % (v["cpp_flags"].replace(" -P", "").replace(" -MMD -MP", ""), defines),
        "tools/%s/cc1 %s %s %s -o {w}/all.s {w}/all.i" % (v["gcc"], v["optimization_flag"], v["gp_flag"], v["cc_flags"]),
        "python3 tools/maspsx/maspsx.py %s %s -Iinclude -I build %s %s -march=r3000 -mtune=r3000 -no-pad-sections"
        " -o {w}/all.o {w}/all.s >&2" % (v["maspsx_flags"], v["endianness"], v["optimization_flag"], v["gp_flag"]),
        asm_dump.dump_command("{w}/all.o") + " > {w}/all.dump",
        asm_dump.dump_command(expected) + " > {w}/expected.dump",
    ]).replace("{w}", work)
    failed, live = {}, dict(variants)
    while live:
        source, spans = prefix, {}
        for key, text in live.items():
            start = source.count("\n") + 1
            source += text.rstrip("\n") + "\n"
            spans[key] = range(start, source.count("\n") + 1)
        (ROOT / work / "all.c").write_text(source)
        result = container(script)
        if result.returncode == 0:
            break
        bad = {}
        for line, message in re.findall(r"%s/all\.c:(\d+): (?!warning)(.*)" % re.escape(work), result.stderr):
            for key, span in spans.items():
                if int(line) in span:
                    bad.setdefault(key, message)
        if not bad:
            sys.exit("variants: the unit does not compile:\n" + result.stderr[-3000:])
        failed.update(bad)
        for key in bad:
            del live[key]
    if not live:
        return None, None, failed
    ours = asm_dump.Object((ROOT / work / "all.dump").read_text())
    original = asm_dump.Object((ROOT / work / "expected.dump").read_text())
    failed.update({key: "no code emitted for this variant" for key in live if key not in ours.functions})
    return ours, original, failed


def score(original, ours):
    """(differing lines, difference in instruction count)"""
    differing = max(map(len, asm_dump.compare(original, ours)))
    count = [sum(not line.text.startswith("jump table") for line in side) for side in (original, ours)]
    return differing, count[1] - count[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("unit", help="path under src/ without .c")
    ap.add_argument("func")
    ap.add_argument("candidates", help="directory of *.c files, or one file with `//== name` markers")
    ap.add_argument("--top", type=int, default=20, help="rows to print (default 20)")
    ap.add_argument("--diff", metavar="NAME", help="also print that variant's diff against the original")
    ap.add_argument("--cc", metavar="DIR", help="compiler directory under tools/ instead of the unit's, e.g. gcc-2.6.3-psx")
    ap.add_argument("--g", choices=["0", "8"], help="-G value instead of the unit's")
    args = ap.parse_args()

    expected = "expected/asm/%s.s.o" % args.unit
    ninja = ROOT / "build.ninja"
    if not (ROOT / expected).is_file() or not ninja.is_file() or "-DSKIP_ASM" not in ninja.read_text():
        sys.exit("variants: not in report mode: run 'make objdiff-config' first")
    found = candidates(args.candidates)
    if not found:
        sys.exit("variants: no candidates in %s" % args.candidates)
    prefix, parked = unit_prefix(args.unit, args.func)
    values = flags(args.unit)
    if args.cc:
        values["gcc"] = Path(args.cc).name
        if not (ROOT / "tools" / values["gcc"] / "cc1").is_file():
            sys.exit("variants: no tools/%s/cc1" % values["gcc"])
    if args.g:
        values["gp_flag"] = "-G" + args.g

    names, renamed = {}, {}
    definition = re.compile(r"\b%s(?=%s)" % (re.escape(args.func), park.PARAMS))
    failed = {}
    for i, (name, text) in enumerate(found):
        key = "variant_%d_" % i
        names[key] = name
        renamed[key], n = definition.subn(key, text, count=1)
        if not n:
            del renamed[key]
            failed[key] = "no definition of %s" % args.func
    (ROOT / "build").mkdir(exist_ok=True)
    work = tempfile.mkdtemp(prefix="variants.", dir=ROOT / "build")
    try:
        ours, original, errors = compile_all(str(Path(work).relative_to(ROOT)), prefix, args.func, renamed, values,
                                             "-DNON_MATCHING" if parked else "", expected)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    failed.update(errors)

    out, target = {}, []
    if ours:
        retail = asm_dump.Original(args.unit, args.func)
        target, tables = asm_dump.original_lines(original, args.func, retail)
        if target is None:
            sys.exit("variants: %s not found in %s" % (args.func, expected))
        for key in renamed:
            if key in ours.functions:
                # a variant stands where the function does, so it is compared under its address
                retail.addresses[key] = retail.vram
                out[key] = asm_dump.function_lines(ours, key, retail, tables)
    scores = {key: score(target, lines) for key, lines in out.items()}
    ranked = sorted(scores, key=lambda k: (scores[k][0], abs(scores[k][1])))
    for key in ranked[:args.top]:
        differing, extra = scores[key]
        if differing:
            print("%5d lines %+4d insns  %s" % (differing, extra, names[key]))
        else:
            exact = [x.text for x in target] == [x.text for x in out[key]]
            print("%-25s%s" % ("MATCH" if exact else "RELOC-ONLY", names[key]))
    if len(ranked) > args.top:
        print("(%d more)" % (len(ranked) - args.top))
    for key, message in failed.items():
        print("failed: %s: %s" % (names[key], message))
    if args.diff:
        key = next((k for k in out if names[k] == args.diff), None)
        if not key:
            sys.exit("variants: no compiled variant named %s" % args.diff)
        differ = asm_dump.compare(target, out[key])
        sides = [asm_dump.listing(lines, d).splitlines() for lines, d in zip((target, out[key]), differ)]
        print("\n".join(difflib.unified_diff(*sides, "original", args.diff, lineterm="")))
    return 0 if any(s[0] == 0 for s in scores.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
