#!/usr/bin/env python3
"""Count every live C function as matched in an objdiff report, in place.

    tools/progress/verified.py build/progress.json

Only valid right after `make check` passed on the same sources (`make report`
runs it first): a unit's C file then links byte-identically, so each of its
functions that is not assembly (an ASM_SOURCE line or an INCLUDE_ASM stub) came
from C and is matched. objdiff
compares unlinked objects, and scores some of them below 100 because they spell
a relocation differently (a section-relative jump table, `D_x + 0x20` for
`D_y`) from the original.
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
STUB = re.compile(r'^\s*(?:INCLUDE_ASM|ASM_SOURCE)\(\s*"([^"]*)"\s*,\s*(\w+)', re.M)


def stubbed(src):
    """Every label that comes from assembly in this C file, including those inside a stub's .s."""
    out = set()
    with open(src, errors="replace") as fh:
        includes = STUB.findall(fh.read())
    for folder, name in includes:
        out.add(name)
        with open(os.path.join(ROOT, folder, name + ".s"), errors="replace") as fh:
            out.update(re.findall(r"^\s*glabel\s+(\w+)", fh.read(), re.M))
    return out


def credit(measures, size, old):
    total = int(measures["total_code"])
    measures["matched_code"] = str(int(measures.get("matched_code", 0)) + size)
    measures["matched_functions"] = measures.get("matched_functions", 0) + 1
    measures["matched_code_percent"] = 100 * int(measures["matched_code"]) / total
    measures["matched_functions_percent"] = 100 * measures["matched_functions"] / measures["total_functions"]
    measures["fuzzy_match_percent"] = measures.get("fuzzy_match_percent", 0) + (100 - old) * size / total


def main():
    path = sys.argv[1]
    with open(path) as fh:
        report = json.load(fh)
    categories = {c["id"]: c["measures"] for c in report.get("categories", [])}
    count = 0
    for unit in report["units"]:
        src = os.path.join(ROOT, "src", unit["name"] + ".c")
        if not os.path.exists(src):
            continue
        stubs = stubbed(src)
        for f in unit.get("functions", []):
            old = f.get("fuzzy_match_percent", 0)
            if old >= 100 or f["name"] in stubs:
                continue
            f["fuzzy_match_percent"] = 100.0
            size = int(f["size"])
            owners = [unit["measures"], report["measures"]]
            owners += [categories[c] for c in unit.get("metadata", {}).get("progress_categories", [])]
            for m in owners:
                credit(m, size, old)
            count += 1
    with open(path, "w") as fh:
        json.dump(report, fh, separators=(",", ":"))
    print("verified: %d live C functions below 100%% in objdiff counted as matched" % count, file=sys.stderr)


if __name__ == "__main__":
    main()
