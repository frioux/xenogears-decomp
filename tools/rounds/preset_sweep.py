#!/usr/bin/env python3
"""Screen whole units against every compiler x -G x maspsx variant.

    tools/rounds/preset_sweep.py                     # every unit with a park or a stub
    tools/rounds/preset_sweep.py field/main/misc9    # just these units
    tools/rounds/preset_sweep.py --report            # summarize the TSV, no compiling

A preset chosen because "the matched functions match under it" can be wrong when those
functions were steered to it; the parks are the evidence. For each unit every park is
made live (in a scratch copy, the source is not touched), the unit is compiled under
each candidate in one container, and each object is diffed once.

Results: scratch/preset_sweep/<unit>.json (every function's score under every candidate)
and scratch/preset_sweep.tsv (one row per unit and candidate):
  park100   parks at 100.00
  parksum   sum of park scores
  kept/own  functions at 100.00 under the own preset that still are
  lost      the ones that are not, with their score
Units with a cached .json are skipped unless --retry. Requires report mode.
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import park_sweep as ps  # noqa: E402

OUT = os.path.join(ROOT, "scratch", "preset_sweep")
TSV = os.path.join(ROOT, "scratch", "preset_sweep.tsv")
GCCS = ["2.6.0", "2.6.3", "2.7.2", "2.7.2-cdk"]
GPS = ["-G0", "-G8"]
# aspsx 2.67 implies --dont-expand-li (and changes sltu / gp offsets)
MASPSX = {
    "li": "", "noli": "--dont-expand-li", "267": "--aspsx-version=2.67",
    "li+div": "--expand-div", "noli+div": "--dont-expand-li --expand-div",
    "267+div": "--aspsx-version=2.67 --expand-div",
}
COMMON = "--use-comm-section --run-assembler"


def ninja_vars():
    """(globals, {edge output: {var: value}}) from build.ninja."""
    glob, edges, cur = {}, {}, None
    for line in open(os.path.join(ROOT, "build.ninja")):
        line = line.rstrip("\n")
        if line.startswith("build "):
            cur = edges.setdefault(line[6:].split(":")[0], {})
        elif line.startswith("  ") and cur is not None and " = " in line:
            k, v = line.strip().split(" = ", 1)
            cur[k] = v
        elif " = " in line and not line.startswith(" "):
            k, v = line.split(" = ", 1)
            glob[k], cur = v, None
    return glob, edges


def own_preset(unit, glob, edges):
    cc = edges.get("build/src/%s.c.s" % unit, {})
    ms = edges.get("build/src/%s.c.o" % unit, {})
    get = lambda e, k: e.get(k, glob.get(k, ""))
    return (get(cc, "gcc"), get(cc, "optimization_flag"), get(cc, "gp_flag"), get(ms, "maspsx_flags"))


def label(gcc, gp, variant):
    return "%s %s %s" % (gcc, gp, variant)


def canon(flags):
    """A maspsx flag string as one of the MASPSX keys, or None (e.g. PSY-Q's 2.56)."""
    want = set(flags.split()) - set(COMMON.split())
    for key, f in MASPSX.items():
        if set(f.split()) == want:
            return key


def docker(script):
    return subprocess.run(
        ["docker", "run", "--rm", "-i", "--platform=linux/amd64", "-v", ROOT + ":/xenogears-decomp",
         "-w", "/xenogears-decomp", "ethos:latest", "/bin/bash", "-s"],
        input=". /.venv/bin/activate\n" + script, capture_output=True, text=True)


def compile_all(unit, funcs, cands, glob, work, tag):
    """Un-park `funcs` into a scratch copy and compile it under every candidate.
    Returns {label: object path} for those that compiled."""
    park = ps.load_park()
    text = open(os.path.join(ROOT, "src", unit + ".c")).read()
    for name in funcs:
        text = park.unpark(text, name) or text
    rel = os.path.relpath(work, ROOT)
    open(os.path.join(work, tag + ".c"), "w").write(text)
    lines = ["W=%s; T=%s" % (rel, tag),
             "mips-linux-gnu-cpp -Iinclude -I build -iquote src/%s -DSKIP_ASM %s -o $W/$T.i $W/$T.c "
             ">$W/$T.cpp.log 2>&1 || exit 0" % (os.path.dirname(unit), glob["cpp_flags"])]
    cc_flags = " ".join(f for f in glob["cc_flags"].split() if not f.startswith("-mcpu="))
    objs, done = {}, {}
    for i, (lab, (gcc, opt, gp, msx)) in enumerate(cands.items()):
        key = (gcc, opt, gp)
        if key not in done:
            done[key] = "$W/$T.%d.s" % len(done)
            lines.append("tools/%s/cc1 %s %s %s -o %s $W/$T.i >/dev/null 2>&1 || rm -f %s"
                         % (gcc, opt, gp, cc_flags, done[key], done[key]))
        lines.append("[ -f %s ] && python3 tools/maspsx/maspsx.py %s %s -Iinclude -I build %s %s "
                     "-march=r3000 -mtune=r3000 -no-pad-sections -o $W/$T.%d.o %s </dev/null >/dev/null 2>&1"
                     % (done[key], msx, glob["endianness"], opt, gp, i, done[key]))
        objs[lab] = os.path.join(work, "%s.%d.o" % (tag, i))
    for p in objs.values():
        if os.path.exists(p):
            os.remove(p)
    r = docker("\n".join(lines) + "\ntrue\n")
    if r.returncode:
        sys.exit("docker failed for %s: %s" % (unit, r.stderr[-500:]))
    return {k: p for k, p in objs.items() if os.path.exists(p)}


def diff(unit, obj):
    r = subprocess.run(
        [os.path.join(ROOT, "tools/objdiff/objdiff-cli"), "diff",
         "-1", os.path.join(ROOT, "expected/asm", unit + ".s.o"), "-2", obj,
         "-o", "-", "--format", "json"], capture_output=True, text=True)
    if not r.stdout:
        return {}
    return {s["name"]: s["match_percent"] for s in json.loads(r.stdout).get("right", {}).get("symbols", [])
            if s.get("name") and s.get("size") and "match_percent" in s}


def stubs(text):
    return ps.load_park().strip_parks(text).count("INCLUDE_ASM(")


def screen(unit, glob, edges):
    work = os.path.join(OUT, "work", unit.replace("/", "_"))
    os.makedirs(work, exist_ok=True)
    parks = ps.parked_funcs(os.path.join(ROOT, "src", unit + ".c"))
    gcc, opt, gp, msx = own_preset(unit, glob, edges)
    cands = {"own": (gcc, opt, gp, msx)}
    for g in GCCS:
        for p in GPS:
            for v, f in MASPSX.items():
                cands[label(g, p, v)] = ("gcc-%s-psx" % g, opt, p, ("%s %s" % (f, COMMON)).strip())

    # a body that stops the unit compiling under its own preset is left parked
    live, broken = list(parks), []
    own = {"own": cands["own"]}
    if not compile_all(unit, live, own, glob, work, "probe"):
        live = [n for n in parks if compile_all(unit, [n], own, glob, work, "probe")]
        broken = [n for n in parks if n not in live]
    objs = compile_all(unit, live, cands, glob, work, "all")
    cache, scores = {}, {}
    for lab, path in objs.items():
        h = hashlib.md5(open(path, "rb").read()).hexdigest()
        if h not in cache:
            cache[h] = diff(unit, path)
        scores[lab] = cache[h]
    # a body only some compilers reject takes the whole unit down there: find which bodies
    # each of those compiles alone (one container per body), then compile the survivors
    failed = {k: v for k, v in cands.items() if k not in objs}
    if failed and live:
        ok = {lab: [] for lab in failed}
        for name in live:
            for lab in compile_all(unit, [name], failed, glob, work, "retry"):
                ok[lab].append(name)
        groups = {}
        for lab, names in ok.items():
            groups.setdefault(tuple(names), {})[lab] = failed[lab]
        for names, group in groups.items():
            for lab, path in compile_all(unit, list(names), group, glob, work, "retry").items():
                scores[lab] = diff(unit, path)

    own_key = canon(msx)
    data = {"unit": unit, "parks": parks, "broken": broken,
            "stubs": stubs(open(os.path.join(ROOT, "src", unit + ".c")).read()),
            "preset": "%s %s %s [%s]" % (gcc, opt, gp, " ".join(set(msx.split()) - set(COMMON.split()))),
            "own_label": label(gcc[4:-4], gp, own_key) if own_key else "own", "scores": scores}
    json.dump(data, open(os.path.join(OUT, unit.replace("/", "_") + ".json"), "w"))
    subprocess.run(["rm", "-rf", work])
    print("done %s (%d parks, %d candidates, %d distinct objects)"
          % (unit, len(parks), len(scores), len(cache)), flush=True)


def summarize(d):
    """{label: (park100, parksum, kept, matched, lost)}"""
    own = d["scores"].get("own", {})
    matched = [n for n, v in own.items() if v >= 100 and n not in d["parks"]]
    # non-parks short of 100 (relocation form) must not get worse either
    near = {n: v for n, v in own.items() if v < 100 and n not in d["parks"]}
    out = {}
    for lab, sc in d["scores"].items():
        lost = ["%s=%.2f" % (n, sc.get(n, 0)) for n in matched if sc.get(n, 0) < 100]
        lost += ["%s=%.2f<%.2f" % (n, sc.get(n, 0), v) for n, v in near.items() if sc.get(n, 0) < v - 0.005]
        total = len(matched) + len(near)
        out[lab] = (sum(sc.get(n, 0) >= 100 for n in d["parks"]), sum(sc.get(n, 0) for n in d["parks"]),
                    total - len(lost), total, sorted(lost))
    return out


def load_all():
    return [json.load(open(os.path.join(OUT, f))) for f in sorted(os.listdir(OUT)) if f.endswith(".json")]


def report(data):
    with open(TSV, "w") as f:
        f.write("unit\tcandidate\town_preset\tparks\tstubs\tpark100\tparksum\tkept\tmatched\tlost\n")
        for d in data:
            for lab, (n100, total, kept, matched, lost) in summarize(d).items():
                f.write("\t".join(map(str, [d["unit"], lab, d["preset"], len(d["parks"]), d["stubs"],
                                            n100, "%.2f" % total, kept, matched, " ".join(lost)])) + "\n")
    # candidates that beat the own preset: more parks at 100, or a clearly higher sum
    for d in data:
        if not d["parks"] or "own" not in d["scores"]:
            if d["parks"]:
                print("%s: own preset did not compile" % d["unit"])
            continue
        s = summarize(d)
        b = s["own"]
        better = [(v[0], v[2] - v[3], v[1], lab) for lab, v in s.items()
                  if lab != "own" and (v[0] > b[0] or v[1] > b[1] + 1.0)]
        if not better:
            continue
        print("%s  [%s]  parks=%d own: %d@100 sum=%.2f matched=%d"
              % (d["unit"], d["preset"], len(d["parks"]), b[0], b[1], b[3]))
        seen = {}
        for n100, neg, total, lab in sorted(better, reverse=True):
            seen.setdefault((n100, neg, round(total, 2)), []).append(lab)
        for (n100, neg, total), labs in list(seen.items())[:5]:
            print("    %d@100 sum=%.2f lost=%d  %s%s" % (n100, total, -neg, labs[0],
                  " (+%d same)" % (len(labs) - 1) if len(labs) > 1 else ""))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("units", nargs="*")
    ap.add_argument("--report", action="store_true")
    ap.add_argument("--retry", action="store_true")
    ap.add_argument("-j", type=int, default=2)
    args = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    if args.report:
        return report(load_all())
    glob, edges = ninja_vars()
    src = os.path.join(ROOT, "src")
    units = args.units or sorted(
        os.path.relpath(os.path.join(d, f), src)[:-2]
        for d, _, fs in os.walk(src) for f in fs
        if f.endswith(".c") and "INCLUDE_ASM(" in open(os.path.join(d, f)).read())
    todo = [u for u in units
            if (args.retry or args.units or not os.path.exists(os.path.join(OUT, u.replace("/", "_") + ".json")))
            and os.path.exists(os.path.join(ROOT, "expected/asm", u + ".s.o"))]
    skipped = [u for u in units if not os.path.exists(os.path.join(ROOT, "expected/asm", u + ".s.o"))]
    print("%d units (%d to screen)%s" % (len(units), len(todo),
          "; no expected object: " + " ".join(skipped) if skipped else ""), flush=True)
    with ThreadPoolExecutor(args.j) as ex:
        for _ in ex.map(lambda u: screen(u, glob, edges), todo):
            pass
    report(load_all())


if __name__ == "__main__":
    main()
