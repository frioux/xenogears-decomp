#!/usr/bin/env python3
"""Compile every parked body and score it against the original. `make parks` runs this.

It takes report mode's build.ninja, defines NON_MATCHING and moves the C objects
to build/parks/, so the normal report-mode objects are left alone. Every unit is
compiled (nothing is linked), objdiff scores the objects against expected/, and
reports/parks.tsv gets one row per park. Exit status is 1 when a unit does not
compile: fix the body, or put it under `// PARK_BROKEN: <error>` and `#if 0`.

    make parks

Runs inside the build container, after `make objdiff-config`.
"""
import glob
import json
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "scripts"))
import park  # noqa: E402

NINJA = "build/parks/build.ninja"
TSV = "reports/parks.tsv"
COLUMNS = ["unit", "func", "compiles", "error", "fuzzy", "bytes", "insns",
           "retail_bytes", "retail_insns", "exact_size"]


def read(tsv=os.path.join(ROOT, TSV)):
    """{(unit, func): row} from reports/parks.tsv; `fuzzy` is a float or None."""
    rows = {}
    if os.path.isfile(tsv):
        with open(tsv) as f:
            next(f)
            for line in f:
                row = dict(zip(COLUMNS, line.rstrip("\n").split("\t")))
                row["fuzzy"] = float(row["fuzzy"]) if row["fuzzy"] else None
                rows[(row["unit"], row["func"])] = row
    return rows


def write_ninja():
    """build.ninja with NON_MATCHING defined and the C outputs under build/parks/."""
    text = open("build.ninja").read()
    if " -DSKIP_ASM " not in text or "-DNON_MATCHING" in text:
        sys.exit("parks: build.ninja is not in report mode: run 'make objdiff-config' first")
    text = text.replace("build/src/", "build/parks/src/").replace(" -DSKIP_ASM ", " -DSKIP_ASM -DNON_MATCHING ")
    os.makedirs(os.path.dirname(NINJA), exist_ok=True)
    open(NINJA, "w").write(text)


def obj(unit):
    return "build/parks/src/%s.c.o" % unit


def first_error(log):
    """(function cc1 was in, message) for the first error in a failed build's output."""
    func = None
    for line in log.splitlines():
        m = re.search(r": In function [`'](\w+)'", line)
        if m:
            func = m.group(1)
        elif re.search(r": At top level", line):
            func = None
        else:
            m = re.match(r"(?:build/parks/)?[^\s:]+:\d+: (?!warning)(.*)", line)
            if m:
                return func, m.group(1)
    return None, "build failed without a compiler message (maspsx?)"


def compile_units(units):
    """Build every unit; {unit: (function, error)} for those that fail."""
    shutil.rmtree("build/parks/src", ignore_errors=True)
    subprocess.run(["ninja", "-f", NINJA, "-k", "0"] + [obj(u) for u in units], capture_output=True)
    failed = {}
    for unit in units:
        if not os.path.exists(obj(unit)):
            r = subprocess.run(["ninja", "-f", NINJA, obj(unit)], capture_output=True, text=True)
            failed[unit] = first_error(r.stdout + r.stderr)
    return failed


def score():
    """{unit: {function: (fuzzy percent, retail bytes)}} from objdiff."""
    project = json.load(open("objdiff.json"))
    for u in project["units"]:
        u["target_path"] = "../../" + u["target_path"]
        base = u["base_path"]
        if base:
            base = base.replace("build/src/", "build/parks/src/")
            u["base_path"] = os.path.relpath(base, "build/parks") if os.path.exists(base) else None
    json.dump(project, open("build/parks/objdiff.json", "w"))
    subprocess.run(["tools/objdiff/objdiff", "report", "generate", "-p", "build/parks",
                    "-o", "build/parks/report.json"], check=True, stdout=subprocess.DEVNULL)
    report = json.load(open("build/parks/report.json"))
    return {u["name"]: {f["name"]: (float(f.get("fuzzy_match_percent", 0)), int(f.get("size", 0)))
                        for f in u.get("functions", [])}
            for u in report["units"]}


def sizes(path):
    """{function: bytes} of one of our objects."""
    out = subprocess.run(["mips-linux-gnu-nm", "-S", "--defined-only", path],
                         capture_output=True, text=True, check=True).stdout
    return {p[3]: int(p[1], 16) for p in (l.split() for l in out.splitlines()) if len(p) == 4 and p[2] in "Tt"}


def main():
    os.chdir(ROOT)
    write_ninja()
    ninja = open(NINJA).read()
    units = sorted(os.path.relpath(p, "src")[:-2] for p in glob.glob("src/**/*.c", recursive=True))
    units = [u for u in units if "build %s:" % obj(u) in ninja]
    parked = {os.path.relpath(p, "src")[:-2]: park.parks(open(p).read())
              for p in glob.glob("src/**/*.c", recursive=True)}
    failed = compile_units(units)
    scores = score()

    rows = []
    for unit, parks in sorted(parked.items()):
        ours = sizes(obj(unit)) if parks and os.path.exists(obj(unit)) else {}
        for p in sorted(parks, key=lambda p: p.name):
            row = dict.fromkeys(COLUMNS, "")
            fuzzy, retail = scores.get(unit, {}).get(p.name, (None, 0))
            row.update(unit=unit, func=p.name, compiles="no")
            if retail:
                row.update(retail_bytes=retail, retail_insns=retail // 4)
            if p.broken:
                row["error"] = p.broken
            elif unit not in units:
                row["error"] = "unit is not in build.ninja"
            elif unit in failed:
                func, msg = failed[unit]
                row["error"] = msg if func == p.name else "unit failed%s: %s" % (" in " + func if func else "", msg)
            elif p.name not in ours or not retail:
                row["error"] = "no symbol of this name in %s object" % ("our" if retail else "the original")
            else:
                row.update(compiles="yes", fuzzy="%.2f" % fuzzy, bytes=ours[p.name], insns=ours[p.name] // 4,
                           exact_size="yes" if ours[p.name] == retail else "no")
            rows.append(row)

    os.makedirs("reports", exist_ok=True)
    with open(TSV, "w") as f:
        f.write("\t".join(COLUMNS) + "\n")
        for row in rows:
            f.write("\t".join(str(row[c]).replace("\t", " ") for c in COLUMNS) + "\n")

    good = [r for r in rows if r["compiles"] == "yes"]
    print("parks: %d in %s, %d compile, %d of retail's size" % (
        len(rows), TSV, len(good), sum(r["exact_size"] == "yes" for r in good)))
    for r in good:
        if float(r["fuzzy"]) == 100 and r["exact_size"] == "yes":
            print("parks: 100%% at retail's size, ready to convert: %s %s" % (r["unit"], r["func"]))
    for unit, (func, msg) in sorted(failed.items()):
        print("parks: %s does not compile%s: %s" % (unit, " (%s)" % func if func else "", msg))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
