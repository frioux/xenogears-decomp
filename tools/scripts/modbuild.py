"""Building a modified game: a scratch copy of the tree, the compilers in their container, and
a disc image of what came out. Shared by tools/scripts/mod.py (mods/) and tools/modtest."""
import platform
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# A build takes a minute or two, several times that on a loaded machine. One that reaches this
# has hung, as a step now and then does under Rosetta, and is run once more. The hang seen was
# shiftable.py's threads deadlocked in futexes while linking, with every signal blocked: only
# SIGKILL ends that, so `timeout` sends it KILL_SECONDS after its SIGTERM.
BUILD_SECONDS = 900
KILL_SECONDS = 10
# not part of the copy: generated, or (.git) not needed to build
SKIP = {"build", "expected", "asm", "linker", ".git", "shift_layout.tsv"}


class Failed(Exception):
    pass


def original_disc(number, given=None):
    """The original image of disc `number`: `given`, else the first .bin under disc/disc<number>/."""
    if given:
        return Path(given).resolve()
    found = sorted((ROOT / "disc" / f"disc{number}").rglob("*.bin"))
    if not found:
        sys.exit(f"no disc {number} image under disc/disc{number}/: pass --disc{number}")
    return found[0]


def copy_tree(work):
    """A fresh copy of the tree at `work`, which must be named xenogears-decomp: the build
    locates the project by that name."""
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    # -c clones on APFS; other filesystems copy
    flags = "-ac" if sys.platform == "darwin" else "-a"
    for entry in ROOT.iterdir():
        if entry.name not in SKIP:
            subprocess.run(["cp", flags, str(entry), str(work / entry.name)], check=True)


def apply_patch(work, patch):
    done = subprocess.run(["patch", "-p1", "-s", "--no-backup-if-mismatch", "-i", str(patch)],
                          cwd=work, capture_output=True, text=True)
    if done.returncode:
        raise Failed(f"{patch.name} no longer applies: {done.stdout}{done.stderr}")


def in_container(work, command, log):
    """Run a shell command at the top of the scratch copy, where the compilers run.

    Returns its exit status and, if it was run a second time, what the first run ended with."""
    if sys.platform == "linux" and platform.machine() == "x86_64":
        argv = ["timeout", "-k", str(KILL_SECONDS), str(BUILD_SECONDS), "bash", "-c", command]
    else:
        argv = ["docker", "run", "--rm", "--platform=linux/amd64", f"-v{work}:/xenogears-decomp", "ethos:latest",
                "bash", "-c", f". /.venv/bin/activate && timeout -k {KILL_SECONDS} {BUILD_SECONDS} bash -c '{command}'"]
    done = subprocess.run(argv, cwd=work, capture_output=True, text=True)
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
        done = subprocess.run(argv, cwd=work, capture_output=True, text=True)
    log.write_text(done.stdout + done.stderr)
    return done.returncode, retried


def write_disc(original, built, image, log):
    """Write `image`, `original` with the binaries of `built` in it, and verify it."""
    for extra in (["-o", str(image)], ["--verify", str(image)]):
        done = subprocess.run([sys.executable, str(ROOT / "tools/scripts/build_disc.py"), str(original),
                               "--built", str(built), *extra], cwd=ROOT, capture_output=True, text=True)
        with log.open("a") as out:
            out.write(done.stdout + done.stderr)
        if done.returncode:
            raise Failed(f"build_disc {extra[0]} failed: {done.stderr.strip()}")
