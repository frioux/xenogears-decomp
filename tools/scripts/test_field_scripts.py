"""Tests of the field script disassembler. All bytecode here is made up; the disc-wide
self-check runs only where disc images are present.

    make field-scripts-test
"""

import glob
import os
import struct
import unittest

import gen_field_opcodes
from psx import field, field_analysis, field_hints

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def word(value):
    return struct.pack('<H', value)


def scripts(code, *routines):
    """A scripts section of one actor whose first routines start at the given offsets."""
    offsets = list(routines) + [routines[0]] * (field.ROUTINES_PER_ACTOR - len(routines))
    data = bytes(0x80) + struct.pack('<I', 1) + struct.pack(f'<{len(offsets)}H', *offsets) + bytes(code)
    return field.Scripts(data)


def synthetic_map(code, *routines):
    """A field_analysis.Map without a scene file."""
    m = field_analysis.Map.__new__(field_analysis.Map)
    m.discs, m.num, m.scripts, m.dialogs, m._guards = [1], 0, scripts(code, *routines), [], {}
    m.routines, m.insns, m.problems = field.disassemble(m.scripts)
    m.owners = {pc: [k for k, pcs in m.routines.items() if pc in pcs] for pc in m.insns}
    m.starts = {}
    return m


class Table(unittest.TestCase):
    def test_table_matches_the_handlers(self):
        with open(gen_field_opcodes.OUTPUT) as fh:
            self.assertEqual(fh.read(), gen_field_opcodes.render(gen_field_opcodes.build()),
                             'run tools/scripts/gen_field_opcodes.py')


class Decode(unittest.TestCase):
    def test_argument_is_immediate_or_variable(self):
        insn = field.decode(b'\x87' + word(0x8000 | 12), 0)
        self.assertEqual((insn.length, insn.operands), (3, [(1, 'imm', 12, None)]))
        self.assertEqual(field.decode(b'\x87' + word(0x40), 0).operands, [(1, 'var', 0x40, None)])

    def test_flag_byte_selects_immediates(self):
        insn = field.decode(b'\x35' + word(0x20) + word(0xFFFF) + b'\x40', 0)
        self.assertEqual(insn.operands[1], (3, 'imm', -1, None))
        insn = field.decode(b'\x35' + word(0x20) + word(0x30) + b'\x00', 0)
        self.assertEqual(insn.operands[1], (3, 'var', 0x30, None))

    def test_conditional_jump(self):
        insn = field.decode(b'\x02' + word(0) + word(5) + b'\x42' + word(0x20), 0)
        self.assertEqual((insn.length, insn.target, insn.successors), (8, 0x20, (8, 0x20)))
        self.assertEqual([o[1:3] for o in insn.operands], [('var', 0), ('imm', 5), ('cond', 0x42)])

    def test_prefixed_instruction_counts_the_prefix(self):
        insn = field.decode(b'\xfe\x0d' + word(0x8002), 0)
        self.assertEqual((insn.opcode, insn.name, insn.length), (0xFE0D, 'SetActorFaceId', 4))

    def test_length_depends_on_a_byte(self):
        self.assertEqual(field.decode(b'\x57\x00' + bytes(9), 0).length, 11)
        self.assertEqual(field.decode(b'\x57\x03', 0).length, 2)
        self.assertEqual(field.decode(b'\xfe\x27\x00\x00\x80', 0).length, 5)
        self.assertEqual(field.decode(b'\xfe\x27\x02', 0).length, 3)

    def test_skip_over_a_jump_table(self):
        code = b'\xa6' + word(0x40) + b'\x01' + word(9) + b'\x01' + word(10) + b'\x00\x00'
        self.assertEqual(field.decode(code, 0).successors, (3, 6))
        self.assertEqual(field.decode(b'\xa6' + word(0x8001) + bytes(8), 0).successors, (6,))

    def test_errors(self):
        for code in (b'\xfe\xf0', b'\x98\x00'):
            with self.assertRaises(field.DecodeError):
                field.decode(code, 0)


class Disassemble(unittest.TestCase):
    def test_follows_calls_and_branches(self):
        # 0 call 7, 3 jmp 6, 6 end, 7 return
        code = b'\x05' + word(7) + b'\x01' + word(6) + b'\x00\x0d'
        routines, insns, problems = field.disassemble(scripts(code, 0))
        self.assertEqual((sorted(insns), routines[0, 0], problems), ([0, 3, 6, 7], [0, 3, 6, 7], []))

    def test_reports_a_jump_into_an_instruction(self):
        code = b'\x02' + word(0) + word(0) + b'\x00' + word(2) + b'\x00'
        self.assertIn('instruction at 0x0002 starts inside the one before it',
                      field.disassemble(scripts(code, 0))[2])

    def test_reports_leaving_the_bytecode(self):
        self.assertEqual(field.disassemble(scripts(b'\x01' + word(99), 0))[2],
                         ['target 0x0063 outside the bytecode'])

    def test_leading_block_is_not_a_routine(self):
        routines = field.disassemble(scripts(b'\xff\x00', 1, 0))[0]
        self.assertIn((0, 0), routines)
        self.assertNotIn((0, 1), routines)


class Analysis(unittest.TestCase):
    def test_exit_guarded_by_the_scenario_flag(self):
        # 0: if flag == 7 else -> 10; 5: change map 3; 10: end
        code = (b'\x86' + word(0x8007) + word(10) + b'\x98' + word(0x8003) + word(0x8000) + b'\x00')
        m = synthetic_map(code, 0)
        [(_, pc, _, destination)] = field_analysis.exits([m])
        self.assertEqual((pc, destination), (5, 3))
        conditions = m.site_conditions(pc)
        self.assertEqual(conditions, {('flag', 0, 7, True)})
        self.assertTrue(field_analysis.satisfies(conditions, 7))
        self.assertFalse(field_analysis.satisfies(conditions, 8))

    def test_flag_write(self):
        m = synthetic_map(b'\x87' + word(0x8005) + b'\x36' + word(0x20) + b'\x00', 0)
        self.assertEqual([(pc, value) for _, pc, value, _ in field_analysis.flag_writes([m])], [(0, 5)])


def actors_map(code, *actors, num=0, zones=(), spawns=()):
    """A synthetic map of several actors; each actor is {routine: offset}, and a routine
    it does not name is the END at offset 0 of `code`."""
    table = b''.join(struct.pack(f'<{field.ROUTINES_PER_ACTOR}H',
                                 *(a.get(r, 0) for r in range(field.ROUTINES_PER_ACTOR))) for a in actors)
    m = field_analysis.Map.__new__(field_analysis.Map)
    m.discs, m.num, m.dialogs, m._guards, m.zones, m.spawns = [1], num, [], {}, zones, spawns
    m.scripts = field.Scripts(bytes(0x80) + struct.pack('<I', len(actors)) + table + bytes(code))
    m.routines, m.insns, m.problems = field.disassemble(m.scripts)
    m.owners = {pc: [k for k, pcs in m.routines.items() if pc in pcs] for pc in m.insns}
    m.starts = {}
    for key, pcs in m.routines.items():
        for pc in pcs:
            insn = m.insns[pc]
            if insn.opcode in field_analysis.START_SCRIPT:
                target = field_analysis.operand(insn, 1)[2]
                routine = field_analysis.operand(insn, 2)[2] & 0x1F
                m.starts.setdefault((target, routine), []).append((key, pc))
    return m


def set_flag(value):
    return b'\x87' + word(0x8000 | value)


def place(x, z):
    """MoveActorToIndirectPosition with both coordinates immediate."""
    return b'\x19' + word(x & 0xFFFF) + word(z & 0xFFFF) + b'\xc0'


class Hints(unittest.TestCase):
    def triggers(self, m, pc, flag=0):
        return field_hints.World([m]).trace(m.num, pc, flag)

    def test_talk_to_a_placed_actor(self):
        # 0: end; 1: init places; 8: talk writes the flag
        code = b'\x00' + place(10, -20) + b'\x00' + set_flag(5) + b'\x00'
        [t] = self.triggers(actors_map(code, {}, {0: 1, 2: 8}), 8)
        self.assertEqual((t.kind, t.actor, t.pos), ('talk', 1, (10, -20)))

    def test_spawn_position_and_door_offset(self):
        # the init only offsets the contact point from the facing (rotation 0: -36 in z)
        code = b'\x00' + b'\x46\x00' + set_flag(5) + b'\x00'
        m = actors_map(code, {}, {0: 1, 3: 3}, spawns=((0, 0, 0), (100, 200, 0)))
        [t] = self.triggers(m, 3)
        self.assertEqual((t.kind, t.pos), ('touch', (100, 164)))

    def test_zone_started_routine_and_flag_guard(self):
        # 1: update: if in zone 1 start actor 1's routine 4; 9: that routine writes the flag
        update = b'\xcb\x01' + word(8) + b'\x07\x01\x04' + b'\x00' + b'\x00'
        code = b'\x00' + update + set_flag(5) + b'\x00'
        m = actors_map(code, {1: 1}, {4: 10}, zones=((0, 0), (7, 9)))
        [t] = self.triggers(m, 10)
        self.assertEqual((t.kind, t.pos, t.actor), ('zone', (7, 9), 0))

    def test_flag_contradiction(self):
        # 1: if flag == 7 (else end) write 8
        code = b'\x00' + b'\x86' + word(0x8007) + word(9) + set_flag(8) + b'\x00'
        m = actors_map(code, {1: 1})
        self.assertEqual(self.triggers(m, 6, flag=3), [])
        self.assertEqual([t.kind for t in self.triggers(m, 6, flag=7)], ['automatic'])

    def test_variable_prerequisite_is_the_next_thing_to_do(self):
        # actor 1's update writes the flag once var[0x400] is 1, which actor 2's talk sets
        update = b'\x02' + word(0x400) + word(1) + b'\x40' + word(12) + set_flag(5) + b'\x00'
        code = b'\x00' + update + place(3, 4) + b'\x00' + b'\x36' + word(0x400) + b'\x00'
        m = actors_map(code, {}, {1: 1}, {0: 13, 2: 20})
        [t] = self.triggers(m, 9)
        self.assertEqual((t.kind, t.actor, t.pos, t.depth), ('talk', 2, (3, 4), 1))

    def test_route_prefers_a_door_and_the_table_arrives(self):
        edges = {1: [(1, 3, 'scripted'), (0, 2, 'door')], 2: [(0, 3, 'door 2')]}
        self.assertEqual(field_hints.next_hops(edges, {3}), {1: 'door', 2: 'door 2'})

    def test_crossing_a_line_is_pointed_at_on_the_floor(self):
        # 1: update: if z (var 0x20) < 80 write the flag. The floor is two squares side by
        # side, x 0..100 and 100..400, z 0..200
        square = lambda left, right: [((left, 0), (right, 0), (right, 200)), ((left, 0), (right, 200), (left, 200))]
        code = b'\x00' + b'\x02' + word(0x20) + word(80) + b'\x43' + word(12) + set_flag(5) + b'\x00'
        m = actors_map(code, {1: 1})
        m.floor = square(0, 100) + square(100, 400)
        [t] = self.triggers(m, 9)
        self.assertEqual(t.kind, 'zone')
        x, z = t.pos
        self.assertTrue(80 - field_hints.PAST <= z < 80 and 0 <= x <= 400, t.pos)

    def test_floor_within(self):
        floor = [((0, 0), (10, 0), (0, 10)), ((500, 0), (800, 0), (500, 300))]
        self.assertEqual(field_hints.interval([(3, 80, True)]), (None, 79))
        self.assertEqual(field_hints.interval([(2, -5, False), (3, -20, False)]), (-20, -5))
        # the wider stretch of floor past the line, not the space between the two
        x, z = field_hints.floor_within(floor, (None, None), (None, 79), [])
        self.assertTrue(500 <= x <= 800 and 0 <= z <= 79, (x, z))
        self.assertIsNone(field_hints.floor_within(floor, (900, None), (None, None), []))

    def test_table(self):
        door = field_hints.Trigger('zone', 1, 0, (5, -6), False, None, (), 0)
        goal = field_hints.Trigger('talk', 2, 3, None, False, 'why', (), 0)
        hints = field_hints.Hints([(0, 5, {2: goal})], [], [field_hints.Exit(1, None, 2, door)], [{1: 0}], {})
        data = field_hints.pack(hints)
        steps, goals, exits, [row] = field_hints.unpack(data)
        self.assertEqual((steps, goals), ([(0, 5, 0, 1)], [(2, -0x8000, -0x8000, 0, 3)]))
        self.assertEqual(exits, [(1, 2, 5, -6, 2, 0)])
        self.assertEqual(row, (0xFFFF, 0, 0xFFFE, 0xFFFF))
        self.assertEqual(field_hints.check(data), [])
        broken = field_hints.pack(hints._replace(rows=[{1: 0, 0: 0}]))
        self.assertEqual(len(field_hints.check(broken)), 1)

    def test_saved_variable_set_in_another_map_is_a_stage_of_the_step(self):
        # map 1: talking to actor 1 writes the flag only once saved var 0x10 has bit 3, which
        # talking to actor 1 of map 2 sets
        there = actors_map(b'\x00' + place(7, 8) + b'\x00' + b'\x3a' + word(0x60) + word(3) + b'\x40' + b'\x00',
                           {}, {0: 1, 2: 8}, num=2)
        code = b'\x00' + place(1, 2) + b'\x00' + b'\x02' + word(0x60) + word(8) + b'\x46' + word(20) \
            + set_flag(5) + b'\x00' + b'\x00'
        here = actors_map(code, {}, {0: 1, 2: 8}, num=1)
        hints = field_hints.build([here, there], [])
        [(_, _, goals)] = hints.steps
        self.assertEqual(list(goals), [2])
        [(step, done, after, _)] = hints.stages
        self.assertEqual((step, done, list(after)), (0, field_hints.Done(0x60, 6, 8, True, None), [1]))
        data, stages = field_hints.pack(hints), field_hints.pack_stages(hints)
        self.assertEqual(field_hints.check(data, stages), [])
        [record], _ = field_hints.unpack_stages(stages)
        self.assertEqual(record, (0, 0x60, 8, 6, 1, field_hints.ANY_MAP, 1, 1, 2, 0, 1))
        self.assertTrue(field_hints.passes(8, 8, 6, 1))
        self.assertFalse(field_hints.passes(7, 8, 6, 1))

    def test_variable_the_map_sets_on_loading_asks_nothing(self):
        # actor 1's init sets var 0x400; its update writes the flag once that is set, which
        # actor 2's talk would do too
        code = b'\x00' + b'\x36' + word(0x400) + b'\x00' \
            + b'\x02' + word(0x400) + word(1) + b'\x40' + word(17) + set_flag(5) + b'\x00' \
            + place(3, 4) + b'\x00' + b'\x36' + word(0x400) + b'\x00'
        m = actors_map(code, {}, {0: 1, 1: 5}, {0: 18, 2: 25})
        [t] = self.triggers(m, 13)
        self.assertEqual((t.kind, t.actor, t.then), ('automatic', 1, ()))

    def test_variable_the_routine_sets_on_its_first_run_asks_nothing(self):
        # actor 1's update: once var 0x10 has bit 2 it writes the flag, else it sets the bit
        # for the next run; actor 2's talk sets the bit too
        code = b'\x00' + b'\x02' + word(0x60) + word(4) + b'\x46' + word(13) + set_flag(5) + b'\x00' \
            + b'\x3a' + word(0x60) + word(2) + b'\x40' + b'\x00' \
            + place(3, 4) + b'\x00' + b'\x3a' + word(0x60) + word(2) + b'\x40' + b'\x00'
        m = actors_map(code, {}, {1: 1}, {0: 20, 2: 27})
        [t] = self.triggers(m, 9)
        self.assertEqual((t.kind, t.actor, t.then), ('automatic', 1, ()))

    def test_wait_for_the_routines_own_counter_asks_nothing(self):
        # actor 1's update counts var 0x400 up to 3 in a loop, then writes the flag
        code = b'\x00' + b'\x02' + word(0x400) + word(3) + b'\x43' + word(15) \
            + b'\x3c' + word(0x400) + b'\x01' + word(1) + set_flag(5) + b'\x00'
        m = actors_map(code, {}, {1: 1})
        [t] = self.triggers(m, 15)
        self.assertEqual((t.kind, t.then, t.reason), ('automatic', (), None))

    def test_what_the_run_of_the_last_step_leads_to_by_itself(self):
        # map 1's update writes 5 and leaves for map 2, whose update writes 8; map 2 also
        # has an actor whose talk writes 8
        leave = actors_map(b'\x00' + set_flag(5) + b'\x98' + word(0x8002) + word(0x8000) + b'\x00',
                           {}, {1: 1}, num=1)
        there = actors_map(b'\x00' + set_flag(8) + b'\x00' + place(1, 2) + b'\x00' + set_flag(8) + b'\x00',
                           {}, {1: 1}, {0: 5, 2: 12}, num=2)
        world = field_hints.World([leave, there])
        self.assertTrue(world.follows(2, 1, 5))
        self.assertFalse(world.follows(2, 1, 4))
        self.assertFalse(world.follows(2, 12, 5))
        hints = field_hints.build([leave, there], [])
        [_, (flag, value, goals)] = hints.steps
        self.assertEqual((flag, value, goals[2].kind, goals[2].follows), (5, 8, 'automatic', True))

    def test_build(self):
        # map 1 leaves for map 2 through a zone; map 2's actor raises the flag when talked to
        leave = actors_map(b'\x00' + b'\xcb\x00' + word(10) + b'\x98' + word(0x8002) + word(0x8000) + b'\x00',
                           {1: 1}, num=1, zones=((40, 50),))
        there = actors_map(b'\x00' + place(1, 2) + b'\x00' + set_flag(5) + b'\x00', {0: 1, 2: 8}, num=2)
        hints = field_hints.build([leave, there], [])
        [(flag, value, goals)] = hints.steps
        self.assertEqual((flag, value, list(goals)), (0, 5, [2]))
        [row] = hints.rows
        self.assertEqual(hints.exits[row[1]].trigger.pos, (40, 50))
        self.assertEqual(field_hints.check(field_hints.pack(hints)), [])


class Dialog(unittest.TestCase):
    def test_bank(self):
        strings = [b'ab\x00', b'c\x00']
        head = 4 + 2 * len(strings) + 2 * len(strings) + 2
        data = struct.pack('<4H', len(strings) - 1, 0, head, head + 3)
        data += bytes(head - len(data)) + b''.join(strings)
        self.assertEqual([s[:2] for s in field.dialog_strings(data)], [b'ab', b'c\x00'])

    def test_pages_and_glyphs(self):
        # two glyphs (one of two bytes), newline, command, page break, one glyph, stop, end
        string = b'\x20\xf0\x01\x01\x0f\x00\x10\x02\x21\x03\x00'
        self.assertEqual([g for g, _ in field.split_pages(string, 0xF0)], [2, 1])


def disc_images():
    named = os.environ.get('XENOGEARS_DISCS')
    if named:
        return named.split(':')
    return sorted(glob.glob(os.path.join(ROOT, 'disc', '**', '*(Disc [12]).bin'), recursive=True),
                  key=os.path.basename)


class Discs(unittest.TestCase):
    @unittest.skipUnless(disc_images(), 'no disc image')
    def test_hint_tables_arrive_and_place_every_line_trigger(self):
        discs = [field.Disc(path) for path in disc_images()]
        for disc in discs:
            self.addCleanup(disc.close)
        maps, _ = field_analysis.load(discs)
        debug = field_analysis.debug_maps(maps)
        for number, disc in enumerate(discs, 1):
            hints = field_hints.build([m for m in maps if number in m.discs and m.num not in debug],
                                      disc.world_rects())
            self.assertEqual(field_hints.check(field_hints.pack(hints), field_hints.pack_stages(hints)), [])
            triggers = [s.trigger for s in hints.sites] + [e.trigger for e in hints.exits]
            unplaced = [(t.map, t.actor) for t in triggers if t.reason == 'tests one axis of the position']
            self.assertEqual(unplaced, [], f'disc {number}: (map, actor) of triggers with no position')

    @unittest.skipUnless(disc_images(), 'no disc image')
    def test_every_routine_of_every_map_stays_in_sync(self):
        discs = [field.Disc(path) for path in disc_images()]
        for disc in discs:
            self.addCleanup(disc.close)
        _, counts = field_analysis.load(discs)
        for count in counts:
            self.assertEqual(count['unexplained'], 0)


if __name__ == '__main__':
    unittest.main()
