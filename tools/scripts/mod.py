#!/usr/bin/env python3
"""Build a mod of mods/ into disc images (`make mod MOD=<name>`).

    tools/scripts/mod.py NAME [--disc1 BIN] [--disc2 BIN]

A mod is a directory of *.patch files, new sources under src/ and, optionally, generate.py
(run as `generate.py --tree DIR --out DIR DISC1 DISC2` to write sources derived from the
discs). All of it goes into a scratch copy of the tree, build/mods/<name>/xenogears-decomp,
never into the sources here. The copy is built unmodified first (`make shiftable-check`,
which records the original layout), then modified with `make shiftable`, and disc1.bin and
disc2.bin (with their .cue) are written under build/mods/<name>/. They hold game data.
"""
import argparse
import shutil
import subprocess
import sys

import modbuild

MODS = modbuild.ROOT / "mods"


def build(name, originals):
    mod = MODS / name
    base = modbuild.ROOT / "build" / "mods" / name
    work = base / "xenogears-decomp"
    shutil.rmtree(base, ignore_errors=True)
    base.mkdir(parents=True)
    if subprocess.run(["make", "-s", "docker"], cwd=modbuild.ROOT).returncode and sys.platform != "linux":
        raise modbuild.Failed("no build container")
    modbuild.copy_tree(work)

    def make(target, log):
        if modbuild.in_container(work, f"make {target}", base / log)[0]:
            tail = " | ".join((base / log).read_text().strip().splitlines()[-4:])
            raise modbuild.Failed(f"`make {target}` failed, see {base / log}: {tail}")

    print(f"{name}: building the unmodified tree (records the original layout)", flush=True)
    make("shiftable-check", "pristine.log")
    if (mod / "generate.py").exists():
        subprocess.run([sys.executable, str(mod / "generate.py"), "--tree", str(work), "--out", str(base / "data"),
                        *map(str, originals)], check=True)
    for patch in sorted(mod.glob("*.patch")):
        modbuild.apply_patch(work, patch)
    shutil.copytree(mod / "src", work / "src", dirs_exist_ok=True)
    print(f"{name}: building the modified tree", flush=True)
    make("shiftable", "build.log")
    shutil.copytree(work / "build" / "shift" / "out", base / "out")
    for number, original in enumerate(originals, 1):
        image = base / f"disc{number}.bin"
        modbuild.write_disc(original, base / "out", image, base / "disc.log")
        print(f"{name}: {image.relative_to(modbuild.ROOT)} written and verified")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("name", choices=sorted(p.name for p in MODS.iterdir() if p.is_dir()))
    parser.add_argument("--disc1", help="original disc 1 .bin")
    parser.add_argument("--disc2", help="original disc 2 .bin")
    args = parser.parse_args()
    originals = [modbuild.original_disc(1, args.disc1), modbuild.original_disc(2, args.disc2)]
    try:
        build(args.name, originals)
    except modbuild.Failed as failed:
        sys.exit(f"mod: {failed}")


if __name__ == "__main__":
    main()
