#!/usr/bin/env python3
"""Boot build/mods/hints/disc1.bin (`make mod MOD=hints`) and check in RAM what the arrow did
(`make mod-boot-test MOD=hints`; disc 2 with `BOOT_DISC=2`).

The game is played from power-on to the first field map, L2 is held by the pad override, and
each stage's dump is compared with the same lookup and bearing done here from the hint table
of the disc. Poked in RAM, so weaker evidence than play: the scenario flag (the second and
third cases) and the move to the next map. RAM dumps, screenshots and logs go to
build/mods/hints/boot/; they are game data.
"""
import argparse
import math
import os
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "scripts"))
import boot_test  # noqa: E402
from elfmini import Elf  # noqa: E402
from psx import field_hints  # noqa: E402

BASE = ROOT / "build" / "mods" / "hints"
BOOT = BASE / "boot"
SECONDS = 330  # boot_test.py stops its emulator at 300
RAM_BASE = 0x80000000
SYMBOLS = """g_ModHintsState g_FieldScriptMemory g_GameSceneMapNum g_FieldMapTransitionGate
    g_FieldSceneLoaded g_FieldWorld g_FieldState""".split()
FIELDS = """map flag step route target targetX targetZ playerX playerZ cameraAngle bearing
    arrowsDrawn hereDrawn row""".split()
# struct offsets (include/field/world.h, state.h, actor.h), read without the mod's help
WORLD_CAMERA_ANGLE, WORLD_ACTORS, STATE_PLAYER_INDEX = 0x10E, 0x290, 0xF8
ACTOR_SIZE, ACTOR_DATA, DATA_POSITION = 0x5C, 0x4C, 0x20
NONE, POINT, HERE = 0, 1, 2


class Table:
    """The disc's hint table, looked up the way field_hints.py lays it out."""

    def __init__(self, data, stage_data=None):
        self.steps, self.goals, self.exits, self.routes = field_hints.unpack(data)
        self.stages, self.stage_routes = field_hints.unpack_stages(stage_data) if stage_data else ([], [])

    def look_up(self, map_num, flag, variable=None):
        """(step, route, target, (x, z)). variable(byte address) reads a script variable;
        without it the step's stages are left out."""
        step = next((i for i, s in enumerate(self.steps) if s[0] <= flag < s[1]), -1)
        stage = None
        for number, (of, address, constant, test, taken, var_map, *_) in enumerate(self.stages):
            if variable is None or of != step:
                continue
            if var_map not in (field_hints.ANY_MAP, map_num) or \
                    not field_hints.passes(variable(address), constant, test, taken):
                break
            stage = number
        route = field_hints.ROUTE_NONE
        if step >= 0 and map_num < len(self.routes[0]) - 1:
            route = (self.routes[step] if stage is None else self.stage_routes[stage])[map_num]
        at, target = None, NONE
        if route == field_hints.ROUTE_HERE:
            _, _, first, count = self.steps[step]
            goals = self.goals[first:first + count] if stage is None else [self.stages[stage][6:]]
            for goal in goals:
                if goal[0] == map_num:
                    at, target = goal[1:3], HERE
        elif route != field_hints.ROUTE_NONE:
            at = self.exits[route][2:4]
        if at and at[0] != field_hints.NO_COORD:
            return step, route, POINT, at
        return step, route, target, (0, 0)

    def plan(self):
        """What boot.lua needs: by map, a later flag value with a place to point at and one
        whose goal is the map but has no place; by exit, where it leads."""
        other, here = {}, {}
        for map_num in range(len(self.routes[0]) - 1):
            # from the last step back: far from the value the game starts with
            for flag in (s[0] for s in reversed(self.steps)):
                target = self.look_up(map_num, flag)[2]
                if target == POINT:
                    other.setdefault(map_num, flag)
                elif target == HERE:
                    here.setdefault(map_num, flag)
        return other, here, {number: e[1] for number, e in enumerate(self.exits)}


def lua_table(mapping):
    return "{" + ", ".join(f"[{k}] = {v}" for k, v in mapping.items()) + "}"


class Failed(Exception):
    pass


def require(condition, what):
    if not condition:
        raise Failed(what)


class Dump:
    def __init__(self, stage, symbols):
        path = BOOT / "field" / f"{stage}.ram"
        require(path.exists(), f"the {stage} stage was not reached")
        self.stage, self.ram, self.symbols = stage, path.read_bytes(), symbols

    def read(self, layout, address):
        return struct.unpack_from("<" + layout, self.ram, address - RAM_BASE)

    def state(self):
        values = self.read(f"{len(FIELDS)}i", self.symbols["g_ModHintsState"])
        return dict(zip(FIELDS, values))

    def variable(self, address):
        return self.read("H", self.symbols["g_FieldScriptMemory"] + address)[0]

    def map_and_flag(self):
        return (self.read("I", self.symbols["g_GameSceneMapNum"])[0] & 0xFFF,
                self.read("H", self.symbols["g_FieldScriptMemory"])[0])

    def player(self):
        """(x, z) of the player actor, from the field's own structures."""
        index = self.read("i", self.symbols["g_FieldState"] + STATE_PLAYER_INDEX)[0]
        actors = self.read("I", self.symbols["g_FieldWorld"] + WORLD_ACTORS)[0]
        data = self.read("I", actors + index * ACTOR_SIZE + ACTOR_DATA)[0]
        x, _, z = self.read("3i", data + DATA_POSITION)
        return x >> 16, z >> 16

    def camera_angle(self):
        return self.read("h", self.symbols["g_FieldWorld"] + WORLD_CAMERA_ANGLE)[0] & 0xFFFF


def check_lookup(table, dump):
    """The mod's state in a stage against the same lookup made here; returns a line."""
    state = dump.state()
    map_num, flag = dump.map_and_flag()
    require((state["map"], state["flag"]) == (map_num, flag),
            f"{dump.stage}: looked up for map {state['map']} flag {state['flag']}, the game is at {map_num}, {flag}")
    step, route, target, at = table.look_up(map_num, flag, dump.variable)
    got = state["step"], state["route"], state["target"], (state["targetX"], state["targetZ"])
    require(got == (step, route, target, at), f"{dump.stage}: (step, route, target, at) is {got}, not "
                                              f"{(step, route, target, at)}")
    line = f"{dump.stage}: map {map_num} flag {flag} -> step {step}, route {route:#x}"
    if target != POINT:
        return line + (", goal here without a place" if target == HERE else ", nothing to point at")
    x, z = dump.player()
    require((state["playerX"], state["playerZ"]) == (x, z),
            f"{dump.stage}: the mod has the player at {state['playerX']},{state['playerZ']}, the actor is at {x},{z}")
    want = round(-math.atan2(at[1] - z, at[0] - x) / (2 * math.pi) * 4096) % 4096
    off = (state["bearing"] - want + 2048) % 4096 - 2048
    require(abs(off) <= 4, f"{dump.stage}: bearing {state['bearing']}, computed here {want}")
    camera = dump.camera_angle()
    require(state["cameraAngle"] == camera, f"{dump.stage}: camera angle {state['cameraAngle']}, is {camera}")
    return (f"{line}, target {at[0]},{at[1]} from {x},{z}: bearing {state['bearing']} "
            f"(computed here {want}), camera {camera}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--disc", type=int, choices=(1, 2), default=1)
    number = parser.parse_args().disc
    image, elfs = BASE / f"disc{number}.cue", BASE / "out"
    require(image.exists(), f"no build/mods/hints/disc{number}.cue: run `make mod MOD=hints`")
    table = Table((BASE / "data" / f"hints_disc{number}.bin").read_bytes(),
                  (BASE / "data" / f"hints_disc{number}_stages.bin").read_bytes())
    symbols = boot_test.Binaries(elfs, elfs).symbols(SYMBOLS + boot_test.SYMBOLS)
    other, here, dest = table.plan()
    BOOT.mkdir(exist_ok=True)
    config = BOOT / "mod.lua"
    config.write_text(f"return {{syms = {boot_test.lua_value(symbols)}, other = {lua_table(other)}, "
                      f"here = {lua_table(here)}, dest = {lua_table(dest)}}}\n")
    done = subprocess.run([sys.executable, str(ROOT / "tools/scripts/boot_test.py"), str(image), "--elfs", str(elfs),
                           "--mode", "field", "--after", str(ROOT / "mods/hints/boot.lua"), "--keep", str(BOOT)],
                          env=dict(os.environ, XG_MOD_CONFIG=str(config)), stdin=subprocess.DEVNULL,
                          capture_output=True, text=True, timeout=SECONDS)
    (BOOT / "boot.log").write_text(done.stdout + done.stderr)
    print(done.stdout + done.stderr, end="")
    require(done.returncode == 0, f"the boot test failed, see {BOOT / 'boot.log'}")

    def dump(stage):
        return Dump(stage, symbols)

    def drawn(stage):
        state = dump(stage).state()
        return state["arrowsDrawn"], state["hereDrawn"]

    require(drawn("mod_idle") == (0, 0), f"drawn without L2: {drawn('mod_idle')}")
    print("mod_idle: nothing drawn without L2")
    stages = ["mod_first", "mod_flag"] + (["mod_here"] if (BOOT / "field/mod_here.ram").exists() else [])
    previous = (0, 0)
    for stage in stages:
        print(check_lookup(table, dump(stage)))
        now, target = drawn(stage), dump(stage).state()["target"]
        grew = tuple(a > b for a, b in zip(now, previous))
        require(grew == (target == POINT, target == HERE), f"{stage}: counters {previous} -> {now}, target {target}")
        print(f"{stage}: {now[0]} arrows, {now[1]} 'here' marks submitted so far")
        previous = now
    require(dump("mod_flag").state()["target"] == POINT, "no arrow under the second flag value")
    released, both = drawn("mod_released"), drawn("mod_both")
    require(released == both, f"drawn with L2 and R2 held: {released} -> {both}")
    print(f"mod_released, mod_both: counters still {both} with no button and with L2+R2")

    last = "mod_next_map_flag" if (BOOT / "field/mod_next_map_flag.ram").exists() else "mod_next_map"
    for stage in dict.fromkeys(["mod_next_map", last]):
        print(check_lookup(table, dump(stage)))
    require(dump(last).map_and_flag()[0] != dump("mod_first").map_and_flag()[0], "the map did not change")
    require(drawn(last)[0] > both[0], "no arrow in the next map")
    print(f"{last}: {drawn(last)[0]} arrows submitted so far")
    print("MOD OK")


if __name__ == "__main__":
    try:
        main()
    except (Failed, subprocess.TimeoutExpired) as failed:
        sys.exit(f"mods/hints: {failed}")
