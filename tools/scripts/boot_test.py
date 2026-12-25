#!/usr/bin/env python3
"""Boot a disc image in PCSX-Redux, play into the game and check what it has loaded.

    tools/scripts/boot_test.py <image.cue|image.bin>                 # compare with build/out
    tools/scripts/boot_test.py <image> --binaries disc               # compare with the originals
    tools/scripts/boot_test.py <image> --elfs build/shift/out       # a relinked build
    tools/scripts/boot_test.py <image> --mode full --keep build/boot-test

The emulator runs headless with its built-in OpenBIOS (no Sony BIOS file is needed), with fresh
memory cards, and boot_test.lua drives the pad according to the game's own variables. At each
stage main RAM is dumped and the binaries the game should have loaded by then are looked for
at their load addresses. Only the leading, read-only part of each is compared (.rodata and
.text, up to <bin>_TEXT_END), because data and bss change while the game runs. The executable
carries the file table and header of its own disc, which build_disc.py takes from the original,
so those bytes are expected as the image under test has them; either disc can be booted.

--mode quick (the default)
    No input. After --frames vertical blanks: the executable, `movie` and `movie_player`.
--mode field
    From power-on as a player would, with no memory card save: the opening movie, the title
    screen and its menu, New Game, the narration, the scripted gear battle, Fei's room, and
    the field's main menu opened and closed again.
Disc 2 starts no game, so its `field` route is weaker: the same to the title screen, then the
field is FORCED to change to a map of that disc, and its main menu opened and closed there.
--mode full
    `field`, then one run per entry of --visit for the binaries the opening does not load.
    These are FORCED and weaker evidence: in Fei's room the field's "change game state"
    variables are written as its script opcode would write them. That reaches either the
    kernel menu the retail executable still has, whose choices are then made with the pad
    (for the shop and naming menus g_MenuDebugEnabled is also set back to 1), or a battle
    with the retail encounter picker, which is fought to its results screen. They show that
    a binary loads and runs from there, with the game state of that point, not that the game
    reaches it.

A run also fails on a CPU exception, on the game's error screen, on a stage not being reached
in its number of frames, and on the emulator reporting a bad access. For an exception the
faulting instruction, its address and the words in RAM holding that address are named from the
ELF symbols.

The emulator is $PCSX_REDUX, or ~/Applications/PCSX-Redux.app. Symbols and load addresses come
from the <bin>.elf files of --elfs (a shiftable build, whose overlays move with the
executable's bss), which is then also the default --binaries; without it they come from
build/out. Exit status is 0 when every stage is reached with what it expects.

`make boot-test` boots the unshifted shiftable build from a disc image written by
build_disc.py; `BOOT=field` or `BOOT=full` selects the mode, and
`PAD=slus_006.64=0x1000` puts 0x1000 bytes of padding in front of the executable's code,
which moves everything behind it.
"""
import argparse
import bisect
import os
import re
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from elfmini import SHF_ALLOC, Elf

ROOT = Path(__file__).resolve().parents[1].parent
DEFAULT_EMULATOR = Path.home() / "Applications/PCSX-Redux.app/Contents/MacOS/PCSX-Redux"
RAM_BASE = 0x80000000
RAM_SIZE = 0x200000
EXE_HEADER = 0x800
EXE = "slus_006.64"
THRESHOLD = 0.99
# wall time for a run of the field or a forced visit, which take well under a minute
TIMEOUT_SECONDS = 300
# What each stage of boot_test.lua's routes must find in RAM besides the executable.
EXPECTED = {
    "field": ["field"],
    "boot": ["movie", "movie_player"],
    "movie": ["movie", "movie_player"],
    "title": ["field"],
    "title_menu": ["field", "menu"],
    "new_game": ["field"],
    "battle": ["battle", "battle_event"],
    "after_battle": ["battle_effect_3"],
    "forced_field": ["field"],
    "field_menu": ["field", "menu"],
    "menu_closed": ["field"],
    "kernel_menu": [],
    "member_change": ["member_change_menu"],
    "name_entry": ["name_entry"],
    "shop": ["shop_menu"],
    "gear_shop": ["gear_shop_menu", "lib_gear"],
    "world_map": ["world_map"],
    "battling": ["battling"],
    "battle_select": ["battle", "battle_select"],
    "battle_start": ["battle", "battle_start"],
    "battle_end": ["battle", "battle_end"],
}
VISITS = ["member_change", "name_entry", "shop", "gear_shop", "world_map", "battling", "battle"]
SYMBOLS = """g_CurGameState g_GameState g_GameSceneMapNum g_MenuOverlayIndex g_MenuDebugEnabled
    g_KernelMenuIsRunning g_KernelMenuCurChoice g_FieldSceneLoaded g_FieldPlayerInputEnabled
    g_FieldRequestCode g_FieldGameStateChangeRequest g_FieldNextGameState g_FieldScriptMemory
    g_FieldMapTransitionGate GameHandleError""".split()
EMULATOR_COMPLAINTS = re.compile(r"^.*(Unaligned address|Attempted unaligned|Unknown instruction).*$", re.M)
LOADS_AND_STORES = {0x20: "lb", 0x21: "lh", 0x22: "lwl", 0x23: "lw", 0x24: "lbu", 0x25: "lhu", 0x26: "lwr",
                    0x28: "sb", 0x29: "sh", 0x2A: "swl", 0x2B: "sw", 0x2E: "swr", 0x32: "lwc2", 0x3A: "swc2"}
REGISTERS = ("zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 "
             "k0 k1 gp sp s8 ra").split()


def open_disc(image):
    """The build_disc.Disc of an image, named by its .bin or .cue."""
    import build_disc  # reads discs; boot_test's other users do without its modules

    if image.suffix.lower() == ".cue":
        image = image.parent / re.search(r'^FILE "(.*)"', image.read_text(), re.M)[1]
    return build_disc.Disc(str(image))


def with_disc_table(executable, image):
    """`executable` with the file table and header that the one on `image` carries: the only
    bytes of it that differ between the discs."""
    import build_disc

    disc = open_disc(image)
    theirs = disc.image.data(disc.exe_lba, build_disc.sectors(disc.exe_size))
    disc.image.close()
    out = bytearray(executable)
    for start, size in ((build_disc.BUILTIN_TABLE, build_disc.TABLE_SECTORS * build_disc.DATA),
                        (build_disc.BUILTIN_HEADER, build_disc.BUILTIN_HEADER_SIZE)):
        out[start:start + size] = theirs[start:start + size]
    return bytes(out)


class Binaries:
    """The 25 built binaries: their bytes, load addresses, read-only lengths and symbols."""

    def __init__(self, elfs, directory, image=None):
        self.elfs = {}
        self.load = {}
        self.readonly = {}
        for line in (ROOT / "config/checksum.sha").read_text().split("\n"):
            if not line.strip():
                continue
            name = Path(line.split()[1]).name.removesuffix(".bin").lower()
            path = elfs / f"{name}.elf"
            if not path.exists():
                sys.exit(f"no {path}; build first")
            elf = Elf(path)
            section = ".main" if name == EXE else f".{name}"
            address = next(s["addr"] for s in elf.sections if s["name"] == section)
            text_end = elf.values()["main_TEXT_END" if name == EXE else f"{name}_TEXT_END"]
            self.elfs[name] = elf
            self.load[name] = address
            self.readonly[name] = self._read(directory, name, image)[:text_end - address]

    @staticmethod
    def _read(directory, name, image):
        if name == EXE:
            for candidate in ("slus_006.64", "SLUS_006.64"):
                p = directory / candidate
                if p.exists():
                    data = p.read_bytes()
                    return (with_disc_table(data, image) if image else data)[EXE_HEADER:]
            sys.exit(f"no executable in {directory}")
        return (directory / f"{name}.bin").read_bytes()

    def match(self, ram, name):
        want = self.readonly[name]
        at = self.load[name] - RAM_BASE
        if at < 0 or at + len(want) > len(ram):
            return 0.0  # the debug overlays sit above retail's 2 MB
        got = ram[at:at + len(want)]
        if got == want:
            return 1.0
        return sum(a == b for a, b in zip(want, got)) / len(want)

    def present(self, ram):
        return [name for name in self.elfs if self.match(ram, name) >= THRESHOLD]

    def symbols(self, names=SYMBOLS):
        """The addresses boot_test.lua reads, and where GameHandleError ends."""
        values = {}
        for binary in ("movie", "field", EXE):
            values.update(self.elfs[binary].values())
        missing = [n for n in names if n not in values]
        if missing:
            sys.exit(f"symbols not in the ELFs: {' '.join(missing)}")
        out = {n: values[n] for n in names}
        out["GameHandleErrorEnd"] = min(v for v in self.elfs[EXE].values().values() if v > out["GameHandleError"])
        return out

    def code(self):
        """For boot_test.lua to see a binary arrive: where its code starts, and what with."""
        out = {}
        for name, elf in self.elfs.items():
            if name == EXE:
                continue
            start = elf.values()[f"{name}_TEXT_START"]
            at = start - self.load[name]
            out[name] = [start, self.readonly[name][at:at + 64].hex()]
        return out

    def name_of(self, address, loaded):
        """`binary:symbol+offset` for an address, among the binaries in RAM."""
        best = None
        for binary in [EXE] + [b for b in loaded if b != EXE]:
            elf = self.elfs[binary]
            end = max(s["addr"] + s["size"] for s in elf.sections if s["flags"] & SHF_ALLOC)
            if not self.load[binary] <= address < end:
                continue
            table = sorted((v, n) for n, v in elf.values().items()
                           if not n.startswith((".", "L8", "jtbl")) and not n.endswith(("_START", "_END", "_VRAM")))
            i = bisect.bisect_right(table, (address, "\x7f")) - 1
            if i >= 0 and (best is None or address - table[i][0] < best[0]):
                offset = address - table[i][0]
                best = (offset, f"{binary}:{table[i][1]}" + (f"+0x{offset:X}" if offset else ""))
        return best[1] if best else "?"

    def describe_fault(self, ram, fields, registers):
        loaded = self.present(ram)
        epc, bad, pc = (int(fields[k], 16) for k in ("epc", "bad", "pc"))
        cause = int(fields["cause"])
        yield f"loaded: {' '.join(loaded)}"
        if cause < 0:
            yield f"the game's error screen, at {self.name_of(pc, loaded)}"
            return
        yield f"exception {cause} at 0x{epc:08X} = {self.name_of(epc, loaded)}"
        yield f"ra 0x{registers[31]:08X} = {self.name_of(registers[31], loaded)}"
        if 0 <= epc - RAM_BASE < len(ram) - 4 and not epc & 3:
            word = struct.unpack_from("<I", ram, epc - RAM_BASE)[0]
            op, rs, rt = word >> 26, word >> 21 & 31, word >> 16 & 31
            if op in LOADS_AND_STORES:
                offset = (word & 0x7FFF) - (word & 0x8000)
                yield (f"instruction {LOADS_AND_STORES[op]} {REGISTERS[rt]}, {offset}({REGISTERS[rs]}) with "
                       f"{REGISTERS[rs]} = 0x{registers[rs]:08X}")
            else:
                yield f"instruction word 0x{word:08X}"
        if cause in (4, 5, 6, 7):
            yield f"bad address 0x{bad:08X} = {self.name_of(bad, loaded)}"
        wanted = {bad} if cause in (4, 5, 6, 7) else {epc}
        wanted |= {r for r in registers[1:26] if abs(r - bad) < 0x40 and r >= 0x1000}
        holders = []
        for at in range(0x10000, len(ram) - 0x2000, 4):
            if struct.unpack_from("<I", ram, at)[0] in wanted:
                holders.append(f"0x{RAM_BASE + at:08X} ({self.name_of(RAM_BASE + at, loaded)})")
        yield f"words in RAM holding that address: {', '.join(holders[:12]) or 'none'}"


def write_png(path, width, height, rgb):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    rows = b"".join(b"\0" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def convert_screenshots(directory):
    for shot in directory.glob("*.shot"):
        stage, width, height, bpp = shot.stem.rsplit("_", 3)
        width, height, data = int(width), int(height), shot.read_bytes()
        if int(bpp) == 0:  # 15 bits, red in the low ones
            rgb = bytearray()
            for (v,) in struct.iter_unpack("<H", data[:width * height * 2]):
                rgb += bytes(((v & 31) << 3, (v >> 5 & 31) << 3, (v >> 10 & 31) << 3))
        else:
            rgb = data[:width * height * 3]
        write_png(directory / f"{stage}.png", width, height, bytes(rgb))
        shot.unlink()


def lua_value(value):
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, int):
        return str(value)
    if isinstance(value, list):
        return "{" + ", ".join(lua_value(v) for v in value) + "}"
    if isinstance(value, dict):
        return "{" + ", ".join(f"{k} = {lua_value(v)}" for k, v in value.items()) + "}"
    return f"[==[{value}]==]"


def run(emulator, image, binaries, out, route, frames, visit="", shots=False, after=""):
    """One boot of the emulator along one route. Returns True if every stage passed."""
    out.mkdir(parents=True, exist_ok=True)
    for stale in [*out.glob("*.ram"), *out.glob("*.png"), *out.glob("*.shot")]:
        stale.unlink()
    disc = open_disc(image)
    disc.image.close()
    config = {"syms": binaries.symbols(), "out": str(out), "route": route, "visit": visit, "disc": disc.number,
              "frames": frames, "shots": shots, "code": binaries.code(), "after": after}
    with tempfile.TemporaryDirectory() as tmp:
        config_path = Path(tmp) / "config.lua"
        config_path.write_text("return " + lua_value(config) + "\n")
        env = dict(os.environ, XG_BOOT_CONFIG=str(config_path))
        # a hung emulator stops raising frames, so only wall time can end the run
        deadline = frames / 50 + 120 if route == "quick" else TIMEOUT_SECONDS
        timed_out = False
        start = time.monotonic()
        try:
            done = subprocess.run(
                [str(emulator), "-no-ui", "-safe", "-noupdate", "-fastboot", "-run",
                 "-memcard1", str(Path(tmp) / "card1.mcd"), "-memcard2", str(Path(tmp) / "card2.mcd"),
                 "-iso", str(image), "-dofile", str(Path(__file__).resolve().with_suffix(".lua"))],
                cwd=tmp, env=env, timeout=deadline,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            output = done.stdout
        except subprocess.TimeoutExpired as expired:  # run() has killed the emulator
            timed_out = True
            output = expired.stdout or b""
    seconds = time.monotonic() - start
    output = output.decode(errors="replace")
    (out / "emulator.log").write_text(output)
    if shots:
        convert_screenshots(out)

    ok = True
    finished = False
    # a visit's run repeats the whole of the field route first; only its failures are news
    quiet = route == "visit"
    fault, registers = None, []
    for line in output.split("\n"):
        if not line.startswith("XG "):
            continue
        kind, _, rest = line[3:].partition(" ")
        fields = dict(f.split("=", 1) for f in rest.split() if "=" in f)
        if kind == "STAGE":
            stage = rest.split()[0]
            ram = (out / f"{stage}.ram").read_bytes()
            # a stage of an --after script is in the field, where the route ends
            wanted = [EXE] + EXPECTED["field" if stage.startswith("mod_") else stage.removesuffix("_later")]
            scores = {name: binaries.match(ram, name) for name in wanted}
            good = all(s >= THRESHOLD for s in scores.values())
            ok &= good
            others = [n for n in binaries.present(ram) if n not in wanted]
            if not (quiet and good):
                print(f"{'ok  ' if good else 'FAIL'} {stage:16s} frame {fields['frame']:>6s} map {fields['map']:>3s}  "
                      + "  ".join(f"{n} {s:.2%}" for n, s in scores.items())
                      + (f"  (also in RAM: {' '.join(others)})" if others else ""))
        elif kind == "FORCED":
            quiet = False
            print(f"     forced: {rest.split(' ', 1)[1]}")
        elif kind == "FAIL":
            ok = False
            print(f"FAIL {rest}")
        elif kind == "FAULT":
            ok = False
            fault = fields
            print(f"FAIL CPU fault: {rest}")
        elif kind == "REGS":
            registers = [int(w, 16) for w in rest.split()]
        elif kind == "DONE":
            finished = True
    if fault:
        for text in binaries.describe_fault((out / "fault.ram").read_bytes(), fault, registers):
            print(f"     {text}")
    complaints = [m.group(0) for m in EMULATOR_COMPLAINTS.finditer(output)]
    if complaints:
        ok = False
        print(f"FAIL the emulator reported {len(complaints)} bad accesses, the first: {complaints[0]}")
    if timed_out:
        ok = False
        print(f"FAIL not reached: timed out after {deadline:.0f} s (the emulator stopped or hung)")
        sys.stdout.write(output[-2000:])
    elif not finished and ok:
        ok = False
        sys.stdout.write(output[-2000:])
        print("FAIL the emulator quit before the route was done")
    print(f"     {seconds:.0f} s")
    return ok


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("image")
    ap.add_argument("--binaries", help="directory of the binaries to expect in RAM (default: --elfs, else build/out)")
    ap.add_argument("--elfs", help="directory of linked ELFs to take symbols and load addresses from (default: build/out)")
    ap.add_argument("--mode", choices=["quick", "field", "full"], default="quick")
    ap.add_argument("--visit", action="append", choices=VISITS,
                    help="with --mode full, the forced visits to make (default: all); repeatable")
    ap.add_argument("--frames", type=int, default=1800, help="how long --mode quick runs")
    ap.add_argument("--after", help="a Lua file to run at the end of the --mode field route (mods/*/boot.lua); "
                                    "its stages are named mod_*")
    ap.add_argument("--keep", help="write RAM dumps, screenshots and emulator logs under this directory")
    args = ap.parse_args()

    emulator = Path(os.environ.get("PCSX_REDUX", DEFAULT_EMULATOR))
    if not emulator.exists():
        sys.exit(f"PCSX-Redux not found at {emulator}; set PCSX_REDUX")
    elfs = ROOT / (args.elfs or "build/out")
    image = Path(args.image).resolve()
    binaries = Binaries(elfs, ROOT / (args.binaries or args.elfs or "build/out"), image)
    after = str(Path(args.after).resolve()) if args.after else ""
    if after and args.mode != "field":
        sys.exit("--after goes with --mode field")

    with tempfile.TemporaryDirectory() as tmp:
        base = Path(args.keep).resolve() if args.keep else Path(tmp)
        shots = bool(args.keep)
        if args.mode == "quick":
            ok = run(emulator, image, binaries, base / "quick", "quick", args.frames, shots=shots)
        else:
            disc = open_disc(image)
            disc.image.close()
            print("--- from power-on, by the pad alone" if disc.number == 1 else
                  "--- disc 2: from power-on to the title by the pad, then a forced map change")
            ok = run(emulator, image, binaries, base / "field", "field", args.frames, shots=shots, after=after)
            if args.mode == "full":
                for name in args.visit or VISITS:
                    print(f"--- forced visit: {name}")
                    ok &= run(emulator, image, binaries, base / name, "visit", args.frames, name, shots)
    print("BOOT OK" if ok else "BOOT FAILED")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
