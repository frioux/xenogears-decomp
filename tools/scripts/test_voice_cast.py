"""Tests of the cast sheet tooling. Every line, name and id here is made up.

    make voice-script-test
"""

import json
import os
import tempfile
import unittest

import voice_annotate as va
import voice_cast as vc


def row(number, speaker, text, where=5, dialog=None, actor=1, voice=None, skip=False):
    return {'id': f'f{where}.{number}.0', 'map': where, 'dialog': number if dialog is None else dialog, 'page': 0,
            'speaker': speaker, 'actor': actor, 'voice': voice, 'skip': skip, 'text': text}


def entry(key, **changes):
    made = {'gender': 'female', 'age': 'adult', 'kind': 'human-presumed', 'origin': None, 'conf': 'high'}
    made.update(changes)
    if key.startswith('npc:'):
        made.setdefault('pool', vc.pool_key(made))
    else:
        made.setdefault('voice', 'Plain and level.')
        made.setdefault('basis', 'portrait')
    return made


ROWS = [row(0, 'Ann', 'Hello, Marlow.'), row(1, 'Marlow', 'Good day.', actor=2),
        row(2, 'npc:guard', 'Halt!', actor=3, voice='man, adult'),
        row(3, 'npc:guard', 'Pass.', actor=4, voice='woman'),
        row(4, 'Captain', 'Cast off.', where=8), row(5, 'Captain', 'Land ho.', where=9),
        row(6, 'Ann', 'Received a spoon', skip=True)]


def sheet():
    made = {key: entry(key) for key in ('Ann', 'Marlow', 'npc:guard', 'Captain', 'Captain@8', 'Captain@9')}
    made['Captain']['split'] = True
    return made


class Cast(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.directory = temp.name
        os.mkdir(os.path.join(self.directory, 'packets'))
        self.write('script.jsonl', ''.join(json.dumps(r) + '\n' for r in ROWS))
        self.write('packets/segments.json', json.dumps({'segments': [{'id': r['id'], 'face': 7} for r in ROWS]}))

    def write(self, name, text):
        with open(os.path.join(self.directory, name), 'w', encoding='utf-8') as fh:
            fh.write(text)

    def test_packets(self):
        self.assertEqual(vc.prepare(self.directory), (3, 1))
        packets = {}
        for name in os.listdir(os.path.join(self.directory, 'cast', 'named')):
            with open(os.path.join(self.directory, 'cast', 'named', name), encoding='utf-8') as fh:
                packet = json.load(fh)
            packets[packet['speaker']] = packet
        self.assertEqual(packets['Ann']['lines'], 1)  # the skipped line is not counted
        self.assertEqual(packets['Ann']['portraits'], {'7': 1})
        self.assertEqual([m['by'] for m in packets['Marlow']['mentions']], ['Ann'])
        [role] = vc._read_jsonl(os.path.join(self.directory, 'cast', 'npc.jsonl'))
        self.assertTrue(role['conflict'])
        self.assertEqual(role['actors'], [{'map': '5', 'actor': 3}, {'map': '5', 'actor': 4}])

    def test_samples_are_spread_end_to_end(self):
        self.assertEqual(vc._spread(list(range(100)), 3), [0, 50, 99])
        self.assertEqual(vc._spread([1, 2], 3), [1, 2])

    def test_hints(self):
        self.assertFalse(vc.hints_conflict(['man, old', 'male, elderly', 'gruff']))
        self.assertFalse(vc.hints_conflict(['boy', 'child']))
        self.assertEqual(vc.hint_attributes('man, middle-aged'), ({'male'}, {'middle-aged'}))
        self.assertEqual(vc.hint_attributes('girl, teens')[1], {'teen', 'child'})
        self.assertTrue(vc.hints_conflict(['man', 'woman']))
        self.assertTrue(vc.hints_conflict(['child', 'middle-aged']))

    def test_a_good_sheet(self):
        self.assertEqual(vc.check(self.directory, sheet()), [])
        self.write('cast.json', json.dumps(sheet()))
        report = vc.coverage(self.directory)
        self.assertIn('cast sheet: 5 speakers', report)
        self.assertIn('conflicting casting hints: 1\n  npc:guard', report)

    def test_ethnicity(self):
        made = sheet()
        made['Ann'].update(ethnicity='unclear', ethnicity_conf='low',
                           ethnicity_basis='name, general knowledge of the game')
        self.assertEqual(vc.check(self.directory, made), [])
        self.write('cast.json', json.dumps(made))
        report = vc.coverage(self.directory)
        self.assertRegex(report, r'by ethnicity:(\n  .*)*\n  unclear +1 speakers +14 characters')
        self.assertRegex(report, r'by ethnicity_conf:(\n  .*)*\n  \(unset\) +4 speakers')
        made['Ann'].update(ethnicity_basis='official profile, fan wiki')
        self.assertEqual(vc.check(self.directory, made), [])
        made['Ann'].update(ethnicity='elf', ethnicity_basis='a hunch')
        made['Marlow'] = entry('Marlow', ethnicity='n/a')
        found = '\n'.join(vc.check(self.directory, made))
        for part in ('Ann: ethnicity is not', 'Ann: ethnicity_basis', 'Marlow: ethnicity_conf',
                     'Marlow: ethnicity_basis'):
            self.assertIn(part, found)

    def test_portrait(self):
        made = sheet()
        seen = {'faces': [7], 'seen': 'A tall figure.', 'gender_seen': 'unclear', 'age_seen': 'adult',
                'ethnicity_seen': 'n/a', 'conf': 'low'}
        made['Ann']['portrait'] = seen
        self.assertEqual(vc.check(self.directory, made), [])
        self.write('cast.json', json.dumps(made))
        self.assertIn('with a portrait: 1 speakers, 14 characters\n', vc.coverage(self.directory))
        made['Ann']['portrait'] = dict(seen, faces=[], age_seen='old')
        made['Marlow']['portrait'] = {'faces': [7]}
        found = '\n'.join(vc.check(self.directory, made))
        for part in ('Ann: portrait faces', 'Ann: portrait age_seen', 'Marlow: portrait does not have'):
            self.assertIn(part, found)

    def test_a_bad_sheet(self):
        bad = sheet()
        del bad['Marlow'], bad['Captain@9']
        bad['Ann'].update(gender='f', same_as='Nobody', basis='says "hi"')
        bad['npc:guard']['pool'] = 'other'
        bad['Zed'] = entry('Zed')
        found = '\n'.join(vc.check(self.directory, bad))
        for part in ('Ann: gender', 'Ann: same_as', 'Ann: basis', 'npc:guard: pool', 'Marlow: no entry',
                     'Captain@9: no entry', 'Zed: no such speaker'):
            self.assertIn(part, found)


class Forms(unittest.TestCase):
    setUp, write = Cast.setUp, Cast.write

    def forms_sheet(self, forms=None):
        made = sheet()
        made['Ann']['distinct_from'] = ['Ann (grown)', 'Marlow']
        made['Marlow']['distinct_from'] = ['Ann']
        made['Ann (grown)'] = entry('Ann (grown)', form_of='Ann', distinct_from=['Ann'])
        if forms is not None:
            self.write('forms.json', forms)
        return made

    def test_forms_count_toward_both(self):
        made = self.forms_sheet('{"f5.0.0": "either"}')
        self.assertEqual(vc.check(self.directory, made), [])
        self.write('cast.json', json.dumps(made))
        report = vc.coverage(self.directory)
        self.assertIn('cast sheet: 6 speakers', report)
        self.assertRegex(report, r'  Ann \(grown\) +1 lines +14 characters')
        self.assertRegex(report, r'  grown only +0 lines')
        self.assertEqual([r for r in va.cast(self.directory) if r[0].startswith('Ann')],
                         [('Ann', 1, 14), ('Ann (grown)', 1, 14)])
        self.assertEqual(vc.voiced_by(ROWS[0], {'Ann': 'B'}, {'f5.0.0': 'grown'}), ['B'])

    def test_every_line_is_classified_once(self):
        for text, part in ((None, 'f5.0.0 (Ann) is not classified'),
                           ('{"f5.0.0": "both"}', 'is not one of child'),
                           ('{"f5.0.0": "child", "f5.1.0": "child"}', 'f5.1.0 is not a voiced line'),
                           ('{"f5.0.0": "child", "f5.0.0": "grown"}', 'more than once')):
            self.assertIn(part, '\n'.join(vc.check(self.directory, self.forms_sheet(text))), text)

    def test_distinct_and_form_fields(self):
        made = self.forms_sheet('{"f5.0.0": "child"}')
        made['Marlow']['distinct_from'] = ['Nobody']
        made['Ann (grown)']['form_of'] = 'Nobody'
        found = '\n'.join(vc.check(self.directory, made))
        for part in ('Ann: distinct_from: Marlow does not name Ann back', 'Marlow: distinct_from: Nobody',
                     'Ann (grown): form_of is not', 'forms.json: f5.0.0 is not a voiced line'):
            self.assertIn(part, found)


class Pools(unittest.TestCase):
    def test_one_actor_one_voice_and_talkers_differ(self):
        rows = [row(0, 'npc:guard', 'a', actor=1), row(1, 'npc:guard', 'b', actor=2),
                row(9, 'npc:guard', 'c', actor=1), row(20, 'npc:guard', 'd', actor=3)]
        made = {'npc:guard': entry('npc:guard', gender='male')}
        sizes, actors = vc.assign_pools(made, rows)
        self.assertEqual(sizes, {'male/adult/human-presumed': 3})
        self.assertEqual(len({a['voice'] for a in actors}), 3)
        sizes, actors = vc.assign_pools(made, rows, cap=2)
        voices = {a['actor']: a['voice'] for a in actors}
        self.assertNotEqual(voices[1], voices[2])
        self.assertEqual(vc.shared_voices(actors), (0, 1))


if __name__ == '__main__':
    unittest.main()
