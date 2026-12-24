"""Tests of the field script disassembler. All bytecode here is made up; the disc-wide
self-check runs only where disc images are present.

    make field-scripts-test
"""

import glob
import os
import struct
import unittest

import gen_field_opcodes
from psx import field, field_analysis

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
    def test_every_routine_of_every_map_stays_in_sync(self):
        discs = [field.Disc(path) for path in disc_images()]
        for disc in discs:
            self.addCleanup(disc.close)
        _, counts = field_analysis.load(discs)
        for count in counts:
            self.assertEqual(count['unexplained'], 0)


if __name__ == '__main__':
    unittest.main()
