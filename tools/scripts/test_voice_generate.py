#!/usr/bin/env python3
"""Tests of voice_generate.py, against a fake model server and a fake audiocpp_cli."""

import array
import contextlib
import http.server
import io
import json
import math
import os
import stat
import sys
import tempfile
import threading
import unittest

import voice_generate as vg

RATE = 8000


def tone(seconds=1.0, level=0.3, lead=0.5):
    quiet = [0.0] * int(lead * RATE)
    sound = [level * math.sin(2 * math.pi * 220 * i / RATE) for i in range(int(seconds * RATE))]
    return vg.write_wav(quiet + sound + quiet, RATE)


def entry(gender, age, **extra):
    return dict({'gender': gender, 'age': age, 'kind': 'human-presumed', 'origin': None, 'voice': 'Plain.',
                 'conf': 'high', 'basis': 'test'}, **extra)


SHEET = {
    'Ada': entry('female', 'adult', distinct_from=['Bo']),
    'Bo': entry('female', 'child', distinct_from=['Ada']),
    'Stranger': entry('female', 'adult', same_as='Ada'),
    'npc:clerk': entry('nonbinary-or-unclear', 'adult', pool='unclear/adult/human-presumed', voice=None),
}
ROWS = [
    ('f1.1.0', 'Ada', 'Hello there.', {}),
    ('f1.2.0', 'Ada', 'Ada (Quietly now.)', {'delivery': 'whispering', 'emphasis': 'Quietly'}),
    ('f1.3.0', 'Stranger', '"Who goes?"', {}),
    ('f1.4.0', 'Bo', '......', {}),
    ('f1.5.0', 'Bo', 'Take {number:0} of them.', {}),
    ('f1.6.0', 'Bo', 'Press it.', {'skip': True}),
    ('f1.7.0', 'npc:clerk', 'Next, please.', {'actor': 4}),
    ('f1.8.0', 'Bo', 'Again, again!', {}),
]


def make_directory(root):
    os.makedirs(os.path.join(root, 'cast'))
    with open(os.path.join(root, 'cast.json'), 'w') as fh:
        json.dump(SHEET, fh)
    pools = {'sizes': {'unclear/adult/human-presumed': 2},
             'actors': [{'map': '1', 'actor': 4, 'role': 'npc:clerk', 'pool': 'unclear/adult/human-presumed',
                         'voice': 'unclear/adult/human-presumed#2', 'talks_to': []}]}
    with open(os.path.join(root, 'cast', 'pools.json'), 'w') as fh:
        json.dump(pools, fh)
    with open(os.path.join(root, 'script.jsonl'), 'w') as fh:
        for ident, speaker, text, extra in ROWS:
            row = {'id': ident, 'map': 1, 'actor': None, 'speaker': speaker, 'text': text, 'delivery': '',
                   'emphasis': None, 'skip': False}
            fh.write(json.dumps(dict(row, **extra)) + '\n')


class FakeServer(http.server.BaseHTTPRequestHandler):
    requests = []
    fail = None

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        type(self).requests.append(body)
        if body['input'] == type(self).fail:
            self.send_response(500)
            self.end_headers()
            return
        self.send_response(200)
        self.end_headers()
        self.wfile.write(tone())

    def log_message(self, *args):
        pass


FAKE_CLI = '''#!{python}
import json, sys, time
sys.path.insert(0, {scripts!r})
import test_voice_generate as t
args = sys.argv[1:]
out = args[args.index('--out-dir') + 1]
with open(args[args.index('--request-sequence') + 1]) as fh:
    for request in json.load(fh)['requests']:
        if request['text'] == 'Who goes?':
            sys.exit('boom')
        path = out + '/' + request['id'] + '.wav'
        with open(path, 'wb') as wav:
            wav.write(t.tone())
        time.sleep(float({pause}))
'''


class Voices(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = temp.name
        make_directory(self.root)
        vg.build_voices(self.root)

    def test_assignment(self):
        cast = vg.load_voices(self.root)
        self.assertEqual(sorted(cast['voices']), ['Ada', 'Bo', 'pool:unclear/adult/human-presumed#1',
                                                  'pool:unclear/adult/human-presumed#2'])
        self.assertEqual(cast['speakers'], {'Ada': 'Ada', 'Bo': 'Bo', 'Stranger': 'Ada'})
        self.assertIn('girl', cast['voices']['Bo']['description'])
        one, two = (cast['voices'][f'pool:unclear/adult/human-presumed#{n}']['description'] for n in (1, 2))
        self.assertIn(' man.', one)
        self.assertIn(' woman.', two)

    def test_reroll_is_kept(self):
        before = vg.load_voices(self.root)['voices']
        vg.build_voices(self.root, ['Bo'])
        after = vg.build_voices(self.root)['voices']
        self.assertEqual(after['Bo']['take'], 1)
        self.assertNotEqual(after['Bo']['seed'], before['Bo']['seed'])
        self.assertEqual(after['Ada'], before['Ada'])
        with self.assertRaises(ValueError):
            vg.build_voices(self.root, ['Nobody'])

    def test_plan(self):
        clips, left_out = vg.plan(self.root)
        self.assertEqual(left_out, {'no words': 1, 'runtime text': 1, 'marked skip': 1})
        by_id = {c['id']: c for c in clips}
        self.assertEqual(by_id['f1.2.0']['text'], 'Quietly now.')
        self.assertEqual(by_id['f1.2.0']['instruction'],
                         'Speak this line like this: whispering. Put a little stress on "Quietly".')
        self.assertEqual(by_id['f1.3.0']['text'], 'Who goes?')
        self.assertEqual(by_id['f1.3.0']['voice'], 'Ada')
        self.assertEqual(by_id['f1.7.0']['voice'], 'pool:unclear/adult/human-presumed#2')
        self.assertTrue(by_id['f1.1.0']['file'].startswith('audio/ada/'))

    def test_key_follows_voice(self):
        before = {c['id']: c['key'] for c in vg.plan(self.root)[0]}
        vg.build_voices(self.root, ['Ada'])
        after = {c['id']: c['key'] for c in vg.plan(self.root)[0]}
        self.assertNotEqual(before['f1.1.0'], after['f1.1.0'])
        self.assertEqual(before['f1.8.0'], after['f1.8.0'])

    def test_server_resume_and_check(self):
        FakeServer.requests, FakeServer.fail = [], 'Again, again!'
        server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), FakeServer)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        backend = vg.Server(f'http://127.0.0.1:{server.server_port}', 'breeze', 10, 2)
        quiet = lambda line: None
        self.assertEqual(vg.generate(self.root, backend, limit=2, log=quiet), (2, 0))
        self.assertEqual(vg.generate(self.root, backend, log=quiet), (2, 1))
        FakeServer.fail = None
        sent = len(FakeServer.requests)
        self.assertEqual(vg.generate(self.root, backend, log=quiet), (1, 0))
        self.assertEqual(len(FakeServer.requests), sent + 1)  # the line only; its voice exists
        directed = next(r for r in FakeServer.requests if r['input'] == 'Quietly now.')
        self.assertEqual(directed['options']['guidance_scale'], '4')
        self.assertTrue(os.path.isfile(directed['voice_ref']))
        plain = next(r for r in FakeServer.requests if r['input'] == 'Hello there.')
        self.assertEqual(set(plain['options']), {'seed'})
        records = vg.read_manifest(self.root)
        self.assertEqual(len(records), 5)
        self.assertAlmostEqual(records[0]['seconds'], 1.0 + 2 * vg.MARGIN, delta=0.02)
        report = vg.check(self.root, lambda paths: {p: 'hello there' for p in paths})
        self.assertIn('5 clips', report)
        self.assertIn('4 flagged', report)  # every line but the one "heard"

    def fake_cli(self, pause):
        binary = os.path.join(self.root, 'cli')
        with open(binary, 'w') as fh:
            fh.write(FAKE_CLI.format(python=sys.executable, scripts=os.path.dirname(os.path.abspath(vg.__file__)),
                                     pause=pause))
        os.chmod(binary, stat.S_IRWXU)
        return binary

    def test_cli_times_each_request(self):
        # requests of 0.6 s outlast the limit together, but none does alone; Ada's voice
        # also says the line the fake cli dies on
        quiet = lambda line: None
        backend = vg.Cli(self.fake_cli(0.6), 'model', 'cpu', 1.5, 1)
        self.assertEqual(vg.generate(self.root, backend, speakers=['Ada', 'Bo'], log=quiet), (3, 1))
        # a run that hangs after writing its file is cut off, and the file kept
        backend = vg.Cli(self.fake_cli(5), 'model', 'cpu', 1, 1)
        self.assertEqual(vg.generate(self.root, backend, speakers=['npc:clerk'], log=quiet), (1, 0))

    def test_cli_goes_on_after_a_failed_request(self):
        log = []
        made = vg.generate(self.root, vg.Cli(self.fake_cli(0), 'model', 'cpu', 30, 1), log=log.append)
        self.assertEqual(made, (4, 1))
        self.assertTrue(any('boom' in line for line in log))

    def test_dry_run_sends_nothing(self):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            self.assertEqual(vg.main(['--dir', self.root, 'generate', '--dry-run', '--speaker', 'Ada']), 0)
        self.assertEqual(len(out.getvalue().splitlines()), 3)
        self.assertIn('3 to make', err.getvalue())
        self.assertFalse(os.path.exists(os.path.join(self.root, 'voices')))


class Audio(unittest.TestCase):
    def test_round_trip_and_problems(self):
        samples, rate = vg.read_wav(tone())
        self.assertEqual(rate, RATE)
        self.assertAlmostEqual(len(vg.trim(samples, rate)) / rate, 1.0 + 2 * vg.MARGIN, delta=0.02)
        self.assertEqual(vg.problems(vg.measure(samples, rate), 15), [])
        silent = vg.measure([0.0] * RATE * 4, RATE)
        self.assertIn('silent', vg.problems(silent, 10))
        loud = array.array('d', [1.0, -1.0] * RATE)
        self.assertIn('clipped', vg.problems(vg.measure(loud, RATE), 20))
        self.assertIn('too short for its text', vg.problems(vg.measure(samples[:RATE], RATE), 100))

    def test_match_rate(self):
        self.assertEqual(vg.match_rate('Wait, is that you?', 'wait is that you'), 1.0)
        self.assertEqual(vg.match_rate('one two three four', 'one two'), 0.5)


if __name__ == '__main__':
    unittest.main()
