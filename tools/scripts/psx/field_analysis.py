"""Static reports over the field scripts of one or more discs, for the route hint and
voice acting studies (tools/scripts/field_scripts.py report).

Everything written holds game data and belongs under build/. The summary holds only
counts.
"""

import collections
import hashlib
import struct

from psx import field

SCENARIO_VAR = 0  # SCRIPT_VAR_SCENARIO_FLAG
NO_MAP = 0x7FFF  # FIELD_MAP_NUM_NONE
# Test menus: map 0 (FieldMainLoop's debug button chord loads it) and any map that
# warps to this many others; no story map comes near it
DEBUG_MAP = 0
DEBUG_HUB_DESTINATIONS = 20

# FIELD_SCRIPT_VM_COND_*: does `a OP b` hold (the branch then falls through)
CONDITIONS = (
    lambda a, b: a == b, lambda a, b: a != b, lambda a, b: a > b, lambda a, b: a < b,
    lambda a, b: a >= b, lambda a, b: a <= b, lambda a, b: a & b != 0, lambda a, b: a != b,
    lambda a, b: a | b != 0, lambda a, b: a & b != 0, lambda a, b: ~a & b != 0,
)

# opcode -> offset of the operand naming the destination map
EXITS = {0x98: 1, 0x12: 1, 0xEA: 2, 0x47: 2, 0x56: 1, 0xFE84: 5, 0xFECF: 1}
STATE_CHANGE = 0xFE83
# opcode -> offset of the dialog id; D4 and FC name an actor at offset 1
TEXT_BOXES = {0x03: 1, 0xD2: 1, 0xD3: 1, 0xD4: 2, 0xF5: 1, 0xFC: 2}
EXPLICIT_ACTOR_BOXES = (0xD4, 0xFC)
SET_FACE = (0xFE0D, 0xFC)
START_SCRIPT = (0x07, 0x08, 0x09)


class Map:
    zones = ()  # (x, z) centre of each trigger zone
    spawns = ()  # (x, z, rotation y) each actor starts at
    floor = ()  # walkable triangles, ((x, z), (x, z), (x, z))

    def __init__(self, disc, map_num, data):
        self.discs = [disc]
        self.num = map_num
        self.scripts = field.Scripts(field.section(data, 'scripts'))
        self.dialogs = field.dialog_strings(field.section(data, 'dialogs'))
        self.zones = field.zones(field.section(data, 'triggers'))
        self.spawns = field.spawns(data)
        self.floor = field.floor(field.section(data, 'walkmesh'))
        self.routines, self.insns, self.problems = field.disassemble(self.scripts)
        self._guards = {}
        # who holds each instruction, and who starts each routine
        self.owners = collections.defaultdict(list)
        self.starts = collections.defaultdict(list)
        for key, pcs in self.routines.items():
            for pc in pcs:
                self.owners[pc].append(key)
                insn = self.insns.get(pc)
                if insn and insn.opcode in START_SCRIPT:
                    target = operand(insn, 1)[2]
                    if target == 0xFB:  # FIELD_SCRIPT_ACTOR_SELF
                        target = key[0]
                    self.starts[target, operand(insn, 2)[2] & 0x1F].append((key, pc))

    def guards(self, key, pc):
        """The (branch pc, successor) pairs every path from the routine's entry to pc takes."""
        if (key, pc) not in self._guards:
            entry = self.scripts.routines[key[0]][key[1]]
            found = []
            for branch_pc in self.routines[key]:
                branch = self.insns.get(branch_pc)
                if branch is None or branch.flow not in ('branch', 'call', 'switch'):
                    continue
                if branch.flow == 'call' and branch.opcode not in (0x0A, 0xCC):
                    continue  # an unconditional call
                edges = [branch.target] if branch.flow == 'call' else set(branch.successors)
                if branch.flow != 'call' and len(edges) < 2:
                    continue
                for successor in edges:
                    if not self._reaches(entry, pc, (branch_pc, successor)):
                        found.append((branch_pc, successor))
            self._guards[key, pc] = found
        return self._guards[key, pc]

    def _reaches(self, entry, goal, without):
        seen, pending = set(), [entry]
        while pending:
            pc = pending.pop()
            if pc == goal:
                return True
            if pc in seen or pc not in self.insns:
                continue
            seen.add(pc)
            pending += [s for s in self.insns[pc].successors if (pc, s) != without]
        return False

    def conditions(self, key, pc, callers=True):
        """The described guards of pc in one routine, plus (for a routine other scripts
        start) those every start site shares."""
        own = {self.describe(*g) for g in self.guards(key, pc)}
        if callers and key[1] >= len(field.ROUTINE_NAMES) and self.starts.get(key):
            shared = None
            for caller, site in self.starts[key]:
                there = {self.describe(*g) for g in self.guards(caller, site)}
                shared = there if shared is None else shared & there
            own |= shared
        return own

    def site_conditions(self, pc, callers=True):
        """What guards pc in every routine that holds it."""
        shared = None
        for key in self.owners[pc]:
            there = self.conditions(key, pc, callers)
            shared = there if shared is None else shared & there
        return shared or set()

    def describe(self, branch_pc, successor):
        """('flag', test, value, taken) for a comparison of the scenario flag with a
        constant, else (kind, detail, None, taken)."""
        insn = self.insns[branch_pc]
        taken = successor == branch_pc + insn.length  # the condition held
        if insn.opcode in (0x84, 0x85, 0x86):
            value = operand(insn, 1)
            if value[1] == 'imm':
                test = {0x84: 3, 0x85: 2, 0x86: 0}[insn.opcode]  # <, >, ==
                return ('flag', test, value[2], taken)
            return ('flag_var', insn.name, None, taken)
        if insn.opcode == 0x02:
            a, b, cond = operand(insn, 1), operand(insn, 3), operand(insn, 5)[2] & 0xF
            if cond < len(CONDITIONS):
                if a[1] == 'var' and a[2] >> 1 == SCENARIO_VAR and b[1] == 'imm':
                    return ('flag', cond, b[2], taken)
                if b[1] == 'var' and b[2] >> 1 == SCENARIO_VAR and a[1] == 'imm':
                    swapped = {2: 3, 3: 2, 4: 5, 5: 4}.get(cond, cond)
                    return ('flag', swapped, a[2], taken)
            names = tuple(o[2] >> 1 for o in (a, b) if o[1] == 'var')
            return ('var', names, None, taken)
        if insn.opcode == 0xFB:
            return ('var', (operand(insn, 1)[2] >> 4 >> 1,), None, taken)
        return ('other', insn.name, None, taken)


def operand(insn, offset):
    for o in insn.operands:
        if o[0] == offset:
            return o
    raise KeyError((insn.name, offset))


def satisfies(conditions, value):
    return all(CONDITIONS[test](value, constant) == taken
               for kind, test, constant, taken in conditions if kind == 'flag')


def load(discs):
    """(maps, per-disc counts). A map that is the same on both discs appears once."""
    maps, by_content, counts = [], {}, []
    for number, disc in enumerate(discs, 1):
        count = collections.Counter()
        for map_num in disc.maps():
            data = disc.scene(map_num)
            digest = (map_num, hashlib.sha256(field.section(data, 'scripts')
                                              + field.section(data, 'dialogs')
                                              + field.section(data, 'triggers')
                                              + field.section(data, 'walkmesh')
                                              + repr(field.spawns(data)).encode()).hexdigest())
            if digest not in by_content:
                by_content[digest] = Map(number, map_num, data)
                maps.append(by_content[digest])
            else:
                by_content[digest].discs.append(number)
            m = by_content[digest]
            count.update(maps=1, actors=m.scripts.actors, routines=len(m.routines), instructions=len(m.insns),
                         bytecode_bytes=len(m.scripts.code),
                         covered_bytes=sum(i.length for i in m.insns.values()), problems=len(m.problems),
                         maps_with_problems=bool(m.problems),
                         unexplained=sum((map_num, p) not in field.KNOWN_PROBLEMS for p in m.problems))
        counts.append(count)
    return maps, counts


def writes_of(insn):
    """Byte addresses (or 'computed') of the script variables an instruction writes."""
    for kind, value in insn.writes:
        if kind == 'var':
            yield value
        elif kind == 'operand':
            yield operand(insn, value)[2]
        elif kind == 'bitvar':
            yield operand(insn, value)[2] >> 4
        else:
            yield 'computed'


def written_value(insn):
    """The constant an instruction stores, or None with a description of the expression."""
    if insn.opcode == 0x36:
        return 1, '1'
    if insn.opcode == 0x37:
        return 0, '0'
    offset = {0x87: 1, 0x35: 3}.get(insn.opcode)
    if offset:
        value = operand(insn, offset)
        if value[1] == 'imm':
            return value[2], str(value[2])
        return None, field.format_operand(value)
    return None, f'{insn.name}({", ".join(field.format_operand(o) for o in insn.operands)})'


def flag_writes(maps):
    """[(map, pc, value or None, expression)]"""
    result = []
    for m in maps:
        for pc, insn in sorted(m.insns.items()):
            if any(a != 'computed' and a >> 1 == SCENARIO_VAR for a in writes_of(insn)):
                result.append((m, pc, *written_value(insn)))
    return result


def exits(maps):
    """[(map, pc, insn, destination)] with destination a number, ('variable', address),
    or None for FE84 without a map."""
    result = []
    for m in maps:
        for pc, insn in sorted(m.insns.items()):
            if insn.opcode not in EXITS:
                continue
            o = operand(insn, EXITS[insn.opcode])
            if o[1] == 'var':
                result.append((m, pc, insn, ('variable', o[2])))
            elif not (insn.opcode == 0xFE84 and o[2] == NO_MAP):
                result.append((m, pc, insn, o[2] & 0xFFFF))
    return result


def debug_maps(maps):
    destinations = collections.defaultdict(set)
    for m, _, _, destination in exits(maps):
        if not isinstance(destination, tuple):
            destinations[m.num].add(node(destination))
    return {DEBUG_MAP} | {num for num, found in destinations.items() if len(found) >= DEBUG_HUB_DESTINATIONS}


def tests_flag(m, pc):
    """Does this instruction branch on the scenario flag?"""
    insn = m.insns[pc]
    return insn.flow == 'branch' and m.describe(pc, pc + insn.length)[0].startswith('flag')


def node(destination):
    number = destination & field.WORLD_MAP_NUM_MASK
    return 'world' if number >= field.WORLD_FIRST_MAP_NUM else destination & field.MAP_NUM_MASK


def routine_label(routine):
    return field.ROUTINE_NAMES[routine] if routine < len(field.ROUTINE_NAMES) else str(routine)


def owners_text(m, pc):
    return ' '.join(f'{a}:{routine_label(r)}' for a, r in m.owners[pc])


def guard_text(conditions):
    out = []
    for kind, detail, constant, taken in sorted(conditions, key=repr):
        no = '' if taken else 'not '
        if kind == 'flag':
            symbol = ('==', '!=', '>', '<', '>=', '<=', '&', '!=', '|', '&', '~&')[detail]
            out.append(f'{no}flag{symbol}{constant}')
        elif kind == 'var':
            out.append(f'{no}var[{",".join(f"{v * 2:#x}" for v in detail)}]')
        else:
            out.append(no + str(detail))
    return '; '.join(out)


class Report:
    def __init__(self, out_dir):
        self.out_dir = out_dir
        self.lines = []
        self.suffix = ''  # of table names, for a second pass over a subset

    def say(self, text):
        self.lines.append(text)

    def table(self, name, header, rows):
        stem, extension = name.split('.')
        with open(f'{self.out_dir}/{stem}{self.suffix}.{extension}', 'w') as fh:
            for row in (header, *rows):
                fh.write('\t'.join(map(str, row)) + '\n')


def report_flag_writes(report, maps):
    writes = flag_writes(maps)
    constant = [w for w in writes if w[2] is not None]
    values = collections.defaultdict(set)
    for m, _, value, _ in constant:
        values[value].add(m.num)
    order = collections.Counter()
    for m, pc, value, _ in constant:
        conditions = m.site_conditions(pc)
        if not any(c[0] == 'flag' for c in conditions):
            order['unguarded'] += 1
            continue
        possible = [n for n in range(0, 0x800) if satisfies(conditions, n)]
        if not possible:
            order['contradictory'] += 1
        elif max(possible) < value:
            order['raises'] += 1
        elif min(possible) > value:
            order['lowers'] += 1
        elif possible == [value]:
            order['rewrites'] += 1
        else:
            order['guard allows both sides'] += 1
    report.table('flag_writes.tsv', ('map', 'discs', 'pc', 'routines', 'value', 'guards'),
                 [(m.num, m.discs, f'{pc:04X}', owners_text(m, pc), text, guard_text(m.site_conditions(pc)))
                  for m, pc, _, text in writes])
    by_opcode = collections.Counter(m.insns[pc].name for m, pc, _, _ in writes)
    report.say('(a) writes of script variable 0')
    report.say(f'  sites {len(writes)} ({len(constant)} constant), maps writing {len({w[0].num for w in writes})}, '
               f'by instruction {dict(by_opcode.most_common())}')
    if values:
        report.say(f'  distinct constants {len(values)}, range {min(values)}..{max(values)}, written in one map '
                   f'{sum(len(v) == 1 for v in values.values())}, in several '
                   f'{sum(len(v) > 1 for v in values.values())}')
    report.say(f'  order proven by guards (with start-site guards): {dict(order)}')
    tested = {m.num: [pc for pc in m.insns if tests_flag(m, pc)] for m in maps}
    near = collections.Counter()
    for m, pc, _, _ in constant:
        actors = {a for a, _ in m.owners[pc]}
        near['actor tests the flag somewhere'] += any(o[0] in actors for q in tested[m.num] for o in m.owners[q])
        near['map tests the flag somewhere'] += bool(tested[m.num])
    report.say(f'  of {len(constant)} constant writes: {dict(near)}')
    return writes


def report_exits(report, maps):
    found = exits(maps)
    constants = collections.defaultdict(set)  # (map, address) -> constants assigned to it
    for m in maps:
        for insn in m.insns.values():
            if insn.opcode in (0x35, 0x36, 0x37):
                value = written_value(insn)[0]
                if value is not None:
                    constants[m.num, operand(insn, 1)[2]].add(value)
    stats = collections.Counter()
    tested = collections.Counter()
    rows = []
    for m, pc, insn, destination in found:
        direct = m.site_conditions(pc, callers=False)
        conditions = m.site_conditions(pc)
        stats['total'] += 1
        stats[insn.name] += 1
        if isinstance(destination, tuple):
            stats['variable'] += 1
            stats['variable, constants assigned in the map'] += bool(constants[m.num, destination[1]])
            text = f'var[{destination[1]:#x}]'
        else:
            stats['resolved'] += 1
            text = node(destination)
        stats['guarded by the flag (routine)'] += any(c[0].startswith('flag') for c in direct)
        stats['guarded by the flag (with start sites)'] += any(c[0].startswith('flag') for c in conditions)
        stats['guarded by anything'] += bool(conditions)
        kinds = {'scenario flag' if c[0].startswith('flag') else 'variable' if c[0] == 'var' else c[1]
                 for c in conditions}
        tested.update(kinds)
        for key in {r for _, r in m.owners[pc]}:
            stats[f'in routine {key if key < 4 else "4+"}'] += 1
        rows.append((m.num, m.discs, f'{pc:04X}', insn.name, owners_text(m, pc), text, guard_text(conditions)))
    report.table('exits.tsv', ('map', 'discs', 'pc', 'instruction', 'routines', 'destination', 'guards'), rows)
    per_map = len(found) / len(maps)
    report.say('(b) map-leaving instructions')
    report.say(f'  {stats["total"]} sites in {len({f[0].num for f in found})} maps of {len({m.num for m in maps})}, '
               f'{per_map:.1f} per map file')
    report.say(f'  {dict(stats)}')
    report.say(f'  guard kinds (sites): {dict(tested.most_common(12))}')
    report.say(f'  game state changes (FE83): {sum(i.opcode == STATE_CHANGE for m in maps for i in m.insns.values())}')
    return found


def report_graph(report, maps, found, discs):
    nodes = {m.num for m in maps} | {'world'}
    edges = collections.defaultdict(set)
    missing = set()
    for m, _, _, destination in found:
        if isinstance(destination, tuple):
            continue
        target = node(destination)
        if target not in nodes:
            missing.add(target)
        elif target != m.num:
            edges[m.num].add(target)
    files = 0
    for disc in discs:
        count, targets = disc.world_entrances()
        files += count
        for target in targets:
            if target & field.MAP_NUM_MASK in nodes and any(m.num == target & field.MAP_NUM_MASK for m in maps):
                edges['world'].add(target & field.MAP_NUM_MASK)

    def reach(starts):
        seen, pending = set(), list(starts)
        while pending:
            n = pending.pop()
            if n not in seen:
                seen.add(n)
                pending += edges.get(n, ())
        return seen

    incoming = {t for targets in edges.values() for t in targets}
    variable = {m.num for m, _, _, d in found if isinstance(d, tuple)}
    report.table('graph.tsv', ('from', 'to'),
                 [(a, b) for a in sorted(edges, key=str) for b in sorted(edges[a], key=str)])
    report.say('(c) map graph')
    report.say(f'  nodes {len(nodes)} (world map as one), edges {sum(map(len, edges.values()))}, world map data files '
               f'{files}, world entrance maps {len(edges["world"])}, destinations with no scene file {len(missing)}')
    report.say(f'  no incoming edge {len(nodes - incoming)}; no outgoing edge {len([n for n in nodes if not edges.get(n)])}; '
               f'maps with a variable destination {len(variable)}')
    reached = {n: reach([n]) for n in nodes}
    component = max((sum(n in reached[other] for other in reached[n]) for n in nodes), default=0)
    best = max(nodes, key=lambda n: len(reached[n]))
    report.say(f'  reachable from the world map: {len(reached["world"])}; from the best single map: {len(reached[best])}; '
               f'largest set all reachable from each other: {component}')
    return edges


def distance(edges, starts, goals):
    """Fewest map changes from any of starts to any of goals, or None."""
    seen, frontier, steps = set(starts), list(starts), 0
    while frontier:
        if any(n in goals for n in frontier):
            return steps
        frontier = [t for n in frontier for t in edges.get(n, ()) if t not in seen and not seen.add(t)]
        steps += 1
    return None


def report_next_step(report, maps, writes, edges):
    constant = [(m, pc, v, m.site_conditions(pc)) for m, pc, v, _ in writes if v is not None]
    values = sorted({0} | {w[2] for w in constant})
    next_value, guarded = collections.Counter(), collections.Counter()
    guarded_maps = collections.Counter()
    rows = []

    def bucket(n):
        return 'none' if not n else 'one' if n == 1 else 'several'

    for n, following in zip(values, values[1:]):
        sites = [(m, pc) for m, pc, v, _ in constant if v == following]
        next_value[bucket(len({(m.num, pc) for m, pc in sites})), bucket(len({m.num for m, _ in sites}))] += 1
        # writers of a greater value whose own flag tests admit this value
        admitted = [(m, pc, v) for m, pc, v, c in constant
                    if v > n and any(k[0] == 'flag' for k in c) and satisfies(c, n)]
        guarded[bucket(len({(m.num, pc) for m, pc, _ in admitted}))] += 1
        guarded_maps[bucket(len({m.num for m, _, _ in admitted}))] += 1
        rows.append((n, following, ' '.join(f'{m.num}:{pc:04X}' for m, pc in sites),
                     ' '.join(f'{m.num}:{pc:04X}={v}' for m, pc, v in admitted)))
    writers = {v: {m.num for m, _, w, _ in constant if w == v} for v in values[1:]}
    hops = [distance(edges, writers[a], writers[b]) for a, b in zip(values[1:], values[2:])]
    reached = sorted(h for h in hops if h is not None)
    report.table('next_step.tsv', ('flag', 'next value', 'writers of the next value', 'flag-guarded writers of more'), rows)
    report.say('(d) next step for each flag value below the maximum')
    report.say(f'  values {len(values) - 1}; writers of the next larger constant, as (sites, maps): {dict(next_value)}')
    report.say(f'  writers of any larger value whose flag tests admit the current one: sites {dict(guarded)}, '
               f'maps {dict(guarded_maps)}')
    gaps = collections.Counter(min(b - a, 10) for a, b in zip(values, values[1:]))
    report.say(f'  steps between successive written values (10 = 10 or more): {dict(sorted(gaps.items()))}')
    if reached:
        everywhere = [distance(edges, writers[a], writers[b])
                      for i, a in enumerate(values[1:]) for b in values[1 + (i + 37) % (len(values) - 1):][:1]]
        other = sorted(h for h in everywhere if h is not None)
        report.say(f'  map changes from the writer of a value to the writer of the next: median {reached[len(reached) // 2]}, '
                   f'90th percentile {reached[len(reached) * 9 // 10]}, same map {reached.count(0)}, no path '
                   f'{len(hops) - len(reached)} of {len(hops)} (writers 37 values apart: median '
                   f'{other[len(other) // 2] if other else None})')


def report_dialogue(report, maps, lead_byte):
    totals = collections.Counter()
    speakers = collections.Counter()
    unique_strings, unique_pages = {}, {}
    rows = []
    for m in maps:
        has_face = collections.defaultdict(bool)
        for (actor, _), pcs in m.routines.items():
            has_face[actor] |= any(m.insns[pc].opcode in SET_FACE for pc in pcs if pc in m.insns)
        pages = [field.split_pages(s, lead_byte) for s in m.dialogs]
        opened = set()
        for pc, insn in sorted(m.insns.items()):
            if insn.opcode not in TEXT_BOXES:
                continue
            dialog = operand(insn, TEXT_BOXES[insn.opcode])[2]
            for actor, routine in m.owners[pc]:
                rows.append((m.num, m.discs, f'{pc:04X}', actor, routine_label(routine), insn.name, dialog))
            opened.add(dialog)
            how = []
            if insn.opcode in EXPLICIT_ACTOR_BOXES:
                how = 'explicit actor'
                target = operand(insn, 1)[2]
                if target < m.scripts.actors:
                    speakers['explicit actor: a fixed actor index'] += len(m.discs)
                    speakers['explicit actor: ... which has a face set by script'] += len(m.discs) * has_face[target]
                else:
                    speakers['explicit actor: self or a party slot'] += len(m.discs)
            elif any(has_face[actor] for actor, _ in m.owners[pc]):
                how = 'own actor with a face set by script'
            else:
                how = 'neither'
            # once per disc the map is on
            speakers[how] += len(m.discs)
            speakers['openings'] += len(m.discs)
            speakers['unique openings'] += 1
            speakers['dialog id out of range'] += dialog >= len(m.dialogs)
        for disc in m.discs:
            totals['maps with dialogue'] += bool(any(pages))
            totals['dialog strings'] += len(m.dialogs)
            totals['page segments'] += sum(map(len, pages))
            totals['glyphs'] += sum(g for p in pages for g, _ in p)
        totals['dialog ids opened (per map file)'] += len(opened)
        totals['strings no script opens (per map file)'] += len(set(range(len(m.dialogs))) - opened)
        for p in pages:
            if p:
                unique_strings[b'\x02'.join(b for _, b in p)] = sum(g for g, _ in p)
            for glyphs, body in p:
                unique_pages[body] = glyphs
    report.table('dialogue.tsv', ('map', 'discs', 'pc', 'actor', 'routine', 'instruction', 'dialog'), rows)
    report.say('(e) dialogue (summed over the discs; "unique" drops repeats across maps and discs)')
    report.say(f'  {dict(totals)}')
    report.say(f'  unique: strings {len(unique_strings)} ({sum(unique_strings.values())} glyphs), page segments '
               f'{len(unique_pages)} ({sum(unique_pages.values())} glyphs)')
    report.say(f'  openings: {dict(speakers)}')


def analyse(report, maps, discs, lead_byte):
    writes = report_flag_writes(report, maps)
    found = report_exits(report, maps)
    edges = report_graph(report, maps, found, discs)
    report_next_step(report, maps, writes, edges)
    report_dialogue(report, maps, lead_byte)


def run(discs, out_dir):
    """Write the reports for `discs` (field.Disc) to out_dir; returns the summary text."""
    maps, counts = load(discs)
    report = Report(out_dir)
    for number, count in enumerate(counts, 1):
        report.say(f'disc {number}: {dict(count)}')
    report.say(f'distinct map files over the discs: {len(maps)} ({len({m.num for m in maps})} map numbers)')
    lead_byte = discs[0].font_lead_byte()
    debug = debug_maps(maps)
    report.say(f'== all maps')
    analyse(report, maps, discs, lead_byte)
    report.say(f'== without the {len(debug)} test-menu maps (tables *_story.tsv)')
    report.suffix = '_story'
    analyse(report, [m for m in maps if m.num not in debug], discs, lead_byte)
    text = '\n'.join(report.lines) + '\n'
    with open(f'{out_dir}/summary.txt', 'w') as fh:
        fh.write(text)
    return text
