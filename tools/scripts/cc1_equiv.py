#!/usr/bin/env python3
"""Prove the permuter's native toolchain emits what the reference x86 one emits.

    tools/scripts/cc1_equiv.py                 # ~3 min; exit 0 only if everything is identical
    tools/scripts/cc1_equiv.py --mutants 0     # skip the permuter-mutated sources

Needs report mode (`make objdiff-config`) and an arm64 host. Run it after any change to
tools/permuter-native/, to a preset in gears.toml, or to the compilers. It runs every job
once in the reference container (ethos:latest, tools/gcc-*) and once in the native one
(/opt/cc1) and compares the bytes:

  unit    every unit's build/src/*.c.i under its own preset: cc1's .s, then maspsx+as's .o
  cross   every unit under each other compiler in use (more code through each cc1)
  park    every parked body as the permuter preprocesses it: cpp output, .s and .o
  mutant  candidates the permuter generated from a spread of parks: .s and .o, or the
          same failure. These are the odd shapes real sources do not have.
  asm     every original .s that build.ninja assembles (the permuter's target.o)

Work files land in build/cc1-equiv/ (gitignored).
"""
import argparse
import collections
import glob
import hashlib
import json
import multiprocessing
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SCRIPTS = os.path.join(ROOT, "tools", "scripts")
WORK = os.path.join("build", "cc1-equiv")
sys.path.insert(0, SCRIPTS)
sys.path.insert(0, os.path.join(ROOT, "tools", "rounds"))
import park  # noqa: E402
import permute  # noqa: E402
import permute_sweep  # noqa: E402
import preset_for  # noqa: E402


def units():
    return sorted(os.path.relpath(p, os.path.join(ROOT, "build", "src"))[:-4]
                  for p in glob.glob(os.path.join(ROOT, "build", "src", "**", "*.c.i"), recursive=True))


def preset_name(unit):
    """preset_for.py's rule: the last preset in gears.toml listing the unit wins."""
    binary = unit.split("/")[0]
    stripped = unit.split("/", 1)[1] if unit.count("/") > 1 else unit
    name = "Default"
    for n, paths, _ in preset_for.presets():
        paths = [p.replace("{binary}", binary) for p in paths]
        if any((unit + ".").startswith(p) or (stripped + ".").startswith(p) for p in paths):
            name = n
    return name


# ---------------------------------------------------------------- inside a container

def sha(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def compile_job(job):
    """One source through cc1 and (unless cross) maspsx+as: {id, s, o}."""
    ident, side, src, f, assemble = job
    cc1 = permute.cc1_path(f["gcc"]) if side == "native" else os.path.join("tools", f["gcc"], "cc1")
    # The same output paths on both sides, so nothing path-derived can differ.
    stem = os.path.join("/tmp", "eq-" + hashlib.sha1(ident.encode()).hexdigest()[:16])
    out = {"id": ident}
    flags = f["opt"].split() + f["gp"].split()
    r = subprocess.run([cc1] + flags + f["cc"].split() + ["-quiet", "-o", stem + ".s", src],
                       stdin=subprocess.DEVNULL, capture_output=True)
    out["s"] = sha(stem + ".s") if r.returncode == 0 else "fail %d" % r.returncode
    if assemble and r.returncode == 0:
        with open(stem + ".s", "rb") as s:
            m = subprocess.run(["python3", "tools/maspsx/maspsx.py"] + f["msx"].split()
                               + [f["endian"], "-Iinclude", "-I", "build"] + flags
                               + ["-march=r3000", "-mtune=r3000", "-no-pad-sections", "-o", stem + ".o"],
                               stdin=s, capture_output=True)
        ok = m.returncode == 0 and os.path.exists(stem + ".o")
        out["o"] = sha(stem + ".o") if ok else "fail %d" % m.returncode
    for p in (stem + ".s", stem + ".o"):
        if os.path.exists(p):
            os.remove(p)
    return out


def asm_job(job):
    ident, _, src, f, _ = job
    stem = os.path.join("/tmp", "eq-" + hashlib.sha1(ident.encode()).hexdigest()[:16])
    r = subprocess.run(["mips-linux-gnu-as", f["endian"], "-Iinclude", "-I", "build"] + f["opt"].split()
                       + f["gp"].split() + ["-march=r3000", "-mtune=r3000", "-no-pad-sections", "-o", stem + ".o", src],
                       capture_output=True)
    out = {"id": ident, "o": sha(stem + ".o") if r.returncode == 0 else "fail %d" % r.returncode}
    if os.path.exists(stem + ".o"):
        os.remove(stem + ".o")
    return out


def park_job(job):
    """Preprocess one parked body exactly as permute.setup does (cpp differs per image)."""
    side, unit, func, f = job
    sys.path.insert(0, permute.TOOL)
    from strip_other_fns import strip_other_fns

    source, _ = permute.function_source(unit, func)
    name = "%s__%s" % (unit.replace("/", "_"), func)
    raw = os.path.join(WORK, side, name + ".unit.c")
    with open(raw, "w") as out:
        out.write(source)
    cpp = ["mips-linux-gnu-cpp", "-P", "-Iinclude", "-I", "build", "-I", os.path.dirname(os.path.join("src", unit + ".c"))]
    cpp += [a for a in f["cpp"].split() if a not in ("-MMD", "-MP")] + ["-DNON_MATCHING", "-DSKIP_ASM", "-DPERMUTER", raw]
    r = subprocess.run(cpp, capture_output=True, text=True)
    os.remove(raw)
    if r.returncode:
        return {"name": name, "unit": unit, "func": func, "i": "fail"}
    text = r.stdout.replace("/%s/" % side, "/")
    try:
        text = strip_other_fns(text, func)
    except Exception:    # a body the permuter's pruner cannot read: compare it whole
        pass
    path = os.path.join(WORK, side, name + ".c")
    with open(path, "w") as out:
        out.write(text)
    return {"name": name, "unit": unit, "func": func, "i": sha(path)}


def inside(side, step):
    """Run one step's jobs in this container; results to build/cc1-equiv/<side>/<step>.json."""
    os.chdir(ROOT)
    jobs = json.load(open(os.path.join(WORK, step + ".jobs.json")))
    with multiprocessing.Pool() as pool:
        if step == "park":
            os.makedirs(os.path.join(WORK, side), exist_ok=True)
            results = pool.map(park_job, [[side] + j for j in jobs])
        else:
            results = pool.map(asm_job if step == "asm" else compile_job,
                               [[j[0], side] + j[2:] for j in jobs], chunksize=4)
    json.dump(results, open(os.path.join(WORK, side, step + ".json"), "w"))


# ---------------------------------------------------------------- on the host

def docker(side, args, env=()):
    if side == "native":
        image = subprocess.check_output([os.path.join(ROOT, "tools", "permuter-native", "image.sh")], text=True).strip()
        platform = "linux/arm64"
    else:
        image, platform = "ethos:latest", "linux/amd64"
    flags = [x for e in env for x in ("-e", e)]
    subprocess.check_call(["docker", "run", "--rm", "--init", "--platform=" + platform] + flags
                          + ["-v%s:/xenogears-decomp" % ROOT, "-w", "/xenogears-decomp", image] + args,
                          stdin=subprocess.DEVNULL)


def compare(step, jobs):
    """Run a step on both sides -> ({id: ref result}, [ids that differ])."""
    with open(os.path.join(ROOT, WORK, step + ".jobs.json"), "w") as f:
        json.dump(jobs, f)
    got = {}
    for side in ("ref", "native"):
        os.makedirs(os.path.join(ROOT, WORK, side), exist_ok=True)
        docker(side, ["python3", "tools/scripts/cc1_equiv.py", "--inside", side, step])
        rows = json.load(open(os.path.join(ROOT, WORK, side, step + ".json")))
        got[side] = {r.get("id", r.get("name")): r for r in rows}
    assert got["ref"].keys() == got["native"].keys()
    return got["ref"], sorted(k for k in got["ref"] if got["ref"][k] != got["native"][k])


def mutants(parks, flags, count, seconds):
    """Candidates from `count` parks per compiler+flags combination, as permute.py makes them."""
    groups = collections.defaultdict(list)
    for p in parks:
        groups[tuple(flags[p["unit"]][k] for k in ("gcc", "opt", "gp", "msx"))].append(p)
    found, used = [], 0
    for key, group in sorted(groups.items()):
        done = 0
        for p in group:
            if done == count:
                break
            dump = os.path.join(WORK, "mutants", p["name"])
            os.makedirs(os.path.join(ROOT, dump))
            # A park the permuter cannot parse dumps only its base; try the next one.
            subprocess.run([os.path.join(ROOT, "tools", "scripts", "permute.sh"), p["unit"], p["func"],
                            "--minutes", str(seconds / 60.0), "--keep", "0"],
                           cwd=ROOT, env=dict(os.environ, PERMUTE_DUMP="/xenogears-decomp/" + dump),
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            shutil.rmtree(os.path.join(ROOT, "permuter", p["func"]), ignore_errors=True)
            made = sorted(os.listdir(os.path.join(ROOT, dump)))
            if len(made) > 1:
                done += 1
                used += 1
                # An even sample: thousands per park would add time, not variety.
                for name in made[::max(1, len(made) // 150)]:
                    found.append((p["unit"], os.path.join(dump, name)))
    return found, used


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "--inside":
        return inside(sys.argv[2], sys.argv[3])
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--mutants", type=int, default=2, help="parks per compiler+flags combination to mutate (0: none)")
    ap.add_argument("--mutant-seconds", type=float, default=10)
    a = ap.parse_args()

    os.chdir(ROOT)
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    all_units = units()
    if not all_units:
        sys.exit("cc1_equiv: no build/src/*.c.i: run 'make objdiff-config' first")
    flags = {u: permute.ninja_flags(u) for u in all_units}
    preset = {u: preset_name(u) for u in all_units}
    compilers = sorted({f["gcc"] for f in flags.values()})
    for gcc in compilers:
        docker("native", ["test", "-x", "/opt/cc1/%s/cc1" % gcc])

    report = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0]))
    differences = []

    def tally(kind, unit_of, ref, differ):
        for ident in ref:
            unit = unit_of[ident]
            cell = report[preset[unit]][kind]
            cell[0] += 1
            cell[1] += ident in differ
        differences.extend("%s %s" % (kind, i) for i in differ)

    def jobs_for(items):
        return [[ident, None, src, f, assemble] for ident, src, f, assemble in items]

    # unit and cross
    items = [(u, "build/src/%s.c.i" % u, flags[u], True) for u in all_units]
    ref, differ = compare("unit", jobs_for(items))
    tally("unit", {u: u for u in all_units}, ref, set(differ))
    failed = [u for u in ref if ref[u]["s"].startswith("fail") or ref[u]["o"].startswith("fail")]

    unit_of, items = {}, []
    for u in all_units:
        for gcc in compilers:
            if gcc != flags[u]["gcc"]:
                ident = "%s@%s" % (u, gcc)
                unit_of[ident] = u
                items.append((ident, "build/src/%s.c.i" % u, dict(flags[u], gcc=gcc), False))
    ref, differ = compare("cross", jobs_for(items))
    tally("cross", unit_of, ref, set(differ))

    # parks
    parks = [[unit, func] for _, unit, func, _ in permute_sweep.parks(ROOT) if unit in flags]
    ref, differ = compare("park", [[u, f, flags[u]] for u, f in parks])
    tally("park-cpp", {n: r["unit"] for n, r in ref.items()}, ref, set(differ))
    good = [r for n, r in sorted(ref.items()) if r["i"] != "fail" and n not in differ]
    items = [(r["name"], os.path.join(WORK, "ref", r["name"] + ".c"), flags[r["unit"]], True) for r in good]
    unit_of = {r["name"]: r["unit"] for r in good}
    ref, differ = compare("park-cc", jobs_for(items))
    tally("park", unit_of, ref, set(differ))
    compiled = [r for r in good if not ref[r["name"]].get("o", "fail").startswith("fail")]

    used = 0
    if a.mutants:
        found, used = mutants(compiled, flags, a.mutants, a.mutant_seconds)
        unit_of = {src: unit for unit, src in found}
        ref, differ = compare("mutant", jobs_for([(src, src, flags[unit], True) for unit, src in found]))
        tally("mutant", unit_of, ref, set(differ))

    # the original asm
    text = open("build.ninja").read()
    default = {k: re.search(r"^%s = (.*)$" % n, text, re.M).group(1)
               for k, n in (("opt", "optimization_flag"), ("gp", "gp_flag"), ("endian", "endianness"))}
    items = []
    for m in re.finditer(r"^build \S+: as (\S+)\n((?:  .*\n)*)", text, re.M):
        own = dict(re.findall(r"^  (\w+) = (.*)$", m.group(2), re.M))
        f = {"endian": default["endian"], "opt": own.get("optimization_flag", default["opt"]),
             "gp": own.get("gp_flag", default["gp"])}
        items.append((m.group(1), m.group(1), f, False))
    asm_ref, asm_differ = compare("asm", jobs_for(items))
    differences.extend("asm %s" % i for i in asm_differ)

    kinds = ["unit", "cross", "park", "park-cpp", "mutant"]
    print("\ncompared / differing, by preset of the unit the source came from:")
    print("%-22s %-20s" % ("preset", "compiler(s)") + "".join("%12s" % k for k in kinds))
    total = collections.Counter()
    for name in sorted(report):
        gccs = sorted({flags[u]["gcc"].replace("gcc-", "").replace("-psx", "") for u in all_units if preset[u] == name})
        row = "%-22s %-20s" % (name, ",".join(gccs))
        for k in kinds:
            n, d = report[name].get(k, [0, 0])
            total[k] += n
            row += "%12s" % ("%d/%d" % (n, d))
        print(row)
    print("%-43s" % "total compared" + "".join("%12d" % total[k] for k in kinds))
    print("original asm files assembled: %d, differing: %d" % (len(asm_ref), len(asm_differ)))
    print("mutated parks: %d; unit sources the reference itself fails on: %d" % (used, len(failed)))
    if differences:
        print("DIFFERENT (%d):" % len(differences))
        print("\n".join(differences[:60]))
        sys.exit(1)
    print("IDENTICAL")


if __name__ == "__main__":
    main()
