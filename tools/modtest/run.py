#!/usr/bin/env python3
"""Build and boot modified games, and prove each modification took effect (`make mod-test`).

    tools/modtest/run.py [--only NAME]... [--no-boot] [--disc1 BIN] [--disc2 BIN]

Each modification is a patch in this directory. They are applied to a scratch copy of the tree
(build/modtest/xenogears-decomp, made anew by each run), never to the sources here, so an
interrupted run leaves nothing modified. For each one the copy is built shiftable, a disc 1
image is written and boot_test.py --mode field plays it from power-on; the proof is read from
the RAM dumps of its stages, at the addresses the modified ELFs give. A modification of an
overlay the opening does not load is booted with --mode full and the forced visit that loads it
(boot_test.py says how much weaker evidence that is). `baseline` is the unmodified build,
`combined` is every modification at once (with every visit they need, and a disc 2 image
written from the same binaries and checked), and `overflow` must be refused.

A build that a tool crashed in, or that ran into its time limit, is run once more and the
variant's line says so; a second failure fails it.

Outputs are under build/modtest/<name>/: the linked binaries, boot.log and, for a modification
that fails, the RAM dumps and screenshots. It needs Docker (or linux/x86_64), PCSX-Redux and
the original images (default: the first .bin under disc/disc1/ and disc/disc2/).
"""
import argparse
import os
import platform
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "scripts"))
from elfmini import Elf  # noqa: E402

BASE = ROOT / "build" / "modtest"
WORK = BASE / "xenogears-decomp"  # the build locates the project by this name
EXE = "slus_006.64"
RAM_BASE = 0x80000000
# A build takes a minute or two, several times that on a loaded machine. One that reaches this
# has hung, as a step now and then does under Rosetta, and is run once more. The hang seen was
# shiftable.py's threads deadlocked in futexes while linking, with every signal blocked: only
# SIGKILL ends that, so `timeout` sends it KILL_SECONDS after its SIGTERM.
BUILD_SECONDS = 900
KILL_SECONDS = 10
BOOT_SECONDS = 330  # for each emulator run; boot_test.py stops its emulator at 300
STAGES = ["movie", "title", "title_menu", "new_game", "battle", "after_battle", "field_menu", "menu_closed"]
# not part of the copy: generated, or (.git) not needed to build
SKIP = {"build", "expected", "asm", "linker", ".git", "shift_layout.tsv"}


class Failed(Exception):
    pass


class Build:
    """The linked binaries of one variant, and the RAM dumps of its boot."""

    def __init__(self, directory):
        self.directory = directory
        self._elfs = {}
        self._ram = {}

    def elf(self, binary):
        if binary not in self._elfs:
            self._elfs[binary] = Elf(self.directory / "out" / f"{binary}.elf")
        return self._elfs[binary]

    def value(self, binary, symbol):
        values = self.elf(binary).values()
        if symbol not in values:
            raise Failed(f"{binary} does not define {symbol}")
        return values[symbol]

    def ram(self, stage):
        if stage not in self._ram:
            path = self.directory / "boot" / "field" / f"{stage}.ram"
            if not path.exists():
                # a visit's own stage; its repeat of the field route is not looked at
                path = next(self.directory.glob(f"boot/*/{stage}.ram"), None)
            if path is None:
                raise Failed(f"the {stage} stage was not reached")
            self._ram[stage] = path.read_bytes()
        return self._ram[stage]

    def words(self, stage, binary, symbol, count=1, offset=0):
        at = self.value(binary, symbol) + offset - RAM_BASE
        return list(struct.unpack_from(f"<{count}I", self.ram(stage), at))

    def word(self, stage, binary, symbol, offset=0):
        return self.words(stage, binary, symbol, 1, offset)[0]

    def string(self, stage, address):
        ram, at = self.ram(stage), address - RAM_BASE
        return ram[at:ram.index(b"\0", at)].decode("latin-1")


def require(condition, what):
    if not condition:
        raise Failed(what)


def rising(build, binary, symbol, stages=STAGES, offset=0):
    values = [build.word(s, binary, symbol, offset) for s in stages]
    require(all(a < b for a, b in zip(values, values[1:])), f"{symbol} does not rise: {values}")
    return f"{symbol} rises {values[0]} -> {values[-1]} over {len(values)} stages"


# Each proof returns what it saw, or raises Failed.
def exe_code(build):
    return rising(build, EXE, "g_ModVBlankCount")


def exe_data_bss(build):
    for stage in STAGES:
        data = build.words(stage, EXE, "g_ModData", 4)
        require(data == [0x584D4F44, 0x11, 0x22, 0x33], f"g_ModData is {data} at {stage}")
        bss = build.words(stage, EXE, "g_ModBss", 0x200)
        require(not any(bss[:-1]) and bss[-1] == 0x584D4F77, f"g_ModBss is wrong at {stage}")
    return "g_ModData holds its values and g_ModBss is zero but for the word written, at every stage"


def field_code(build):
    stages = ["title", "new_game", "field_menu", "menu_closed"]
    values = [build.word(s, "field", "g_ModFieldFrames") for s in stages]
    require(all(0 < v < 1000000 for v in values) and values[2] < values[3], f"g_ModFieldFrames: {values}")
    return f"g_ModFieldFrames {values}"


def battle_code(build):
    value = build.word("battle", "battle", "g_ModBattleFrames")
    require(0 < value < 1000000, f"g_ModBattleFrames is {value}")
    return f"g_ModBattleFrames {value}"


def menu_code(build):
    values = [build.word(s, "menu", "g_ModMenuFrames") for s in ("title_menu", "field_menu")]
    require(all(0x10000000 < v < 0x10100000 for v in values), f"g_ModMenuFrames: {values}")
    return f"g_ModMenuFrames counted {[v - 0x10000000 for v in values]} frames up from its initial value"


def visit_counter(binary, symbol, visit, initial=0):
    """A counter in an overlay that a forced visit loads, read twice while it is loaded."""
    def proof(build):
        values = [build.word(s, binary, symbol) for s in (visit, f"{visit}_later")]
        require(initial < values[0] < values[1] < initial + 1000000, f"{symbol}: {values}")
        counted = [v - initial for v in values]
        start = " up from its initial value" if initial else ""
        return f"{symbol} counted {counted} frames{start} in the forced {visit} visit"
    return proof


def exe_string(build):
    want = "LsKernel:Program Not Defined (this string is longer in a mod)"
    for stage in ("title", "menu_closed"):
        got = build.string(stage, build.word(stage, EXE, "g_KernelErrorDescriptions"))
        require(got == want, f"g_KernelErrorDescriptions[0] reads {got!r}")
        length = build.word(stage, EXE, "g_ModExeStringLength")
        require(length == len(want), f"g_ModExeStringLength is {length}, not {len(want)}")
    return f"the game reads all {len(want)} characters through the table"


def field_string(build):
    want = "Clear OTAG (this string is longer in a mod)"
    for stage in ("title", "menu_closed"):
        got = build.string(stage, build.value("field", "g_StrFieldClearOtagTag"))
        require(got == want, f"g_StrFieldClearOtagTag reads {got!r}")
        length = build.word(stage, "field", "g_ModFieldStringLength")
        require(length == len(want), f"g_ModFieldStringLength is {length}, not {len(want)}")
    return f"the field reads all {len(want)} characters"


def exe_function(build):
    return rising(build, EXE, "g_ModHookCalls")


def field_function(build):
    heap = build.value(EXE, "g_HeapStart")
    got = build.word("new_game", "field", "g_ModFieldHeapStart")
    require(got == heap, f"SystemGetHeapStart() returned {got:#x} to the field, g_HeapStart is {heap:#x}")
    got = build.word("new_game", "field", "g_ModFieldFromExe")
    require(got == 0x45584521, f"ModExeValue() returned {got:#x}")
    return f"the field's new function got SystemGetHeapStart() = {heap:#x} and ModExeValue()"


def overlay_to_overlay(build):
    for stage in ("title_menu", "field_menu"):
        got = build.word(stage, "menu", "g_ModMenuFromField")
        require(got == 0x464C4421, f"ModFieldValue() returned {got:#x} to the menu at {stage}")
    return "the menu got ModFieldValue() from the field overlay"


def bss_struct(build):
    size = next(s for n, _, s, _, _ in build.elf(EXE).symbols if n == "g_HeapDelayedFreeBlocksHead")
    require(size == 48, f"g_HeapDelayedFreeBlocksHead is {size} bytes, not 48")
    head = build.value(EXE, "g_HeapDelayedFreeBlocksHead")
    inside = [n for n, v in build.elf(EXE).values().items() if head < v < head + size]
    require(not inside, f"g_HeapDelayedFreeBlocksHead runs into {', '.join(inside)}")
    return "48 bytes, was 12; " + rising(build, EXE, "g_HeapDelayedFreeBlocksHead", offset=12)


# name: (proof, the (binary, run) pairs that must be bigger than in the baseline, the forced
# visit of boot_test.py that the proof needs or None)
HEAP = 0x10000000  # what the counters of the overlays that keep their bss start at
MODS = {
    "exe-code": (exe_code, [(EXE, "TEXT"), (EXE, "BSS")], None),
    "exe-data-bss": (exe_data_bss, [(EXE, "DATA"), (EXE, "BSS")], None),
    "field-code": (field_code, [("field", "TEXT"), ("field", "BSS")], None),
    "battle-code": (battle_code, [("battle", "TEXT"), ("battle", "BSS")], None),
    "menu-code": (menu_code, [("menu", "TEXT"), ("menu", "DATA")], None),
    "exe-string": (exe_string, [(EXE, "RODATA")], None),
    "field-string": (field_string, [("field", "RODATA")], None),
    "exe-function": (exe_function, [(EXE, "TEXT")], None),
    "field-function": (field_function, [("field", "TEXT"), (EXE, "TEXT")], None),
    "overlay-to-overlay": (overlay_to_overlay, [("menu", "TEXT"), ("field", "TEXT")], None),
    "bss-struct": (bss_struct, [(EXE, "BSS")], None),
    "world-map-code": (visit_counter("world_map", "g_ModWorldMapFrames", "world_map"),
                       [("world_map", "TEXT"), ("world_map", "BSS")], "world_map"),
    "battling-code": (visit_counter("battling", "g_ModBattlingFrames", "battling"),
                      [("battling", "TEXT"), ("battling", "BSS")], "battling"),
    "shop-code": (visit_counter("shop_menu", "g_ModShopFrames", "shop", HEAP),
                  [("shop_menu", "TEXT"), ("shop_menu", "DATA")], "shop"),
    "name-entry-code": (visit_counter("name_entry", "g_ModNameEntryFrames", "name_entry", HEAP),
                        [("name_entry", "TEXT"), ("name_entry", "DATA")], "name_entry"),
    "member-change-code": (visit_counter("member_change_menu", "g_ModMemberChangeFrames", "member_change", HEAP),
                           [("member_change_menu", "TEXT"), ("member_change_menu", "DATA")], "member_change"),
    "gear-shop-code": (visit_counter("gear_shop_menu", "g_ModGearShopFrames", "gear_shop", HEAP),
                       [("gear_shop_menu", "TEXT"), ("gear_shop_menu", "DATA")], "gear_shop"),
    "lib-gear-code": (visit_counter("lib_gear", "g_ModLibGearFrames", "gear_shop", HEAP),
                      [("lib_gear", "TEXT"), ("lib_gear", "DATA")], "gear_shop"),
}
VARIANTS = ["baseline", *MODS, "combined", "overflow"]


def patches(variant):
    if variant == "baseline":
        return []
    return list(MODS) if variant == "combined" else [variant]


def files_of(patch):
    text = (HERE / f"{patch}.patch").read_text()
    return [line.split()[1].removeprefix("b/") for line in text.splitlines() if line.startswith("+++ ")]


def copy_tree():
    shutil.rmtree(WORK, ignore_errors=True)
    WORK.mkdir(parents=True)
    # -c clones on APFS; other filesystems copy
    flags = "-ac" if sys.platform == "darwin" else "-a"
    for entry in ROOT.iterdir():
        if entry.name not in SKIP:
            subprocess.run(["cp", flags, str(entry), str(WORK / entry.name)], check=True)


def in_container(command, log):
    """Run a shell command at the top of the scratch copy, where the compilers run.

    Returns its exit status and, if it was run a second time, what the first run ended with."""
    if sys.platform == "linux" and platform.machine() == "x86_64":
        argv = ["timeout", "-k", str(KILL_SECONDS), str(BUILD_SECONDS), "bash", "-c", command]
    else:
        argv = ["docker", "run", "--rm", "--platform=linux/amd64", f"-v{WORK}:/xenogears-decomp", "ethos:latest",
                "bash", "-c", f". /.venv/bin/activate && timeout -k {KILL_SECONDS} {BUILD_SECONDS} bash -c '{command}'"]
    done = subprocess.run(argv, cwd=WORK, capture_output=True, text=True)
    retried = None
    # A tool killed or segfaulting (memory pressure, emulation) or hung until `timeout` ended it
    # (124, or 137 if that took SIGKILL) is not the modification's fault. Once: what happens
    # again is a failure.
    if done.returncode in (124, 137, 139) or done.returncode and re.search(
            r"code=13[79]|Error 13[79]|Segmentation fault", done.stdout + done.stderr):
        retried = f"status {done.returncode}"
        log.with_suffix(".first.log").write_text(done.stdout + done.stderr)
        print(f"build ended with {retried}, see {log.with_suffix('.first.log')}; running it once more", flush=True)
        time.sleep(60)
        done = subprocess.run(argv, cwd=WORK, capture_output=True, text=True)
    log.write_text(done.stdout + done.stderr)
    return done.returncode, retried


class Tree:
    """The scratch copy, and which of its sources are modified."""

    def __init__(self):
        self.modified = []

    def apply(self, names):
        wanted = [f for name in names for f in files_of(name)]
        # headers are not tracked by ninja
        if any(f.startswith("include/") for f in wanted + self.modified):
            for stale in (WORK / "build" / "src").rglob("*.c.[ios]"):
                stale.unlink()
        for path in self.modified:
            shutil.copyfile(ROOT / path, WORK / path)  # a new mtime, so that ninja rebuilds
        self.modified = sorted(set(wanted))
        for name in names:
            done = subprocess.run(["patch", "-p1", "-s", "--no-backup-if-mismatch", "-i", str(HERE / f"{name}.patch")],
                                  cwd=WORK, capture_output=True, text=True)
            require(done.returncode == 0, f"{name}.patch no longer applies: {done.stdout}{done.stderr}")


def build_variant(tree, variant, directory, notes):
    log = directory / "build.log"
    tree.apply(patches(variant))
    code, retried = in_container("python3 tools/scripts/shiftable.py", log)
    if retried:
        notes.append(f"build retried after {retried}")
    out = WORK / "build" / "shift" / "out"
    if variant == "overflow":
        text = log.read_text()
        require(code != 0 and "memory map overflow" in text, f"not refused for overflowing: see {log}")
        require(not out.exists(), "refused, but it left binaries in build/shift/out")
        return next(line.strip() for line in text.splitlines() if "passes its limit" in line)
    require(code == 0, f"build failed with status {code}, see {log}: " + " | ".join(log.read_text().strip().splitlines()[-4:]))
    shutil.copytree(out, directory / "out")
    return ""


def check_layout(build, baseline, grown):
    heap = build.value(EXE, "g_HeapStart")
    require(build.value(EXE, "g_MainBssLastWord") + 4 >= build.value(EXE, "main_BSS_END"),
            "start() does not clear to the end of the bss")
    for overlay in ("field", "battle", "movie"):
        base = next(s["addr"] for s in build.elf(overlay).sections if s["name"] == f".{overlay}")
        require(base == heap, f"{overlay} is linked at {base:#x}, not at g_HeapStart {heap:#x}")
    for binary, run in grown:
        symbol = f"{'main' if binary == EXE else binary}_{run}_SIZE"
        was, now = baseline.value(binary, symbol), build.value(binary, symbol)
        require(now > was, f"{symbol} did not grow: {was:#x} -> {now:#x}")


def write_disc(original, built, image, log):
    for extra in (["-o", str(image)], ["--verify", str(image)]):
        done = subprocess.run([sys.executable, str(ROOT / "tools/scripts/build_disc.py"), str(original),
                               "--built", str(built), *extra], cwd=ROOT, capture_output=True, text=True)
        with log.open("a") as out:
            out.write(done.stdout + done.stderr)
        require(done.returncode == 0, f"build_disc {extra[0]} failed: {done.stderr.strip()}")


def boot(directory, visits):
    log = directory / "boot.log"
    argv = [sys.executable, str(ROOT / "tools/scripts/boot_test.py"), str(directory / "disc1.cue"),
            "--elfs", str(directory / "out"), "--mode", "full" if visits else "field",
            "--keep", str(directory / "boot")]
    for visit in visits:
        argv += ["--visit", visit]
    seconds = BOOT_SECONDS * (1 + len(visits))
    try:
        done = subprocess.run(argv, cwd=ROOT, capture_output=True, text=True, timeout=seconds)
    except subprocess.TimeoutExpired:
        raise Failed(f"boot test still running after {seconds} s") from None
    log.write_text(done.stdout + done.stderr)
    if done.returncode:
        why = next((line for line in log.read_text().splitlines() if line.startswith("FAIL")), "see boot.log")
        raise Failed(why)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--only", action="append", choices=VARIANTS[1:], help="repeatable; default: all")
    ap.add_argument("--no-boot", action="store_true", help="build and write the discs only")
    ap.add_argument("--disc1", help="original disc 1 .bin")
    ap.add_argument("--disc2", help="original disc 2 .bin")
    args = ap.parse_args()
    originals = {}
    for number, given in ((1, args.disc1), (2, args.disc2)):
        found = sorted((ROOT / "disc" / f"disc{number}").rglob("*.bin"))
        if not (given or found):
            sys.exit(f"mod-test: no disc {number} image under disc/disc{number}/: pass --disc{number}")
        originals[number] = Path(given).resolve() if given else found[0]
    variants = ["baseline"] + [v for v in VARIANTS[1:] if not args.only or v in args.only]

    start = time.monotonic()
    BASE.mkdir(parents=True, exist_ok=True)
    if subprocess.run(["make", "-s", "docker"], cwd=ROOT).returncode and sys.platform != "linux":
        sys.exit("mod-test: no build container")
    copy_tree()
    print("building the unmodified tree (records the original layout)", flush=True)
    if in_container("make shiftable-check", BASE / "pristine.log")[0]:
        sys.exit(f"mod-test: the unmodified shiftable build failed, see {BASE / 'pristine.log'}")

    tree, baseline, failures = Tree(), None, 0
    for variant in variants:
        directory = BASE / variant
        shutil.rmtree(directory, ignore_errors=True)
        directory.mkdir()
        build = Build(directory)
        built = booted = proof = "-"
        note, notes = "", []
        began = time.monotonic()
        try:
            built = "FAIL"
            note = build_variant(tree, variant, directory, notes)
            if variant == "overflow":
                built = "refused"
            else:
                grown = [pair for name in patches(variant) for pair in MODS[name][1]]
                if variant == "baseline":
                    baseline = build
                require(baseline, "no baseline build to compare with")
                check_layout(build, baseline, grown)
                write_disc(originals[1], directory / "out", directory / "disc1.bin", directory / "disc.log")
                built = "ok"
                if variant == "combined":
                    write_disc(originals[2], directory / "out", directory / "disc2.bin", directory / "disc.log")
                    note = "disc 2 image written and verified; "
            built += f" {time.monotonic() - began:.0f}s"
            if variant != "overflow" and not args.no_boot:
                booting = time.monotonic()
                booted = "FAIL"
                boot(directory, sorted({MODS[name][2] for name in patches(variant) if MODS[name][2]}))
                booted = f"ok {time.monotonic() - booting:.0f}s"
                proof = "FAIL"
                seen = [MODS[name][0](build) for name in patches(variant)]
                proof = "ok"
                if variant == "combined":
                    note += f"all {len(seen)} proofs"
                elif seen:
                    note = seen[0]
        except Failed as failed:
            failures += 1
            note = str(failed)
        else:
            shutil.rmtree(directory / "boot", ignore_errors=True)  # RAM dumps are kept for failures only
        for image in directory.glob("disc*.bin"):
            image.unlink()
        note = "; ".join([*notes, note]) if notes else note
        print(f"{variant:19s} built {built:11s} booted {booted:8s} proof {proof:4s} {note}", flush=True)
    print(f"mod-test: {len(variants)} variants, {failures} failed, {time.monotonic() - start:.0f} s")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
