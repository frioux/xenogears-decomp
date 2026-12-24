"""Tests of the voice manifest tool. All banks and scripts here are made up; the disc
self-check runs only where disc images are present.

    make voice-script-test
"""

import collections
import contextlib
import glob
import io
import os
import re
import struct
import tempfile
import unittest

import voice_script
from psx import field, field_analysis

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LEAD, BASE, DOUBLE = 0xFE, 0x10, 238  # a font laid out as the game's


def word(value):
    return struct.pack('<H', value)


def code(char):
    glyph = voice_script.CHARSET.index(char)
    return bytes([BASE + glyph]) if glyph < DOUBLE else bytes([LEAD, glyph - DOUBLE])


def encode(line):
    """A string of glyph codes; newlines become the newline byte."""
    return b''.join(b'\x01' if c == '\n' else code(c) for c in line)


def bank(*strings):
    """A string bank laid out as GetStringEntry reads it."""
    offsets, at = [], 4 + 2 * len(strings)
    for string in strings:
        offsets.append(at)
        at += len(string)
    return struct.pack(f'<HH{len(strings)}H', len(strings) - 1, 0, *offsets) + b''.join(strings)


def text_data(names=('Ann', 'Bo'), banks=()):
    return voice_script.Text(LEAD, BASE, DOUBLE, banks, names)


def lines(string, text=None):
    text = text or text_data()
    return [voice_script.Line(tokens, text) for tokens in voice_script.tokenize(string, text.lead_byte)]


class Decoding(unittest.TestCase):
    def test_charset_has_every_glyph_once_per_block(self):
        self.assertEqual(len(voice_script.CHARSET), 299)
        self.assertEqual(voice_script.CHARSET[DOUBLE:], voice_script.CHARSET[DOUBLE:].strip())
        self.assertEqual(lines(encode('Hi, You! 42アー') + b'\x00')[0].text, 'Hi, You! 42アー')

    def test_pages_stops_and_newlines(self):
        found = lines(encode(' Ab\ncd ') + b'\x02\x01' + encode('e') + b'\x03' + encode('f') + b'\x00')
        self.assertEqual([line.text for line in found], ['Ab cd', 'e', 'f'])
        self.assertEqual(found[0].rows, ['Ab', 'cd'])
        self.assertEqual(found[0].controls, [{'type': 'newline', 'at': 2}])

    def test_commands_become_fields(self):
        [line] = lines(encode('a') + b'\x0f\x00\x1e' + encode('b') + b'\x0f\x05\x01\x0f\x09\x00\x00')
        self.assertEqual(line.text, 'ab{name:1}{number:0}')
        self.assertEqual(line.spoken, ['abBo{number:0}'])
        self.assertEqual([(c['type'], c['at']) for c in line.controls], [('pause', 1), ('name', 2), ('number', 10)])
        self.assertEqual(line.controls[0]['frames'], 0x1E)

    def test_name_from_a_variable(self):
        [line] = lines(b'\x0f\x05\x81\x00')
        self.assertEqual((line.text, line.controls[0]['variable'], line.non_verbal), ('{name:var81}', True, False))

    def test_fixed_string_is_inserted(self):
        text = text_data(banks=[b''] * 3 + [bank(encode('Ox') + b'\x00', encode('Potion') + b'\x00')])
        [line] = lines(b'\x0f\x03\x03\x01' + encode('!') + b'\x00', text)
        self.assertEqual((line.text, line.non_verbal), ('Potion!', True))

    def test_non_verbal(self):
        self.assertTrue(lines(encode('...?! 100') + b'\x00')[0].non_verbal)
        self.assertFalse(lines(encode('...Ah') + b'\x00')[0].non_verbal)

    def test_placeholder_and_unknown_glyphs(self):
        text = text_data()
        [line] = lines(b'\xff\xff\x00', text)
        self.assertEqual((line.text, line.dummy, sum(text.unknown.values())), (voice_script.DUMMY_CHAR, True, 0))
        lines(bytes([LEAD, 0xF0, 0]), text)
        self.assertEqual(sum(text.unknown.values()), 1)

    def test_segments_match_field_scripts(self):
        string = encode('ab') + b'\x0f\x00\x05\x02' + b'\x02' + encode('c') + b'\x00'
        self.assertEqual(len(voice_script.tokenize(string, LEAD)), len(field.split_pages(string, LEAD)))


class Attribution(unittest.TestCase):
    def records(self, string, sites=(), choices=()):
        return list(voice_script.records('field', {}, 0, string, text_data(), list(sites), choices))

    def test_label_carries_while_the_quote_is_open(self):
        first, second, third = self.records(encode('Cy\n"One-\ntwo') + b'\x02' + encode('three."') + b'\x02'
                                            + encode('Done.') + b'\x00')
        self.assertEqual((first['speaker_label'], first['spoken_text']), ('Cy', 'One-two'))
        self.assertEqual((second['speaker_label'], second['spoken_text']), ('Cy', 'three.'))
        self.assertEqual((third['speaker_label'], third['spoken_text']), (None, 'Done.'))

    def test_a_sentence_before_a_quote_is_no_label(self):
        [record] = self.records(encode('Look.\n"Hm"') + b'\x00')
        self.assertEqual((record['speaker_label'], record['spoken_text']), (None, 'Look. "Hm"'))

    def test_tiers_and_choice(self):
        site = {'faces': ['variable', 3]}
        first, last = self.records(encode('Go?') + b'\x02' + encode('Which?\nYes\nNo') + b'\x00', [site], {(1, 2)})
        self.assertEqual((first['tier'], first['faces'], first['choice']), ('face', [3], None))
        self.assertEqual(last['choice'], {'first': 1, 'last': 2, 'options': ['Yes', 'No']})
        self.assertEqual(self.records(encode('a') + b'\x00', [{'faces': ['none']}])[0]['tier'], 'actor')
        self.assertEqual(self.records(encode('a') + b'\x00')[0]['tier'], 'none')


def field_map(*actors):
    """A field_analysis.Map without a scene file: each actor is its init routine's
    bytes; its other routines repeat it."""
    offsets, at = [], 0
    for actor in actors:
        offsets += [at] * field.ROUTINES_PER_ACTOR
        at += len(actor)
    data = bytes(0x80) + struct.pack('<I', len(actors)) + struct.pack(f'<{len(offsets)}H', *offsets)
    return field_map_of(data + b''.join(actors))


def field_map_of(scripts):
    m = field_analysis.Map.__new__(field_analysis.Map)
    m.num, m.discs, m.scripts = 1, [1], field.Scripts(scripts)
    m.routines, m.insns, m.problems = field.disassemble(m.scripts)
    m.owners = collections.defaultdict(list)
    for key, pcs in m.routines.items():
        for pc in pcs:
            m.owners[pc].append(key)
    return m


def face(value):
    return b'\xfe\x0d' + word(0x8000 | value)


def box(dialog):
    return b'\xd2' + word(dialog) + b'\x00'


class FieldSites(unittest.TestCase):
    def sites(self, *actors):
        m = field_map(*actors)
        self.assertEqual(m.problems, [])
        return voice_script.field_sites(m, voice_script.Faces(m))

    def test_face_follows_the_path_to_the_box(self):
        sites, choices = self.sites(face(4) + box(0) + face(5) + box(1) + b'\xa9\x12\x00')
        self.assertEqual([sites[d][0]['faces'] for d in (0, 1)], [[4], [5]])
        self.assertEqual(choices[1], {(1, 2)})
        self.assertFalse(choices[0])

    def test_explicit_actor_shows_the_running_actors_face(self):
        d4 = b'\xd4\x01' + word(0) + b'\x00\x00'
        fc = b'\xfc\x01' + word(1) + b'\x00\x00'
        sites, _ = self.sites(d4, face(7) + b'\x00')
        self.assertEqual((sites[0][0]['speaker'], sites[0][0]['faces']), (1, ['none']))
        sites, _ = self.sites(fc, face(7) + b'\x00')
        self.assertEqual((sites[1][0]['opener'], sites[1][0]['faces']), ('explicit', [7]))

    def test_a_box_without_a_portrait_shows_no_face(self):
        hidden = b'\xd2' + word(1) + b'\x03'
        sites, _ = self.sites(face(4) + box(0) + hidden + b'\x00')
        self.assertEqual([sites[d][0]['faces'] for d in (0, 1)], [[4], ['none']])

    def test_a_face_another_routine_sets_may_not_be_held(self):
        offsets = [0, 0, len(box(0)) + 1]
        offsets += [offsets[0]] * (field.ROUTINES_PER_ACTOR - len(offsets))
        data = bytes(0x80) + struct.pack('<I', 1) + struct.pack(f'<{len(offsets)}H', *offsets)
        m = field_map_of(data + box(0) + b'\x00' + face(7) + b'\x00')
        sites, _ = voice_script.field_sites(m, voice_script.Faces(m))
        self.assertEqual(sites[0][0]['faces'], [7, 'none'])

    def test_party_and_variable_faces(self):
        sites, _ = self.sites(face(0xFD) + box(0) + b'\x00', b'\xfe\x0d' + word(0x40) + box(1) + b'\x00')
        self.assertEqual((sites[0][0]['faces'], sites[1][0]['faces']), (['party:0'], ['variable']))
        self.assertEqual(sites[0][0]['routines'], [0, 1, 2, 3])


def event(*actors):
    """A battle event file: each actor is the bytes its first script runs; its other
    scripts return."""
    body, offsets = b'\x00', []
    for actor in actors:
        offsets.append((len(body),) + (0,) * 7)
        body += actor
    table = b''.join(struct.pack('<8H', *o) for o in offsets)
    return bytes(0x40) + struct.pack('<I', len(actors)) + table + body


class BattleSites(unittest.TestCase):
    def test_speaker_byte(self):
        script = (b'\x18' + word(0) + b'\x00' + b'\x1b\x03' + b'\x18' + word(1) + b'\x00'
                  + b'\x19\x09' + word(2) + b'\x00' + b'\x00')
        sites, problems = voice_script.event_sites(event(script, b'\x18' + word(3) + b'\x00\x00'))
        self.assertFalse(problems)
        # before its own SetSpeaker the actor may hold the one set on an earlier run
        self.assertEqual([sites[i][0]['faces'] for i in range(4)], [[3], [3], [9], ['none']])

    def test_party_slot_speaker(self):
        sites, _ = voice_script.event_sites(event(b'\x1b\xf4\x18' + word(0) + b'\x00\x00'))
        self.assertEqual(sites[0][0]['faces'], ['party:1'])

    def test_lengths_are_what_the_handlers_return(self):
        sources = ''
        for path in glob.glob(os.path.join(ROOT, 'src', 'battle_event', 'main', 'misc*.c')):
            with open(path) as fh:
                sources += fh.read()
        numbers = {name: int(value, 16) for name, value in
                   re.findall(r'#define (BATTLE_EVENT_OP_\w+) (0x[0-9A-F]+)', sources)}
        handlers = re.findall(r'case (BATTLE_EVENT_OP_\w+):\s+length = (\w+)\(', sources)
        self.assertEqual(len(handlers), len(voice_script.EVENT_LENGTHS))
        for name, handler in handlers:
            body = re.search(rf'^s32 {handler}\(.*?^}}', sources, re.M | re.S).group()
            returned = {int(n, 0) for match in re.findall(
                r'(?:return|result =|length =) (0x[0-9A-F]+|\d+);|\? (\d+) : 0;', body) for n in match if n} - {0}
            opcode = numbers[name]
            if opcode not in (voice_script.EVENT_RETURN, voice_script.EVENT_JUMP):
                self.assertEqual(returned, {voice_script.EVENT_LENGTHS[opcode]}, handler)


class Stats(unittest.TestCase):
    def test_counts_hold_no_text(self):
        manifest = [dict(r, discs=[1]) for r in voice_script.records(
            'field', {}, 0, encode('Zed\n"Quux."') + b'\x00', text_data(), [{'faces': [2]}], ())]
        out = voice_script.stats(manifest)
        self.assertIn('all: 1 segments', out)
        self.assertNotIn('Quux', out)
        self.assertNotIn('Zed', out)


class Discs(unittest.TestCase):
    @unittest.skipUnless(voice_script.disc_images(), 'no disc image')
    def test_every_line_decodes(self):
        with tempfile.TemporaryDirectory() as directory, contextlib.redirect_stdout(io.StringIO()) as out:
            manifest, text = voice_script.extract(voice_script.disc_images(), os.path.join(directory, 'm.jsonl'))
        self.assertFalse(text.unknown)
        self.assertIn('not followed: 0', out.getvalue())
        self.assertEqual({r['source'] for r in manifest}, {'field', 'battle'})
        # decoded as English, nearly every line has a letter and a space
        english = sum(bool(re.search('[a-z].* |[.!?]', r['text'])) for r in manifest)
        self.assertGreater(english, len(manifest) * 0.9)

    @unittest.skipUnless(voice_script.disc_images(), 'no disc image')
    def test_segments_agree_with_field_scripts(self):
        discs = [field.Disc(path) for path in voice_script.disc_images()]
        for disc in discs:
            self.addCleanup(disc.close)
        lead = discs[0].font_lead_byte()
        for m in field_analysis.load(discs)[0]:
            for string in m.dialogs:
                ours = [t for t in voice_script.tokenize(string, lead) if any(x[0] == 'glyph' for x in t)]
                self.assertEqual([sum(x[0] == 'glyph' for x in t) for t in ours],
                                 [glyphs for glyphs, _ in field.split_pages(string, lead)])


if __name__ == '__main__':
    unittest.main()
