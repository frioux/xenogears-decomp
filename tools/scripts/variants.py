#!/usr/bin/env python3
"""Score many candidate bodies of one function against retail in one compiler run.

    tools/scripts/variants.py <unit> <Func> <candidates> [--top N] [--diff NAME]
    tools/scripts/variants.py field/main/misc3 FieldSetupFadeTimer /tmp/bodies/

<candidates> is a directory with one `*.c` file per variant (the name is the file's), or one
file holding several, each introduced by a line `//== name`. A variant is a whole definition of
<Func>, live or parked. Declarations it needs go in the unit, above the function: every variant
is compiled, renamed, into the same translation unit, with the unit's compiler and flags from
build.ninja (which gears writes from gears.toml). 900 variants of a small function take about 5 s.

Each is compared instruction by instruction with the original, as diff_func.sh compares, and
listed best first: the number of differing lines, then the difference in instruction count.
MATCH needs confirming with diff_func.sh once the body is in the unit (and check_bin.sh if it
has a `switch`, whose jump table is not compared here). A variant that does not compile is
reported and the rest still run. Exit status 0 if any variant matches.

Requires report mode (`make objdiff-config`).
"""
import argparse
import difflib
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "scripts"))
import asm_dump  # noqa: E402
import park  # noqa: E402

WORK = "build/variants"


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


def compile_all(prefix, func, variants, values, defines, expected):
    """Compile variants {key: text} in one unit. Returns ({key: lines}, original lines,
    {key: first error} of those that had to be left out)."""
    work = ROOT / WORK
    work.mkdir(parents=True, exist_ok=True)
    v = values
    script = " && ".join([
        "mips-linux-gnu-cpp -Iinclude -I build %s -DSKIP_ASM %s -o {w}/all.i {w}/all.c"
        % (v["cpp_flags"].replace(" -P", "").replace(" -MMD -MP", ""), defines),
        "tools/%s/cc1 %s %s %s -o {w}/all.s {w}/all.i" % (v["gcc"], v["optimization_flag"], v["gp_flag"], v["cc_flags"]),
        "python3 tools/maspsx/maspsx.py %s %s -Iinclude -I build %s %s -march=r3000 -mtune=r3000 -no-pad-sections"
        " -o {w}/all.o {w}/all.s >&2" % (v["maspsx_flags"], v["endianness"], v["optimization_flag"], v["gp_flag"]),
        "mips-linux-gnu-objdump -d -r --no-show-raw-insn {w}/all.o > {w}/all.dump",
        "mips-linux-gnu-objdump -d -r --no-show-raw-insn %s > {w}/expected.dump" % expected,
    ]).replace("{w}", WORK)
    failed, live = {}, dict(variants)
    while live:
        source, spans = prefix, {}
        for key, text in live.items():
            start = source.count("\n") + 1
            source += text.rstrip("\n") + "\n"
            spans[key] = range(start, source.count("\n") + 1)
        (work / "all.c").write_text(source)
        result = container(script)
        if result.returncode == 0:
            break
        bad = {}
        for line, message in re.findall(r"%s/all\.c:(\d+): (?!warning)(.*)" % WORK, result.stderr):
            for key, span in spans.items():
                if int(line) in span:
                    bad.setdefault(key, message)
        if not bad:
            sys.exit("variants: the unit does not compile:\n" + result.stderr[-3000:])
        failed.update(bad)
        for key in bad:
            del live[key]
    if not live:
        return {}, [], failed
    ours = asm_dump.functions((work / "all.dump").read_text())
    original = asm_dump.functions((work / "expected.dump").read_text()).get(func)
    if not original:
        sys.exit("variants: %s not found in %s" % (func, expected))
    out = {key: [line.replace("<" + key, "<" + func) for line in ours[key]] for key in live if key in ours}
    failed.update({key: "no code emitted for this variant" for key in live if key not in ours})
    return out, original, failed


def comparable(lines):
    """A jump table is `.rodata+N` in our object and `jtbl_X` in the original: drop which."""
    out = []
    for line in lines:
        if line.startswith("R_MIPS") and re.search(r"\s(\.rodata|jtbl_\w+)$", line):
            line = line.split()[0] + "\tJTBL"
            if out:
                out[-1] = asm_dump.IMM.sub(r"0\2", out[-1])
        out.append(line)
    return out


def score(original, ours):
    """(differing lines, difference in instruction count)"""
    matcher = difflib.SequenceMatcher(None, original, ours, autojunk=False)
    differing = sum(max(b - a, d - c) for tag, a, b, c, d in matcher.get_opcodes() if tag != "equal")
    count = [sum(not line.startswith("R_MIPS") for line in side) for side in (original, ours)]
    return differing, count[1] - count[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("unit", help="path under src/ without .c")
    ap.add_argument("func")
    ap.add_argument("candidates", help="directory of *.c files, or one file with `//== name` markers")
    ap.add_argument("--top", type=int, default=20, help="rows to print (default 20)")
    ap.add_argument("--diff", metavar="NAME", help="also print that variant's diff against the original")
    args = ap.parse_args()

    expected = "expected/asm/%s.s.o" % args.unit
    ninja = ROOT / "build.ninja"
    if not (ROOT / expected).is_file() or not ninja.is_file() or "-DSKIP_ASM" not in ninja.read_text():
        sys.exit("variants: not in report mode: run 'make objdiff-config' first")
    found = candidates(args.candidates)
    if not found:
        sys.exit("variants: no candidates in %s" % args.candidates)
    prefix, parked = unit_prefix(args.unit, args.func)

    names, renamed = {}, {}
    definition = re.compile(r"\b%s(?=\s*\([^;{}]*\)\s*\{)" % re.escape(args.func))
    failed = {}
    for i, (name, text) in enumerate(found):
        key = "variant_%d_" % i
        names[key] = name
        renamed[key], n = definition.subn(key, text, count=1)
        if not n:
            del renamed[key]
            failed[key] = "no definition of %s" % args.func
    out, original, errors = compile_all(prefix, args.func, renamed, flags(args.unit),
                                        "-DNON_MATCHING" if parked else "", expected)
    failed.update(errors)

    target = comparable(original)
    scores = {key: score(target, comparable(lines)) for key, lines in out.items()}
    ranked = sorted(scores, key=lambda k: (scores[k][0], abs(scores[k][1])))
    for key in ranked[:args.top]:
        differing, extra = scores[key]
        if differing:
            print("%5d lines %+4d insns  %s" % (differing, extra, names[key]))
        else:
            print("MATCH                    %s" % names[key])
    if len(ranked) > args.top:
        print("(%d more)" % (len(ranked) - args.top))
    for key, message in failed.items():
        print("failed: %s: %s" % (names[key], message))
    if args.diff:
        key = next((k for k in out if names[k] == args.diff), None)
        if not key:
            sys.exit("variants: no compiled variant named %s" % args.diff)
        print("\n".join(difflib.unified_diff(target, comparable(out[key]), "original", args.diff, lineterm="")))
    return 0 if any(s[0] == 0 for s in scores.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
