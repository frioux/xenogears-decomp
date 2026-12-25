"""Where the story goes next: for every value of the scenario flag, what the player has
to do to raise it, where that is, and which way to leave each map to get there
(tools/scripts/field_scripts.py hints).

The trigger of a script instruction is traced back through the routines that hold it,
with these handlers as the authority (all under src/field):

- routine 0 runs once when the map loads and routine 1 every frame an actor has no
  other script (FieldCreateActorSprites, FieldScriptRunActorRoutines:
  scripts/virtual_machine.c); routine 2 is started by circle next to the actor and 3 by
  contact with it (FieldActorCheckActorContacts, main/misc8.c); actor 0's routines 2
  and 3 also run on the way back from a menu or battle (FieldScriptRunFirstActorRoutine)
- 07/08/09 start a routine of another actor (FieldScriptVMHandlerStartActorScript*,
  main/misc6.c); 05/06 call and 0D returns (scripts/virtual_machine.c)
- 0A/CC call if, and C9/CB fall through if, the player is inside a trigger zone
  (FieldScriptHandleTriggerZone*, FieldScriptCheckTriggerZone*, main/misc11.c)
- 89 tests the distance between two actors (FieldScriptCheckActorDistance, misc11.c);
  31/32 test buttons (main/input_script_handlers.c); 2D reads an actor's position
  (FieldScriptVMHandlerGetActorPosition, main/misc12.c); script variables 1E/20 hold the
  player's (FieldScriptUpdateMemoryEachFrame)
- 02 and FB compare variables, 84/85/86 the scenario flag
- a variable test asks nothing of the player if the script passes it by itself: a wait
  loop on a counter or on another actor's signal, or a first run that sets what the next
  run tests
- a site the run that wrote the previous value leads to by itself (the routines it starts,
  the maps it leaves for with their entry arguments) is where that step goes, whatever else
  in the game could reach it
- an actor starts at its record in the scene file (FieldLoad, main/misc3.c); 19, 1B, 1D
  and FE1C move it (main/misc6.c, misc7.c); 46 offsets the point it is talked to at from
  its facing (FieldScriptVMHandlerSetActorPositionOffsetFromRotation, main/misc11.c);
  16 makes it a party member's; 27/29 disable one
- variable 2 holds the argument the map was entered with (main/game.h nextMapFlags), the
  operand after the destination of the instruction that left for it

What it writes holds game data and belongs under build/.
"""

import collections
import heapq
import math
import statistics
import struct
import zlib

from psx import field, field_analysis
from psx.field_analysis import operand

PLAYER = 0xFF  # FIELD_SCRIPT_ACTOR_PARTY_0
PARTY_ACTORS = {0xFF: 0, 0xFE: 1, 0xFD: 2}
SELF = 0xFB
ZONE_CALLS = (0x0A, 0xCC)
ZONE_CHECKS = (0xC9, 0xCB)
CALLS = (0x05, 0x06)
RETURN = 0x0D
PLACES = {0x19: (1, 3), 0x1B: (1, 3), 0x1D: (1, 3), 0xFE1C: (1, 3)}
PARTY_MODEL = 0x16
OFFSET_FROM_FACING = 0x46
# instructions that give an actor something to show
MODELS = frozenset((0x0B, 0x16, 0x5C, 0xBC, 0xFE15, 0xFE21))
ENTRY_VAR = 2
ENTRY_CAVEAT = 'needs a particular entry argument'
DISABLES = (0x27, 0x29)
ENABLE = 0x28
GET_POSITION = 0x2D
PLAYER_X, PLAYER_Z = 0x1E, 0x20
# variables the engine writes (include/field/script_vm.h): testing one asks nothing of the player
ENGINE_VARS = frozenset((2, 4, 6, 8, 0xA, 0xC, 0xE, 0x10, 0x12, 0x14, 0x1E, 0x20, 0x22, 0x24,
                         0x3C, 0x3E, 0x40, 0x42, 0x44, 0x46, 0x50))
SAVED_BYTES = 0x400  # FIELD_SCRIPT_MEMORY_SAVED_COUNT words; above, a variable is zero on entry
MAX_DEPTH = 8
MAX_STATES = 4000
SCENARIO_ADDRESS = 2 * field_analysis.SCENARIO_VAR
MAX_WRITERS = 16  # a variable set in more places than this is not chased
SLACK = 16  # world units either side of a coordinate tested for equality
PAST = 64  # world units past a line the player has to cross, where the arrow points

TALK, TOUCH, ZONE, AUTO, UNRESOLVED = 'talk', 'touch', 'zone', 'automatic', 'unresolved'
CLASSES = (TALK, TOUCH, ZONE, AUTO, UNRESOLVED)
# the compact table's codes
KINDS = {TALK: 0, TOUCH: 1, ZONE: 2, AUTO: 3, UNRESOLVED: 4}
NO_COORD = -0x8000
WORLD = 'world'


def interval(tests):
    """[lo, hi] a coordinate lies in when it passes every (test, constant, taken); None where
    a side is open. Equality is taken as a little either side."""
    lo = hi = None
    for test, constant, taken in tests:
        if not taken:
            test = {0: 1, 1: 0, 2: 5, 5: 2, 3: 4, 4: 3}[test]
        low = {0: constant - SLACK, 2: constant + 1, 4: constant}.get(test)
        high = {0: constant + SLACK, 3: constant - 1, 5: constant}.get(test)
        if low is not None:
            lo = low if lo is None else max(lo, low)
        if high is not None:
            hi = high if hi is None else min(hi, high)
    return lo, hi


def clip(polygon, axis, bound, keep_above):
    """The part of a convex polygon on one side of the line where coordinate `axis` is `bound`."""
    result = []
    for i, b in enumerate(polygon):
        a = polygon[i - 1]
        inside_a, inside_b = ((p[axis] >= bound) if keep_above else (p[axis] <= bound) for p in (a, b))
        if inside_a != inside_b:
            t = (bound - a[axis]) / (b[axis] - a[axis])
            result.append(tuple(a[j] + t * (b[j] - a[j]) for j in (0, 1)))
        if inside_b:
            result.append(b)
    return result


def area_centre(polygon):
    """(area, (x, z) mean of the corners) of a polygon."""
    twice = sum(polygon[i - 1][0] * p[1] - p[0] * polygon[i - 1][1] for i, p in enumerate(polygon))
    return abs(twice) / 2, tuple(sum(p[j] for p in polygon) / len(polygon) for j in (0, 1))


def joined(triangles):
    """A label for each triangle, the same for triangles that share a corner, or a corner with
    one that does."""
    group = list(range(len(triangles)))

    def root(i):
        while group[i] != i:
            group[i] = group[group[i]]
            i = group[i]
        return i

    corners = {}
    for i, triangle in enumerate(triangles):
        for point in triangle:
            group[root(i)] = root(corners.setdefault(point, i))
    return [root(i) for i in range(len(triangles))]


def floor_within(floor, x, z, things):
    """A point of the floor inside x and z intervals, just past the line where an interval is
    open on one side. None if no floor is inside. Of the stretches of floor there, the player
    has to be able to walk to it: one joined to floor outside the intervals comes first, then
    one of the larger floor. Among those not much narrower than the widest, the point is
    the one nearest the middle of `things` (where the map's actors and zones are)."""
    area = collections.Counter()
    outside = set()
    whole = joined(floor)
    for label, triangle in zip(whole, floor):
        area[label] += area_centre(triangle)[0]
        if any((lo is not None and p[axis] < lo) or (hi is not None and p[axis] > hi)
               for p in triangle for axis, (lo, hi) in enumerate((x, z))):
            outside.add(label)
    for depth in (PAST, None):
        pieces = []  # (triangle's number, its part inside)
        for number, triangle in enumerate(floor):
            polygon = list(triangle)
            for axis, (lo, hi) in enumerate((x, z)):
                if depth is not None and (lo is None) != (hi is None):
                    lo, hi = (hi - depth, hi) if lo is None else (lo, lo + depth)
                if lo is not None and polygon:
                    polygon = clip(polygon, axis, lo, True)
                if hi is not None and polygon:
                    polygon = clip(polygon, axis, hi, False)
            if len(polygon) >= 3 and area_centre(polygon)[0] > 1:
                pieces.append((number, polygon))
        if pieces:
            break
    else:
        return None
    stretches = collections.defaultdict(list)  # (floor, stretch of it inside) -> [(area, centre)]
    for label, (number, polygon) in zip(joined([floor[n] for n, _ in pieces]), pieces):
        stretches[whole[number], label].append(area_centre(polygon))
    reach = {s: (s[0] in outside, area[s[0]]) for s in stretches}
    best_floor = max(reach.values())
    width = {s: sum(a for a, _ in found) for s, found in stretches.items() if reach[s] == best_floor}
    wide = [s for s in width if width[s] * 4 >= max(width.values())]
    at = tuple(statistics.median([p[j] for p in things]) for j in (0, 1)) if things else None
    if at:
        stretch = min((stretches[s] for s in wide), key=lambda s: min(math.dist(c, at) for _, c in s))
    else:
        stretch = max(stretches.values(), key=lambda s: sum(a for a, _ in s))
        total = sum(a for a, _ in stretch)
        at = tuple(sum(a * c[j] for a, c in stretch) / total for j in (0, 1))
    # a piece's own middle: a point of the floor, which the middle of a stretch need not be
    return tuple(round(v) for v in min((c for _, c in stretch), key=lambda c: math.dist(c, at)))


# A saved or map variable reaching the value that says one thing is done: `test` as
# field_analysis.CONDITIONS, holding or not (`taken`). `map` is None for a saved variable,
# else the only map in which the variable means this.
Done = collections.namedtuple('Done', 'address test constant taken map')


class Trigger(collections.namedtuple('Trigger', 'kind map actor pos ambiguous reason caveats depth then follows',
                                     defaults=((), False))):
    """What the player does: `kind` in `map` at `pos` (x, z) or None. `then`: what comes
    after, as (Done, Trigger) pairs: once Done holds, do that. `follows`: it happens by
    itself after the step before, so nothing else comes into it."""

    def rank(self):
        if self.follows:
            group = -1
        elif self.kind in (TALK, TOUCH, ZONE):
            group = 0 if self.pos else 2
        else:
            group = 1 if self.kind == AUTO else 3
        return (group, self.ambiguous, len(self.caveats), self.depth, KINDS[self.kind], self.map,
                -1 if self.actor is None else self.actor)


def best(triggers):
    return min(triggers, key=Trigger.rank)


def condition(m, branch_pc, successor):
    """One guard edge: (kind, detail, test, constant, taken)."""
    insn = m.insns[branch_pc]
    through = successor == branch_pc + insn.length
    if insn.opcode in ZONE_CALLS:
        return ('zone', operand(insn, 1)[2], None, None, successor == insn.target)
    if insn.opcode in ZONE_CHECKS:
        return ('zone', operand(insn, 1)[2], None, None, through)
    if insn.opcode == 0x89:
        distance = operand(insn, 2)
        return ('near', operand(insn, 1)[2], None, distance[2] if distance[1] == 'imm' else None, through)
    if insn.opcode in (0x31, 0x32):
        return ('button', None, None, None, through)
    if insn.opcode == 0xFB:
        # FieldScriptJumpUnlessVariableBitSet: variable in the high 12 bits, bit in the low 4
        word = operand(insn, 1)[2]
        return ('bit', word >> 4, None, 1 << (word & 0xF), through)
    described = m.describe(branch_pc, successor)
    if described[0] == 'flag':
        return ('flag', None, described[1], described[2], described[3])
    if insn.opcode == 0x02:
        a, b, test = operand(insn, 1), operand(insn, 3), operand(insn, 5)[2] & 0xF
        if test < len(field_analysis.CONDITIONS):
            if a[1] == 'var' and b[1] == 'imm':
                return ('var', a[2], test, b[2], through)
            if b[1] == 'var' and a[1] == 'imm':
                return ('var', b[2], {2: 3, 3: 2, 4: 5, 5: 4}.get(test, test), a[2], through)
    return ('other', insn.name, None, None, through)


def reachable(m, starts, stop=None):
    """The instructions a run of map m's scripts can get to from `starts`, not past `stop`."""
    seen, pending = set(), list(starts)
    while pending:
        at = pending.pop()
        if at != stop and at not in seen and at in m.insns:
            seen.add(at)
            pending += m.insns[at].successors
    return seen


def flag_holds(c, value):
    return value is None or c[0] != 'flag' or field_analysis.CONDITIONS[c[2]](value, c[3]) == c[4]


def holds(c, value):
    """Does variable guard c hold when the variable is `value`?"""
    if c[0] == 'bit':
        return bool(value & c[3]) == c[4]
    return field_analysis.CONDITIONS[c[2]](value, c[3]) == c[4]


def stored(insn):
    """What an instruction leaves in a variable that held 0, or None if unknown."""
    if insn.opcode == 0x36:
        return 1
    if insn.opcode in (0x37, 0xFE0B, 0x3B):
        return 0
    if insn.opcode == 0x3C:
        return 1
    if insn.opcode == 0xFE0A:
        return 1 << (operand(insn, 1)[2] & 0xF)
    if insn.opcode in (0x35, 0x38, 0x3A):
        value = operand(insn, 3)
        if value[1] == 'imm':
            return 1 << value[2] & 0xFFFF if insn.opcode == 0x3A else value[2]
    return None


class World:
    """The maps of one disc and what has been traced in them."""

    def __init__(self, maps):
        self.maps = {m.num: m for m in maps}
        self.writers = collections.defaultdict(list)  # address -> [(map num, pc)]
        for num, m in sorted(self.maps.items()):
            for pc, insn in sorted(m.insns.items()):
                for address in field_analysis.writes_of(insn):
                    if address != 'computed':
                        self.writers[address].append((num, pc))
        self._conditions, self._places, self._traces, self._enabled, self._starts = {}, {}, {}, {}, {}
        self._waiting = set()  # the waits being looked into
        self._flag_writes = collections.defaultdict(list)  # (map num, actor, routine) -> [(pc, value)]
        for num, m in self.maps.items():
            for pc, insn in m.insns.items():
                if SCENARIO_ADDRESS not in field_analysis.writes_of(insn):
                    continue
                value = field_analysis.written_value(insn)[0]
                if value is not None:
                    for key in m.owners[pc]:
                        self._flag_writes[(num, *key)].append((pc, value))
        self.entries = collections.defaultdict(list)  # map num -> [(from, pc, entry argument)]
        for m, pc, insn, destination in field_analysis.exits(self.maps.values()):
            if isinstance(destination, tuple):
                continue
            argument = next((o for o in insn.operands if o[0] == field_analysis.EXITS[insn.opcode] + 2), None)
            if argument and argument[1] == 'imm':
                self.entries[field_analysis.node(destination)].append((m.num, pc, argument[2]))

    def conditions(self, m, key, pc):
        at = (m.num, key, pc)
        if at not in self._conditions:
            self._conditions[at] = [condition(m, *g) for g in m.guards(key, pc)]
        return self._conditions[at]

    def place(self, m, actor, flag):
        """(positions, party, disabled): where the actor's init routine can leave it under
        `flag` (None: any), as a set of (x, z) or 'variable'; whether it is a party
        member's; whether every path disables it."""
        at = (m.num, actor, flag)
        if at not in self._places:
            self._places[at] = self._place(m, actor, flag)
        return self._places[at]

    def _place(self, m, actor, flag):
        entry = m.scripts.routines[actor][0]
        ends, seen = set(), set()
        pending = [(entry, (), None, False, False, False)]
        while pending and len(seen) < MAX_STATES:
            state = pending.pop()
            if state in seen:
                continue
            seen.add(state)
            pc, stack, position, party, disabled, offset = state
            insn = m.insns.get(pc)
            if insn is None:
                continue
            op = insn.opcode
            if op in PLACES:
                values = [operand(insn, offset) for offset in PLACES[op]]
                position = tuple(v[2] for v in values) if all(v[1] == 'imm' for v in values) else 'variable'
            elif op == PARTY_MODEL:
                party = True
            elif op == OFFSET_FROM_FACING:
                offset = True
            elif op in DISABLES and operand(insn, 1)[2] in (actor, SELF):
                disabled = True
            elif op == ENABLE and operand(insn, 1)[2] in (actor, SELF):
                disabled = False
            following = pc + insn.length
            if op == RETURN and stack:
                pending.append((stack[-1], stack[:-1], position, party, disabled, offset))
                continue
            if insn.flow == 'end':
                ends.add((position, party, disabled, offset))
                continue
            if op in CALLS or op in ZONE_CALLS:
                if len(stack) < 4:
                    pending.append((insn.target, stack + (following,), position, party, disabled, offset))
                if op in ZONE_CALLS:
                    pending.append((following, stack, position, party, disabled, offset))
                continue
            successors = insn.successors
            if op in (0x02, 0x84, 0x85, 0x86):
                successors = [s for s in successors if flag_holds(condition(m, pc, s), flag)]
            pending += [(s, stack, position, party, disabled, offset) for s in successors]
        positions = {p for p, _, _, _ in ends if p is not None}
        if not positions:
            # no placement on entry: take the ones the update routine makes
            for pc in m.routines.get((actor, 1), ()):
                insn = m.insns.get(pc)
                if insn and insn.opcode in PLACES:
                    values = [operand(insn, offset) for offset in PLACES[insn.opcode]]
                    if all(v[1] == 'imm' for v in values):
                        positions.add(tuple(v[2] for v in values))
        party = any(p for _, p, _, _ in ends)
        if m.num not in self._enabled:
            self._enabled[m.num] = {operand(i, 1)[2] for i in m.insns.values() if i.opcode == ENABLE}
        disabled = bool(ends) and all(d for _, _, d, _ in ends) and actor not in self._enabled[m.num]
        if actor < len(m.spawns) and m.spawns[actor][:2] != (0, 0):
            x, z, facing = m.spawns[actor]
            positions = positions or {(x, z)}
            if any(o for _, _, _, o in ends):
                turn = facing / 4096 * 2 * math.pi
                dx, dz = round(36 * math.sin(turn)), -round(36 * math.cos(turn))
                positions = {p if p == 'variable' else (p[0] + dx, p[1] + dz) for p in positions}
        return positions, party, disabled

    def actor_trigger(self, m, kind, actor, flag, caveats, depth):
        positions, party, _ = self.place(m, actor, flag)
        known = sorted(p for p in positions if p != 'variable')
        if party:
            return Trigger(kind, m.num, actor, None, False, 'the actor is a party member', caveats, depth)
        if not known:
            reason = 'position from variables' if positions else 'no position set by the actor'
            return Trigger(kind, m.num, actor, None, False, reason, caveats, depth)
        return Trigger(kind, m.num, actor, known[-1], len(positions) > 1, None, caveats, depth)

    def on_entry(self, m, num, pc, flag):
        """Does map m's loading run the instruction while the flag is `flag`, whatever the
        player has done?"""
        if num != m.num or flag is None:
            return False
        return any(key[1] == 0 and all(c[0] == 'flag' and flag_holds(c, flag)
                                       for c in self.conditions(m, key, pc))
                   for key in m.owners[pc])

    def written_in_run(self, num, pc):
        """The constants the same run of a routine as the instruction at pc writes to the flag."""
        m = self.maps[num]
        return {value for key in m.owners[pc] for w, value in self._flag_writes[(num, *key)]
                if pc in reachable(m, [w]) or w in reachable(m, [pc])}

    def happened(self, num, pc, flag):
        """Has the instruction at pc run by the time the flag is `flag`: the same run of a
        routine also writes the flag a value no greater?"""
        return flag is not None and any(value <= flag for value in self.written_in_run(num, pc))

    def follows(self, num, pc, flag):
        """Does the run that wrote `flag` go on to the instruction at pc with nothing for the
        player to do: by the routines it starts and the maps it leaves for, each entered
        with the argument the instruction asks for?"""
        seen, pending = set(), [(num, pc, ())]
        while pending:
            num, pc, asked = at = pending.pop()
            if at in seen or len(seen) >= MAX_STATES:
                continue
            seen.add(at)
            m = self.maps[num]
            for key in m.owners[pc]:
                entry = self._unprompted(m, key, pc, flag)
                if entry is None:
                    continue
                entry = tuple(dict.fromkeys(asked + entry))
                if key[1] >= 2:
                    pending += [(num, site, entry) for _, site in m.starts.get(key, ())]
                    continue
                for source, site, argument in self.entries[num]:
                    if all(holds(c, argument) for c in entry):
                        written = self.written_in_run(source, site)
                        if flag in written:
                            return True
                        if not written:
                            pending.append((source, site, ()))
        return False

    def _unprompted(self, m, key, pc, flag):
        """The tests of the entry argument on the way to pc in routine `key`, if the player
        has nothing to do to pass the others; else None."""
        if key[1] in (2, 3):
            return None
        axes = self._position_reads(m, key)
        entry = []
        for guard, c in zip(m.guards(key, pc), self.conditions(m, key, pc)):
            if c[0] == 'flag' and not flag_holds(c, flag) or c[0] in ('zone', 'button', 'near') and c[4]:
                return None
            if c[0] not in ('var', 'bit'):
                continue
            if c[1] == ENTRY_VAR:
                entry.append(c)
            elif c[1] in axes or not (c[1] in ENGINE_VARS or holds(c, 0) or self._sets_itself(m, key, guard, c)):
                return None
        return tuple(entry)

    def _sets_itself(self, m, key, guard, c):
        """Does the script make the variable test `c`, its branch `guard`, pass by itself?
        Either the branch is a wait, its other side looping back to it, and the variable is
        set in the loop or by a routine this one starts (a counter, or a signal from another
        actor); or the other side leaves a passing value, for the next run to find."""
        if (m.num, guard) in self._waiting:
            return False
        branch_pc, successor = guard
        address = c[1]
        others = [s for s in m.insns[branch_pc].successors if s != successor]
        other_side = reachable(m, others, stop=branch_pc)
        if any(branch_pc in m.insns[p].successors for p in other_side):
            loop = {p for p in other_side if branch_pc in reachable(m, [p])}
            if any(address in field_analysis.writes_of(m.insns[p]) for p in loop):
                return True
            # a signal from a routine this one starts, if that one does not wait for the player
            self._waiting.add((m.num, guard))
            found = any(self._unprompted(m, k, p, None) is not None
                        for k in self._started(m, key) for p in m.routines[k]
                        if p in m.insns and address in field_analysis.writes_of(m.insns[p]))
            self._waiting.discard((m.num, guard))
            return found
        for p in other_side - reachable(m, [successor], stop=branch_pc):
            if address in field_analysis.writes_of(m.insns[p]):
                value = stored(m.insns[p])
                if value is not None and holds(c, value):
                    return True
        return False

    def _started(self, m, key):
        """The routines that routine `key` starts, and that those start."""
        if m.num not in self._starts:
            self._starts[m.num] = found = collections.defaultdict(set)
            for target, callers in m.starts.items():
                for caller, _ in callers:
                    found[caller].add(target)
        seen, pending = set(), [key]
        while pending:
            for target in self._starts[m.num].get(pending.pop(), ()):
                if target in m.routines and target not in seen:
                    seen.add(target)
                    pending.append(target)
        return seen

    def trace(self, map_num, pc, flag, by_entrance=False, everywhere=True):
        """The triggers that lead to the instruction at pc while the scenario flag is `flag`
        (None: any). Empty if every way to it tests the flag against that. by_entrance: an
        instruction that needs a particular entry argument is led to by the exit that
        passes it, in another map. everywhere: a saved variable the map's own scripts cannot
        set is traced to the maps that set it; else it is taken as set."""
        self._everywhere = everywhere
        return self._trace(self.maps[map_num], pc, flag, frozenset(), 0, by_entrance)

    def _trace(self, m, pc, flag, seen, depth, by_entrance):
        """seen holds the (map, pc) already on the way here. The answer for an instruction
        is kept from the first way it is reached, which in a cycle of variables may miss
        a way round that another start would find."""
        at = (m.num, pc, flag, by_entrance, self._everywhere)
        if at in self._traces:
            return self._traces[at]
        if (m.num, pc) in seen:
            return []
        if depth > MAX_DEPTH:
            return [Trigger(UNRESOLVED, m.num, None, None, False, 'chain too long', (), depth)]
        seen = seen | {(m.num, pc)}
        found = []
        for key in m.owners[pc]:
            actor, routine = key
            entry = m.scripts.routines[actor][routine]
            # an unused slot repeats an earlier routine's address
            if routine >= len(field.ROUTINE_NAMES) and not m.starts.get(key) and \
                    entry in m.scripts.routines[actor][:routine]:
                continue
            found += self._trace_owner(m, key, pc, flag, seen, depth, by_entrance)
        # one trigger per thing to do
        kept = {}
        for t in sorted(found, key=Trigger.rank):
            kept.setdefault((t.kind, t.map, t.actor, t.pos), t)
        self._traces[at] = list(kept.values())
        return self._traces[at]

    def _trace_owner(self, m, key, pc, flag, seen, depth, by_entrance):
        actor, routine = key
        conditions = self.conditions(m, key, pc)
        if not all(flag_holds(c, flag) for c in conditions):
            return []
        if routine in (1, 2, 3) and self.place(m, actor, flag)[2]:
            return []
        caveats = tuple(sorted({f'tests {c[1]}' for c in conditions if c[0] == 'other'}))
        entry = [c for c in conditions if c[0] in ('var', 'bit') and c[1] == ENTRY_VAR]
        if not all(holds(c, 0) for c in entry):
            if by_entrance:
                through = []
                for source, site, argument in self.entries[m.num]:
                    if source != m.num and all(holds(c, argument) for c in entry):
                        through += self._trace(self.maps[source], site, flag, seen, depth + 1, by_entrance)
                if through:
                    return through
            caveats += (ENTRY_CAVEAT,)

        # variables that have to be set first: (Done, what sets it)
        prerequisites, ways = [], []
        for guard, c in zip(m.guards(key, pc), conditions):
            if c[0] not in ('var', 'bit') or c[1] in ENGINE_VARS or self._position_var(m, key, c[1]):
                continue
            if holds(c, 0) or self._sets_itself(m, key, guard, c):
                continue
            address = c[1]
            # the map's own writers that can leave a passing value, else, for a saved
            # variable, any map's
            def leaves_passing(n, p):
                value = stored(self.maps[n].insns[p])
                return value is None or holds(c, value)

            local = [(n, p) for n, p in self.writers[address] if n == m.num]
            usable = [w for w in local if leaves_passing(*w)]
            if not usable and address < SAVED_BYTES and (self._everywhere or not local):
                usable = [w for w in self.writers[address] if leaves_passing(*w)]
            # a story step is after the ways that could do it, an exit only after a few
            many = usable if self._everywhere else local or (self.writers[address] if address < SAVED_BYTES else [])
            if len(many) > MAX_WRITERS:
                caveats += ('tests a variable many scripts set',)
                continue
            if self._everywhere and usable and (all(self.happened(n, p, flag) for n, p in usable)
                                                or any(self.on_entry(m, n, p, flag) for n, p in usable)):
                continue  # set on the way here
            earlier = []
            for n, p in usable:
                earlier += self._trace(self.maps[n], p, flag, seen, depth + 1, by_entrance)
            if earlier:
                done = (Done(address, 6, c[3], c[4], None) if c[0] == 'bit' else
                        Done(address, c[2], c[3], c[4], None))
                if done.test == 0 and done.taken:
                    done = done._replace(test=4)  # a counter of progress goes up
                prerequisites.append((done._replace(map=m.num if address >= SAVED_BYTES else None), best(earlier)))
                ways += earlier
            elif address < SAVED_BYTES:
                caveats += ('saved variable taken as already set',)
            elif all((n, p) in seen for n, p in usable) and usable:
                return []
            else:
                return [Trigger(UNRESOLVED, m.num, actor, None, False, 'no script sets the tested variable',
                                tuple(dict.fromkeys(caveats)), depth)]

        if ways and not self._everywhere:
            return ways  # an exit: any of them, as the next thing
        own = self._own(m, key, pc, flag, seen, depth, by_entrance, conditions, tuple(dict.fromkeys(caveats)))
        if not prerequisites:
            return own
        # one thing after another, the longest chain first, then what this instruction needs
        prerequisites.sort(key=lambda p: (-len(p[1].then), -p[1].depth, p[1].rank()))
        first = prerequisites[0][1]
        then = list(first.then)
        for (done, _), (_, following) in zip(prerequisites, prerequisites[1:]):
            then += [(done, following._replace(then=())), *following.then]
        if own:
            then.append((prerequisites[-1][0], best(own)._replace(then=())))
        return [first._replace(then=tuple(then))]

    def _own(self, m, key, pc, flag, seen, depth, by_entrance, conditions, caveats):
        """The triggers of the instruction itself, its variables taken as set."""
        actor, routine = key
        zones = [c[1] for c in conditions if c[0] == 'zone' and c[4]]
        if zones:
            index = zones[-1]
            if index < len(m.zones):
                return [Trigger(ZONE, m.num, actor, m.zones[index], False, None, caveats, depth)]
            return [Trigger(ZONE, m.num, actor, None, False, 'zone outside the trigger table', caveats, depth)]
        if any(c[0] == 'button' and c[4] for c in conditions):
            caveats += ('needs a button',)

        found = []
        starters = [(k, site) for k, site in m.starts.get(key, ()) if (m.num, site) not in seen]
        # party slot operands name whichever actor is that member's
        for slot, k_actor in PARTY_ACTORS.items():
            if starters or not self.place(m, actor, flag)[1]:
                break
            starters += [(k, site) for k, site in m.starts.get((slot, routine), ()) if (m.num, site) not in seen]
        for caller, site in starters:
            if not all(flag_holds(c, flag) for c in self.conditions(m, caller, site)):
                continue
            found += self._trace(m, site, flag, seen, depth + 1, by_entrance)

        if routine in (0, 1):
            found += self._positional(m, key, pc, flag, conditions, caveats, depth)
        elif routine in (2, 3):
            kind = TALK if routine == 2 else TOUCH
            shown = any(m.insns[p].opcode in MODELS for p in m.routines[actor, 0] if p in m.insns)
            if actor == 0 and not shown:
                found.append(Trigger(AUTO, m.num, actor, None, False, None,
                                     caveats + ('runs on return from a menu or battle',), depth))
            else:
                found.append(self.actor_trigger(m, kind, actor, flag, caveats, depth))
        elif not m.starts.get(key):
            found.append(Trigger(UNRESOLVED, m.num, actor, None, False, 'no script starts the routine',
                                 caveats, depth))
        return found

    def _position_reads(self, m, key):
        """{variable address: 'x' or 'z'} that hold the player's position in a routine."""
        axes = {PLAYER_X: 'x', PLAYER_Z: 'z'}
        for pc in m.routines[key]:
            insn = m.insns.get(pc)
            if insn and insn.opcode == GET_POSITION and operand(insn, 1)[2] == PLAYER:
                axes[operand(insn, 2)[2]], axes[operand(insn, 4)[2]] = 'x', 'z'
        return axes

    def _position_var(self, m, key, address):
        return address in self._position_reads(m, key)

    def _positional(self, m, key, pc, flag, conditions, caveats, depth):
        """The trigger of an instruction of an init or update routine."""
        actor, routine = key
        # the player within reach of this actor, or of another
        for c in conditions:
            if c[0] == 'near' and c[4]:
                other = actor if c[1] == PLAYER else c[1]
                if other < m.scripts.actors:
                    return [self.actor_trigger(m, ZONE, other, flag, caveats, depth)]
        axes = self._position_reads(m, key)
        bounds = collections.defaultdict(list)
        for c in conditions:
            if c[0] == 'var' and c[1] in axes and c[2] in (0, 2, 3, 4, 5):
                bounds[axes[c[1]]].append((c[2], c[3], c[4]))
        if bounds:
            # where the floor passes the tests; without a floor there, the constants
            things = [p[:2] for p in m.spawns if p[:2] != (0, 0)] + list(m.zones)
            position = floor_within(m.floor, *(interval(bounds.get(a, ())) for a in 'xz'), things)
            if position:
                return [Trigger(ZONE, m.num, actor, position, False, None, caveats, depth)]
            if len(bounds) == 2:
                position = tuple(sum(b[1] for b in bounds[a]) // len(bounds[a]) for a in 'xz')
                return [Trigger(ZONE, m.num, actor, position, any(len(bounds[a]) < 2 for a in 'xz'),
                                None, caveats, depth)]
            return [Trigger(ZONE, m.num, actor, None, False, 'tests one axis of the position', caveats, depth)]
        if 'needs a button' in caveats:
            return [Trigger(UNRESOLVED, m.num, actor, None, False, 'button press with no position test',
                            caveats, depth)]
        return [Trigger(AUTO, m.num, actor, None, False, None, caveats, depth)]


def stages_of(lead):
    """The parts of lead.then that change where to point: another thing for the player to
    do, or another map for something that happens by itself."""
    last, found = lead, []
    for done, trigger in lead.then:
        if trigger.kind in (TALK, TOUCH, ZONE):
            changes = (trigger.map, trigger.actor, trigger.pos) != (last.map, last.actor, last.pos)
        else:
            changes = trigger.kind == AUTO and trigger.map != last.map
        if changes and (done, trigger) not in found:
            found.append((done, trigger))
            last = trigger
    return found


def trigger_or_mismatch(world, m, pc, flag):
    """The best trigger of a site, and whether its own guards exclude `flag`."""
    found = world.trace(m.num, pc, flag, by_entrance=True)
    if found:
        return best(found), False, found
    found = world.trace(m.num, pc, None, by_entrance=True)
    if found:
        return best(found), True, found
    return (Trigger(UNRESOLVED, m.num, None, None, False, 'no routine that can run holds it', (), 0),
            True, [])


Site = collections.namedtuple('Site', 'map pc value trigger mismatch candidates')
Exit = collections.namedtuple('Exit', 'map pc dest trigger')
Hints = collections.namedtuple('Hints', 'steps sites exits rows entrances stages', defaults=((),))


def story_sites(maps):
    return [(m, pc, v) for m, pc, v, _ in field_analysis.flag_writes(maps) if v is not None and v > 0]


def thresholds(maps):
    """The constants the scenario flag is compared with in the maps."""
    found = set()
    for m in maps:
        for pc, insn in m.insns.items():
            if insn.flow != 'branch':
                continue
            described = m.describe(pc, pc + insn.length)
            if described[0] == 'flag':
                found.add(described[2])
    return found


def next_hops(edges, goals):
    """{node: edge} toward the nearest of goals. edges: {node: [(penalty, dest, edge)]};
    a penalised edge (one the player cannot be pointed at) is used only if there is no
    other way."""
    incoming = collections.defaultdict(list)
    for source, out in edges.items():
        for penalty, dest, edge in out:
            incoming[dest].append((penalty, source, edge))
    cost, hops = {g: 0 for g in goals}, {}
    queue = [(0, str(g), g) for g in goals]
    heapq.heapify(queue)
    while queue:
        at, _, node = heapq.heappop(queue)
        if at > cost[node]:
            continue
        for penalty, source, edge in incoming.get(node, ()):
            through = at + 1 + 10000 * penalty
            if through < cost.get(source, 1 << 60):
                cost[source], hops[source] = through, edge
                heapq.heappush(queue, (through, str(source), source))
    return hops


def build(maps, entrances):
    """The hint table of one disc. maps: its field_analysis.Maps without test menus;
    entrances: [(file, left, top, width, height, map)] of its world map data files."""
    world = World(maps)
    writes = story_sites(maps)
    values = sorted({v for _, _, v in writes})
    previous = dict(zip(values, [0] + values))
    sites = []
    for m, pc, value in writes:
        trigger, mismatch, candidates = trigger_or_mismatch(world, m, pc, previous[value])
        if previous[value] and world.follows(m.num, pc, previous[value]):
            trigger = Trigger(AUTO, m.num, m.owners[pc][0][0], None, False, None, (), 0, follows=True)
        sites.append(Site(m.num, pc, value, trigger, mismatch, candidates))

    # where to arrive, from the world map
    by_target = collections.defaultdict(list)
    for file, left, top, width, height, target in entrances:
        num = target & field.MAP_NUM_MASK
        if num in world.maps:
            by_target[num].append((file, left + width // 2, top + height // 2))
    landing = {}
    for num, found in by_target.items():
        positions = {(x, z) for _, x, z in found}
        landing[num] = Trigger(ZONE, WORLD, None, found[0][1:], len(positions) > 1, None, (), 0)

    leaving = []
    for m, pc, _, destination in field_analysis.exits(maps):
        if isinstance(destination, tuple):
            continue
        dest = field_analysis.node(destination)
        if dest != m.num and (dest == WORLD or dest in world.maps):
            leaving.append((m, pc, dest))

    # an exit's trigger changes only where the flag crosses a constant its map tests
    cuts = {m.num: sorted({c for k in thresholds([m]) for c in (k, k + 1)}) for m in maps}

    def exit_trigger(m, pc, flag):
        band = max((c for c in cuts[m.num] if c <= flag), default=0)
        found = world.trace(m.num, pc, band, everywhere=False)
        return best(found) if found else None

    exits, exit_index = [], {}

    def intern(source, dest, trigger):
        key = (source, dest, trigger.kind, trigger.pos, trigger.actor)
        if key not in exit_index:
            exit_index[key] = len(exits)
            exits.append(Exit(source, None, dest, trigger))
        return exit_index[key]

    def routes(flag, goals):
        """{node: exit number} toward the goals, {map: Trigger}."""
        edges = collections.defaultdict(list)
        for m, pc, dest in leaving:
            trigger = exit_trigger(m, pc, flag)
            if trigger is None or trigger.map != m.num:
                continue
            # walk to a door first; a scripted departure only if there is none
            penalty = 0 if trigger.rank()[0] == 0 else 2 if ENTRY_CAVEAT in trigger.caveats else 1
            edges[m.num].append((penalty, dest, (dest, trigger)))
        for num, trigger in landing.items():
            edges[WORLD].append((0, num, (num, trigger)))
        for out in edges.values():
            out.sort(key=lambda e: (e[2][1].rank(), str(e[1])))
        hops = next_hops(edges, goals)
        return {node: intern(node, *edge) for node, edge in hops.items()}

    steps, rows, stages = [], [], []
    for value in values:
        flag = previous[value]
        goals = collections.defaultdict(list)
        for site in sites:
            if site.value == value:
                goals[site.trigger.map].append(site.trigger)
        # only the best ways to do the step: a map offering none of them is no goal
        top = min(t.rank()[0] for found in goals.values() for t in found)
        goals = {num: best(found) for num, found in goals.items() if best(found).rank()[0] == top}
        lead = best(goals.values())
        if lead.then:
            # one way, in order: only its first thing now, the rest as each is done
            goals = {lead.map: lead}
            for done, trigger in stages_of(lead):
                stages.append((len(steps), done, {trigger.map: trigger}, routes(flag, {trigger.map: trigger})))
        rows.append(routes(flag, goals))
        steps.append((flag, value, goals))
    return Hints(steps, sites, exits, rows, landing, stages)


# The compact table. Little endian:
#   header  4s magic, u16 version, steps, maps, exits, goals
#   steps   steps * (u16 flag from, u16 flag to, u16 first goal, u16 goals)
#   goals   goals * (u16 map, s16 x, s16 z, u8 kind, u8 actor)
#   exits   exits * (u16 map, u16 destination, s16 x, s16 z, u8 kind, u8 actor)
#   route   steps * maps * u16: the exit to take, ROUTE_HERE or ROUTE_NONE
# A position of NO_COORD is unknown; the last map index stands for the world map.
#
# The stages, a second file beside it, say where to point once part of a step is done:
#   header  4s magic, u16 version, stages, maps
#   stages  stages * (u16 step, u16 variable's byte address, s16 constant, u8 test
#           (FIELD_SCRIPT_VM_COND_*), u8 taken, u16 variable's map, u16 goal map, s16 x, s16 z,
#           u8 kind, u8 actor)
#   route   stages * maps * u16, as above, exits from the table
# A step's stages are in order; the one to use is the last of the leading run whose variable
# passes (the test holds or not, as `taken` says), else the step itself. A variable's map of
# ANY_MAP is saved across maps; else the variable counts only in that map.
MAGIC = b'XGHT'
HEADER = struct.Struct('<4s5H')
STEP = struct.Struct('<4H')
GOAL = struct.Struct('<HhhBB')
EXIT = struct.Struct('<HHhhBB')
ROUTE_HERE, ROUTE_NONE = 0xFFFE, 0xFFFF
STAGES_MAGIC = b'XGHS'
STAGES_HEADER = struct.Struct('<4s3H')
STAGE = struct.Struct('<HHhBBHHhhBB')
ANY_MAP = 0xFFFF


def clamp(value):
    return max(-0x7FFF, min(0x7FFF, value))


def map_count(hints):
    """Columns of the route rows: up to the last map named, and one for the world map."""
    named = [n for _, _, goals in hints.steps for n in goals] + [n for _, _, goals, _ in hints.stages for n in goals]
    return 1 + max([0] + [e.map for e in hints.exits if e.map != WORLD] + named) + 1


def place(trigger):
    x, z = (clamp(v) for v in trigger.pos) if trigger.pos else (NO_COORD, NO_COORD)
    actor = 0xFF if trigger.actor is None else min(trigger.actor, 0xFF)
    return x, z, KINDS[trigger.kind], actor


def route_row(found, row, maps):
    table = [ROUTE_NONE] * maps
    for node, exit_number in row.items():
        table[maps - 1 if node == WORLD else node] = exit_number
    for num in found:
        table[num] = ROUTE_HERE
    return struct.pack(f'<{maps}H', *table)


def pack(hints):
    maps = map_count(hints)
    index = lambda node: maps - 1 if node == WORLD else node
    goals, steps = [], []
    for flag, value, found in hints.steps:
        steps.append(STEP.pack(flag, value, len(goals), len(found)))
        goals += [GOAL.pack(num, *place(t)) for num, t in sorted(found.items())]
    exits = [EXIT.pack(index(e.map), index(e.dest), *place(e.trigger)) for e in hints.exits]
    route = [route_row(found, row, maps) for (_, _, found), row in zip(hints.steps, hints.rows)]
    header = HEADER.pack(MAGIC, 1, len(steps), maps, len(exits), len(goals))
    return b''.join([header, *steps, *goals, *exits, *route])


def pack_stages(hints):
    maps = map_count(hints)
    records, rows = [], []
    for step, done, goals, row in hints.stages:
        [(num, trigger)] = goals.items()
        records.append(STAGE.pack(step, done.address, max(-0x8000, min(0x7FFF, done.constant)), done.test,
                                  done.taken, ANY_MAP if done.map is None else done.map, num, *place(trigger)))
        rows.append(route_row(goals, row, maps))
    return b''.join([STAGES_HEADER.pack(STAGES_MAGIC, 1, len(records), maps), *records, *rows])


def unpack_stages(data):
    """(stages, routes) as tuples, from pack_stages()'s bytes."""
    magic, version, count, maps = STAGES_HEADER.unpack_from(data)
    row = struct.Struct(f'<{maps}H')
    if magic != STAGES_MAGIC or version != 1:
        raise ValueError('not a hint stage table')
    at = STAGES_HEADER.size + STAGE.size * count
    if at + row.size * count != len(data):
        raise ValueError('hint stage table of the wrong size')
    return ([STAGE.unpack_from(data, STAGES_HEADER.size + STAGE.size * i) for i in range(count)],
            [row.unpack_from(data, at + row.size * i) for i in range(count)])


def passes(value, constant, test, taken):
    """A stage's test of a variable's halfword."""
    if constant < 0 and value & 0x8000:
        value -= 0x10000
    return field_analysis.CONDITIONS[test](value, constant) == bool(taken)


def unpack(data):
    """(steps, goals, exits, routes) as tuples, from pack()'s bytes."""
    magic, version, n_steps, maps, n_exits, n_goals = HEADER.unpack_from(data)
    if magic != MAGIC or version != 1:
        raise ValueError('not a hint table')
    at = HEADER.size

    def records(layout, count):
        nonlocal at
        found = [layout.unpack_from(data, at + i * layout.size) for i in range(count)]
        at += count * layout.size
        return found

    steps = records(STEP, n_steps)
    goals = records(GOAL, n_goals)
    exits = records(EXIT, n_exits)
    routes = records(struct.Struct(f'<{maps}H'), n_steps)
    if at != len(data):
        raise ValueError('hint table of the wrong size')
    return steps, goals, exits, routes


def check(data, stage_data=None):
    """Problems in a packed table: every route entry must leave its own map and lead,
    exit by exit, to one of the step's goals."""
    steps, goals, exits, routes = unpack(data)
    problems, checked = [], []
    for number, ((flag, value, first, count), row) in enumerate(zip(steps, routes)):
        targets = {goals[i][0] for i in range(first, first + count)}
        if not flag < value or not targets:
            problems.append(f'step {number}: bad flag range or no goal')
        checked.append((f'step {number}', targets, row))
    if stage_data:
        for number, (stage, row) in enumerate(zip(*unpack_stages(stage_data))):
            if stage[0] >= len(steps) or len(row) != len(routes[0]):
                problems.append(f'stage {number}: does not fit the table')
            checked.append((f'stage {number}', {stage[6]}, row))
    for name, targets, row in checked:
        done = set()
        for start in range(len(row)):
            path, node = [], start
            while node not in done:
                entry = row[node]
                if entry == ROUTE_NONE and not path:
                    break
                if entry == ROUTE_HERE:
                    if node not in targets:
                        problems.append(f'{name}: map {node} is marked as a goal')
                    break
                if entry >= len(exits) or exits[entry][0] != node or node in path:
                    problems.append(f'{name}: the route from map {start} breaks at map {node}')
                    break
                path.append(node)
                node = exits[entry][1]
            done.update(path)
        for target in targets:
            if row[target] != ROUTE_HERE:
                problems.append(f'{name}: goal map {target} routes elsewhere')
    return problems


def percent(part, whole):
    return f'{part} ({100 * part / whole:.0f}%)' if whole else str(part)


def breakdown(triggers, counts):
    total = len(triggers)
    by_class = collections.Counter(t.kind for t in triggers)
    positioned = collections.Counter(t.kind for t in triggers if t.pos)
    for kind in CLASSES:
        with_position = f', with a position {positioned[kind]}' if kind in (TALK, TOUCH, ZONE) else ''
        counts.append(f'    {kind}: {percent(by_class[kind], total)}{with_position}')
    reasons = collections.Counter(f'{t.kind}: {t.reason}' for t in triggers if t.reason)
    if reasons:
        counts.append(f'    why not placed: {dict(reasons.most_common())}')


def summary(hints, maps):
    """Lines of counts only: no map numbers, flag values or positions."""
    lines = []
    sites = hints.sites
    lines.append(f'  story steps {len(hints.steps)}, sites writing the flag {len(sites)}')
    lines.append('  trigger of each story site:')
    breakdown([s.trigger for s in sites], lines)
    lines.append(f'    site guards exclude the previous value {sum(s.mismatch for s in sites)}; '
                 f'ambiguous position {sum(s.trigger.ambiguous for s in sites)}; '
                 f'found through another instruction {sum(s.trigger.depth > 0 for s in sites)}; '
                 f'in another map than the write {sum(s.trigger.map != s.map for s in sites)}; '
                 f'more than one class possible {sum(len({c.kind for c in s.candidates}) > 1 for s in sites)}')
    caveats = collections.Counter(c for s in sites for c in s.trigger.caveats)
    lines.append(f'    unmodelled conditions on the chosen trigger: {dict(caveats.most_common(8))}')
    by_step = collections.defaultdict(list)
    for s in sites:
        by_step[s.value].append(s.trigger)
    lines.append('  best trigger of each story step:')
    breakdown([best(found) for found in by_step.values()], lines)

    world = World(maps)
    real = []
    for m, pc, _, destination in field_analysis.exits(maps):
        if isinstance(destination, tuple):
            real.append(Trigger(UNRESOLVED, m.num, None, None, False, 'destination from a variable', (), 0))
            continue
        found = world.trace(m.num, pc, None)
        real.append(best(found) if found else
                    Trigger(UNRESOLVED, m.num, None, None, False, 'no routine that can run holds it', (), 0))
    lines.append(f'  map exits {len(real)}:')
    breakdown(real, lines)
    landings = hints.entrances.values()
    lines.append(f'  world map entrances: {len(landings)} destination maps, '
                 f'{sum(t.ambiguous for t in landings)} at different places in different data files')

    pairs = routed = here = 0
    first = collections.Counter()
    lengths = []
    nodes = [m.num for m in maps] + [WORLD]
    for (_, _, goals), row in zip(hints.steps, hints.rows):
        for node in nodes:
            pairs += 1
            if node in goals:
                here += 1
            elif node in row:
                routed += 1
                trigger = hints.exits[row[node]].trigger
                first[f'{trigger.kind}{"" if trigger.pos else " without position"}'] += 1
                length, at = 0, node
                while at not in goals:
                    at, length = hints.exits[row[at]].dest, length + 1
                lengths.append(length)
    lines.append(f'  route table: {pairs} (step, map) pairs; goal map {percent(here, pairs)}, routed '
                 f'{percent(routed, pairs)}, no path {percent(pairs - here - routed, pairs)}')
    lines.append(f'    next exit: {dict(first.most_common())}')
    if lengths:
        lengths.sort()
        lines.append(f'    exits to the goal: median {lengths[len(lengths) // 2]}, '
                     f'90th percentile {lengths[len(lengths) * 9 // 10]}, most {lengths[-1]}')
    previous = None
    hops = []
    for (_, _, goals), row in zip(hints.steps, hints.rows):
        if previous:
            hops.append(any(n in goals or n in row for n in previous))
        previous = goals
    lines.append(f'    steps whose goal is reachable from the previous goal: {percent(sum(hops), len(hops))}')
    return lines


def write_tables(hints, out_dir, number):
    def where(t):
        x, z = t.pos if t.pos else ('', '')
        return (t.kind, t.map, '' if t.actor is None else t.actor, x, z, int(t.ambiguous), t.reason or '',
                '; '.join(t.caveats))

    header = ('kind', 'trigger map', 'actor', 'x', 'z', 'ambiguous', 'reason', 'caveats')
    report = field_analysis.Report(out_dir)
    report.suffix = f'_disc{number}'
    report.table('hint_sites.tsv', ('write map', 'pc', 'flag to', 'guard mismatch', *header),
                 [(s.map, f'{s.pc:04X}', s.value, int(s.mismatch), *where(s.trigger)) for s in hints.sites])
    report.table('hint_goals.tsv', ('flag from', 'flag to', 'map', *header),
                 [(a, b, num, *where(t)) for a, b, goals in hints.steps for num, t in sorted(goals.items())])
    routes = []
    for (flag, value, goals), row in zip(hints.steps, hints.rows):
        for node in sorted(set(row) | set(goals), key=str):
            if node in goals:
                routes.append((flag, value, node, 'here', *where(goals[node])))
            else:
                e = hints.exits[row[node]]
                routes.append((flag, value, node, e.dest, *where(e.trigger)))
    report.table('hint_routes.tsv', ('flag from', 'flag to', 'map', 'next map', *header), routes)


def run(discs, out_dir):
    """Write each disc's hint table to out_dir; returns (the statistics, the problems)."""
    maps, _ = field_analysis.load(discs)
    debug = field_analysis.debug_maps(maps)
    lines, problems = [], []
    for number, disc in enumerate(discs, 1):
        story = [m for m in maps if number in m.discs and m.num not in debug]
        hints = build(story, disc.world_rects())
        data, stages = pack(hints), pack_stages(hints)
        for name, content in (('', data), ('_stages', stages)):
            with open(f'{out_dir}/hints_disc{number}{name}.bin', 'wb') as fh:
                fh.write(content)
        write_tables(hints, out_dir, number)
        found = check(data, stages)
        problems += [f'disc {number}: {p}' for p in found]
        lines.append(f'disc {number}: {len(story)} maps ({len(debug)} test menus left out)')
        lines += summary(hints, story)
        steps, goals, exits, routes = unpack(data)
        fixed = HEADER.size + STEP.size * len(steps) + GOAL.size * len(goals) + EXIT.size * len(exits)
        row = 2 * len(routes[0]) if routes else 0
        lines.append(f'  hints_disc{number}.bin: {len(data)} bytes ({len(zlib.compress(data, 9))} deflated); '
                     f'{fixed} before the route rows, {len(steps)} rows of {row}, '
                     f'{len(set(routes))} distinct; {len(exits)} exit records')
        lines.append(f'  hints_disc{number}_stages.bin: {len(stages)} bytes, {len(hints.stages)} stages of '
                     f'{len({s[0] for s in hints.stages})} steps')
        lines.append(f'  self-check: {len(found)} problems')
    text = '\n'.join(lines) + '\n'
    with open(f'{out_dir}/hints_summary.txt', 'w') as fh:
        fh.write(text)
    return text, problems
