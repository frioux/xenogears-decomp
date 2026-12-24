"""Tests of the voice annotation pipeline. Every line, name and id here is made up.

    make voice-script-test
"""

import contextlib
import io
import os
import tempfile
import unittest

import voice_annotate as va


def record(dialog, text, label=None, face=None, actor=1, where=5, segment=0, **more):
    faces = [] if face is None else [face]
    sites = [] if actor is None else [{'actor': actor, 'speaker': actor, 'faces': faces or ['none']}]
    shown = f'{label} "{text}' if label else text
    return {'source': 'field', 'map': where, 'test_menu': False, 'dialog': dialog, 'segment': segment,
            'text': shown, 'spoken_text': text, 'speaker_label': label, 'faces': faces, 'sites': sites,
            'choice': None, 'non_verbal': False, **more}


def labelled(label, count, face=None, actor=1, where=5, start=0):
    return [record(start + i, f'line {label} {i}', label, face, actor, where) for i in range(count)]


class Names(unittest.TestCase):
    def names(self, records, overrides=None):
        return va.canonical_labels(records, overrides or {})

    def test_spellings_typos_and_titles_are_one_speaker(self):
        records = (labelled('Marlow', 25, face=3) + labelled('marlow.', 1, start=30)
                   + labelled('Mralow', 1, start=40) + labelled('Uncle Marlow', 1, face=3, start=50)
                   + labelled("'Marlow - the Baker'", 4, start=60))
        names, review = self.names(records)
        self.assertEqual(set(names.values()), {'Marlow'})
        self.assertEqual({row[2] for row in review}, {'typo', 'alias'})

    def test_a_title_needs_the_same_face(self):
        names, _ = self.names(labelled('Guard', 25, face=3) + labelled('River Guard', 5, face=4, start=30))
        self.assertEqual(names['River Guard'], 'River Guard')

    def test_sentence_start_is_reviewed_not_named(self):
        names, review = self.names(labelled('The mill is called', 1) + labelled('Old Tom', 1, start=5))
        self.assertIsNone(names['The mill is called'])
        self.assertEqual(names['Old Tom'], 'Old Tom')
        self.assertEqual(review[0][0], 'The mill is called')

    def test_overrides_and_variable_names(self):
        records = labelled('Lamp lighter', 1) + labelled('{name:var80}', 3, start=5) + labelled('Bo', 3, start=10)
        names, _ = self.names(records, {'Lamp lighter': 'Lamp lighter', 'Bo': False})
        self.assertEqual(names, {'Lamp lighter': 'Lamp lighter', '{name:var80}': None, 'Bo': None})

    def test_a_distrusted_label_is_voiced_with_its_line(self):
        [r] = labelled('The mill is called', 1)
        self.assertEqual(va.spoken(r, {'The mill is called': None}), r['text'])


class Resolution(unittest.TestCase):
    def test_face_then_actor_then_nothing(self):
        records = labelled('Ann', 4, face=1, actor=2) + [
            record(20, 'by face', face=1, actor=9, where=8),
            record(21, 'by actor', actor=2),
            record(22, 'other map', actor=2, where=8),
            record(23, 'nobody', actor=None)]
        segments, speakers, _ = va.resolve(records, {})
        got = {s['text']: (s['speaker'], s['speaker_source']) for s in segments}
        self.assertEqual(got['by face'], ('Ann', 'face'))
        self.assertEqual(got['by actor'], ('Ann', 'actor'))
        self.assertEqual(got['other map'], (None, 'none'))
        self.assertEqual(got['nobody'], (None, 'none'))
        self.assertEqual(speakers.resolved_faces(), (1, 1))

    def test_a_shared_face_resolves_only_where_the_map_settles_it(self):
        records = (labelled('Ann', 4, face=1) + labelled('Bea', 4, face=1, where=8)
                   + [record(20, 'here', face=1, actor=9, where=8), record(21, 'there', face=1, actor=9, where=9)])
        got = {s['text']: s['speaker'] for s in va.resolve(records, {})[0]}
        self.assertEqual((got['here'], got['there']), ('Bea', None))

    def test_choice_rows_are_not_spoken(self):
        options = ['Yes  please', 'No, {name:0}']
        self.assertEqual(va.without_choices('Tea?" Yes please No, Ann', options), 'Tea?')
        self.assertEqual(va.without_choices('Say "when". Yes please No, Ann', options), 'Say "when".')
        self.assertEqual(va.without_choices('Nothing to drop.', options), 'Nothing to drop.')
        self.assertEqual(va.without_choices('Which?" One Two (price 5)', ['One', 'Two']), 'Which?')
        menu = record(0, 'On Off', choice={'options': ['On', 'Off']})
        self.assertEqual(va.resolve([menu], {})[0], [])

    def test_what_is_not_voiced(self):
        records = [record(0, 'x', test_menu=True), record(1, '...', non_verbal=True),
                   record(2, 'x', dummy_glyph=True)]
        self.assertEqual(va.resolve(records, {})[0], [])


class Packets(unittest.TestCase):
    def segments(self, records):
        segments = va.resolve(records, {})[0]
        return segments, va.duplicates(segments)

    def test_duplicates(self):
        records = [record(0, 'Hello.', 'Ann', where=1), record(0, 'Hello.', 'Ann', where=2),
                   record(1, 'Who?', actor=4, where=1), record(1, 'Who?', actor=4, where=2)]
        _, dups = self.segments(records)
        self.assertEqual(dups, {'f2.0.0': 'f1.0.0'})

    def test_maps_are_kept_whole_unless_too_big(self):
        records = [record(d, f'{w}{d}' * 5, where=w) for w, n in ((1, 2), (2, 2), (3, 6)) for d in range(n)]
        segments, dups = self.segments(records)
        made = va.packets(segments, dups, limit=40)
        self.assertEqual([[line['map'] for line in rows] for rows in made],
                         [[1, 1, 2, 2], [3, 3, 3, 3], [3, 3]])

    def test_a_duplicate_is_context_only_beside_lines_to_do(self):
        records = [record(0, 'Hello.', 'Ann', where=1), record(0, 'Hello.', 'Ann', where=2),
                   record(0, 'Bye.', 'Ann', where=2, segment=1), record(1, 'Hello.', 'Ann', where=2)]
        segments, dups = self.segments(records)
        [rows] = va.packets(segments, dups)
        self.assertEqual([(line.get('id'), line.get('ctx', False)) for line in rows],
                         [('f1.0.0', False), (None, True), ('f2.0.1', False)])


class Merge(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = temporary.name
        records = [record(0, 'Hello there.', 'Ann'), record(0, 'Hello there.', 'Ann', where=6),
                   record(1, 'Fresh bread!', actor=4)]
        va.write_jsonl(os.path.join(self.directory, 'manifest.jsonl'), records)
        self.quiet(va.prepare, self.directory)

    def quiet(self, function, *arguments):
        with contextlib.redirect_stdout(io.StringIO()):
            return function(*arguments)

    def annotate(self, *rows):
        va.write_jsonl(va.packet_paths(self.directory, 1)[1], rows)
        return self.quiet(va.merge, self.directory)

    def test_merge_inherits_and_casts(self):
        failures = self.annotate(
            {'id': 'f5.0.0', 'speaker': 'Ann', 'speaker_conf': 'high'},
            {'id': 'f5.1.0', 'speaker': 'npc:baker', 'speaker_conf': 'low', 'voice': 'man, old',
             'delivery': 'calling out', 'emphasis': 'fresh'})
        self.assertEqual(failures, {})
        rows = va.read_jsonl(os.path.join(self.directory, 'script.jsonl'))
        self.assertEqual([(r['id'], r['speaker']) for r in rows],
                         [('f5.0.0', 'Ann'), ('f5.1.0', 'npc:baker'), ('f6.0.0', 'Ann')])
        self.assertEqual(rows[2]['inherited_from'], 'f5.0.0')
        self.assertEqual(va.cast(self.directory), [('Ann', 2, 24), ('npc:baker', 1, 12)])

    def test_a_segment_override_names_one_line(self):
        va.write_json(os.path.join(self.directory, 'overrides.json'), {'segments': {'f6.0.0': 'unknown'}})
        rows = [{'id': 'f5.0.0', 'speaker': 'Ann', 'speaker_conf': 'high'},
                {'id': 'f5.1.0', 'speaker': 'Ann', 'speaker_conf': 'low'}]
        self.assertEqual(self.annotate(*rows), {})
        made = va.read_jsonl(os.path.join(self.directory, 'script.jsonl'))
        self.assertEqual([(r['id'], r['speaker'], r['speaker_source'] == 'override') for r in made],
                         [('f5.0.0', 'Ann', False), ('f5.1.0', 'Ann', False), ('f6.0.0', 'unknown', True)])
        va.write_json(os.path.join(self.directory, 'overrides.json'), {'segments': {'f6.0.0': 'Nobody'}})
        with self.assertRaisesRegex(ValueError, 'f6.0.0'):
            self.annotate(*rows)
        va.write_json(os.path.join(self.directory, 'cast.json'), {'Nobody': {}, 'Ann@5': {}})
        self.assertEqual(self.annotate(*rows), {})
        self.assertEqual(va.read_jsonl(os.path.join(self.directory, 'script.jsonl'))[-1]['speaker'], 'Nobody')
        va.write_json(os.path.join(self.directory, 'overrides.json'), {'segments': {'f6.0.0': 'Ann@5'}})
        with self.assertRaisesRegex(ValueError, 'f6.0.0'):
            self.annotate(*rows)

    def test_bad_annotations_fail_their_packet(self):
        failures = self.annotate(
            {'id': 'f5.0.0', 'speaker': 'Nobody', 'speaker_conf': 'sure', 'voice': 'x', 'emphasis': 'absent',
             'delivery': 'one two three four five six seven eight nine', 'skip': 'no', 'mood': 'x'},
            {'id': 'f9.9.9', 'speaker': 'Ann', 'speaker_conf': 'high'})
        found = '\n'.join(failures[1])
        for part in ('canonical', 'speaker_conf', 'voice', 'emphasis', 'delivery', 'skip', 'unknown field',
                     'unknown id f9.9.9', '1 ids not annotated'):
            self.assertIn(part, found)
        self.assertEqual(va.read_jsonl(os.path.join(self.directory, 'script.jsonl')), [])

    def test_repeated_id_and_missing_file(self):
        self.assertIn('not annotated', self.quiet(va.merge, self.directory)[1][0])
        line = {'id': 'f5.0.0', 'speaker': 'Ann', 'speaker_conf': 'high'}
        self.assertIn('annotated twice', self.annotate(line, line)[1][0])

    def test_prompt_is_filled_in(self):
        text = va.prompt(self.directory, 1)
        self.assertNotIn('{{', text)
        self.assertIn(va.packet_paths(self.directory, 1)[1], text)


if __name__ == '__main__':
    unittest.main()
