#!/usr/bin/env python3
"""Generate the voice acting's audio with Breeze TTS 2 under audio.cpp.

Usage: voice_generate.py [--dir DIR] voices [--reroll VOICE]...
       voice_generate.py [--dir DIR] generate [backend] [selector] [--jobs N] [--timeout S] [--dry-run]
       voice_generate.py [--dir DIR] check [--transcribe --asr-model FILE]

Works in the directory voice_annotate.py does (--dir, else XENOGEARS_VOICE_DIR,
else build/voice), from script.jsonl, cast.json, cast/pools.json and forms.json.
All of it, the audio too, is game data.

  voices.json          the voice of every cast entry, and how each voice is designed
  voices/*.wav         one designed reference clip per voice, which every line is cloned from
  audio/<speaker>/<key>.wav
  audio/manifest.jsonl {id, speaker, voice, key, file, seconds, chars} for every clip there is

A voice is a description and a seed. The model designs it once, into a reference
clip, and each line is then cloned from that clip, so a speaker sounds the same
throughout. No recording of a person is ever used. A clip's key is a hash of
the spoken text, the voice and the delivery instruction: generate skips what
exists, and a change to any of the three makes the line again.

The backend is either a running audiocpp_server (--server URL, with the model
registered as --model-id; if it is on another machine, copy DIR/voices there and
name the copy with --server-dir), or else audiocpp_cli, which is run once per
batch and exits (--model FILE, or XENOGEARS_TTS_MODEL).
"""

import argparse
import array
import collections
import concurrent.futures
import difflib
import hashlib
import json
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request

import voice_cast

# The line every reference clip speaks.
REF_TEXT = ('Good evening, and welcome back. Tonight we are going to take our time '
            'with a single story, and follow it carefully from beginning to end.')
# Classifier-free guidance, used when the model is following a written direction.
GUIDANCE = '4'
# A silent run is cut back to this much at either end of a clip.
MARGIN = 0.12
QUIET = 0.01
BATCH = 40  # requests to one audiocpp_cli run

AGE_WORDS = {'child': '', 'teen': 'teenage', 'young-adult': 'young adult', 'adult': 'adult',
             'middle-aged': 'middle-aged', 'elderly': 'elderly', 'ageless/unclear': ''}
POOL_STYLES = ('Medium pitch, plain and even.', 'Higher pitched and quick.', 'Lower pitched and unhurried.',
               'Slightly husky and relaxed.', 'Bright, crisp and cheerful.', 'Soft, breathy and hesitant.')


def default_dir():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    return os.environ.get('XENOGEARS_VOICE_DIR') or os.path.join(root, 'build', 'voice')


def digest(*parts):
    return hashlib.sha256('\x00'.join(parts).encode()).hexdigest()


def slug(name):
    return re.sub(r'[^a-z0-9]+', '-', name.lower()).strip('-') or 'x'


def write_atomic(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + '.part', 'wb') as fh:
        fh.write(data)
    os.replace(path + '.part', path)


# Voices

def describe(entry, variant=None):
    """The text a voice is designed from. variant numbers the voices of an npc pool, from 1."""
    gender, age, kind = entry['gender'], entry['age'], entry['kind'].split(' (')[0]
    young = age in ('child', 'teen')
    if gender == 'nonbinary-or-unclear' and variant is not None:
        gender = ('female', 'male')[variant % 2]
    if gender == 'n/a':
        noun = 'synthetic machine voice' if kind == 'machine/AI' else 'voice'
    elif gender == 'male':
        noun = 'boy' if young else 'man'
    elif gender == 'female':
        noun = 'girl' if young else 'woman'
    else:
        noun = 'child' if age == 'child' else 'speaker'
    words = [w for w in (AGE_WORDS[age], noun) if w]
    out = f'{"An" if words[0][0] in "aeiou" else "A"} {" ".join(words)}.'
    if kind not in ('human-presumed', 'machine/AI', 'narrator'):
        out += f' The character is a {kind}.'
    if entry.get('voice'):
        out += ' ' + entry['voice'].strip()
    if variant is not None:
        out += ' ' + POOL_STYLES[(variant - 1) % len(POOL_STYLES)]
    return out


def seed_of(voice, take):
    return int(digest(voice, str(take))[:7], 16) + 1


def build_voices(directory, reroll=()):
    """voices.json from the cast sheet and the npc pools, keeping the takes already rerolled."""
    sheet = voice_cast.load_sheet(directory)
    with open(os.path.join(directory, 'cast', 'pools.json'), encoding='utf-8') as fh:
        pools = json.load(fh)
    path = os.path.join(directory, 'voices.json')
    takes = {}
    if os.path.exists(path):
        takes = {name: v['take'] for name, v in load_voices(directory)['voices'].items()}
    voices, speakers = {}, {}
    for name, entry in sorted(sheet.items()):
        target = entry.get('same_as', name)
        # a split name speaks only through its name@place entries
        if 'pool' not in sheet[target] and not sheet[target].get('split'):
            speakers[name] = target
            voices.setdefault(target, {'description': describe(sheet[target])})
    for pool, size in sorted(pools['sizes'].items()):
        member = sheet[next(a['role'] for a in pools['actors'] if a['pool'] == pool)]
        member = dict(member, voice=None)
        for number in range(1, size + 1):
            voices[f'pool:{pool}#{number}'] = {'description': describe(member, number)}
    unknown = set(reroll) - set(voices)
    if unknown:
        raise ValueError(f'no such voice: {", ".join(sorted(unknown))}')
    for name, voice in voices.items():
        voice['take'] = takes.get(name, 0) + (name in reroll)
        voice['seed'] = seed_of(name, voice['take'])
    for name, entry in sheet.items():
        for other in entry.get('distinct_from', ()):
            if name in speakers and speakers[name] == speakers.get(other):
                raise ValueError(f'{name} and {other} must differ but share a voice')
    value = {'ref_text': REF_TEXT, 'voices': voices, 'speakers': speakers}
    write_atomic(path, (json.dumps(value, ensure_ascii=False, indent=1) + '\n').encode())
    return value


def load_voices(directory):
    with open(os.path.join(directory, 'voices.json'), encoding='utf-8') as fh:
        return json.load(fh)


def voice_hash(voice, ref_text):
    return digest(voice['description'], str(voice['seed']), ref_text)[:10]


def ref_name(name, voice, ref_text):
    return f'{slug(name)}-{voice_hash(voice, ref_text)}.wav'


# What is said

RUNTIME = re.compile(r'[{}]|\[[0-9A-Fa-f]{4}\]')
GLYPHS = re.compile(r'[□△○×]')  # controller buttons
DECORATION = re.compile(r'[・＞←→↑↓～□■◆★☆♪]')
PREFIX = re.compile(r"^([A-Z?][\w'.?-]*(?: [A-Z0-9][\w'.-]*){0,3}) ?(?=\()|^([A-Z][\w'-]*): ")


def spoken(row, names):
    """(text to speak, None) or (None, why the line is left out)."""
    if row.get('skip'):
        return None, 'marked skip'
    text = row['text']
    if RUNTIME.search(text):
        return None, 'runtime text'
    if GLYPHS.search(text):
        return None, 'button symbols'
    match = PREFIX.match(text)
    if match:
        label = match.group(1) or match.group(2)
        if label == row['speaker'] or label in names or set(label) == {'?'}:
            text = text[match.end():]
    text = re.sub(r'["“”„«»()\[\]]', '', DECORATION.sub(' ', text))
    text = ' '.join(text.split())
    if not re.search(r'[^\W_]', text):
        return None, 'no words'
    return text, None


def instruction(row):
    """The direction given to the model, or '' for the many lines without one."""
    out = []
    if row.get('delivery'):
        out.append(f'Speak this line like this: {row["delivery"].strip().rstrip(".")}.')
    if row.get('emphasis'):
        out.append(f'Put a little stress on "{row["emphasis"]}".')
    return ' '.join(out)


def plan(directory):
    """Every clip the script calls for, and a count of the lines left out by reason."""
    sheet = voice_cast.load_sheet(directory)
    cast = load_voices(directory)
    voices, speakers = cast['voices'], cast['speakers']
    others, forms = voice_cast.form_entries(sheet), voice_cast.load_forms(directory)
    with open(os.path.join(directory, 'cast', 'pools.json'), encoding='utf-8') as fh:
        actors = {(a['map'], a['actor']): f'pool:{a["voice"]}' for a in json.load(fh)['actors']}
    with open(os.path.join(directory, 'script.jsonl'), encoding='utf-8') as fh:
        rows = [json.loads(line) for line in fh if line.strip()]
    names = set(sheet)
    slugs = collections.Counter(slug(n) for n in sheet)
    clips, left_out = [], collections.Counter()
    for row in rows:
        text, why = spoken(row, names)
        if why:
            left_out[why] += 1
            continue
        if row['speaker'] in others:
            keys = voice_cast.voiced_by(row, others, forms)
        else:
            keys = [voice_cast.entry_key(sheet, row)]
        for key in keys:
            if key in speakers:
                voice = speakers[key]
            else:
                actor = row['actor'] if row['actor'] is not None else row['speaker']
                voice = actors.get((voice_cast.place_key(row), actor))
            if voice not in voices:
                left_out['no voice'] += 1
                continue
            folder = slug(key) + (f'-{digest(key)[:4]}' if slugs[slug(key)] > 1 else '')
            direction = instruction(row)
            clip_key = digest(text, voice_hash(voices[voice], cast['ref_text']), direction)[:16]
            clips.append({'id': row['id'], 'speaker': key, 'voice': voice, 'key': clip_key,
                          'file': f'audio/{folder}/{clip_key}.wav', 'text': text, 'instruction': direction})
    return clips, left_out


def select(clips, speakers=(), ids=(), limit=None, directory='.'):
    """The clips asked for that do not exist yet, one for each file, at most limit."""
    wanted = set()
    for item in ids:
        if item.startswith('@'):
            with open(item[1:], encoding='utf-8') as fh:
                wanted.update(fh.read().split())
        else:
            wanted.update(item.split(','))
    out = {}
    for clip in clips:
        if speakers and clip['speaker'] not in speakers and clip['voice'] not in speakers:
            continue
        if wanted and clip['id'] not in wanted:
            continue
        if not os.path.exists(os.path.join(directory, clip['file'])):
            out.setdefault(clip['file'], clip)
    return list(out.values())[:limit]


# WAV

def read_wav(data):
    """(samples as floats, rate) of the first channel of a 16-bit or float WAV."""
    if data[:4] != b'RIFF' or data[8:12] != b'WAVE':
        raise ValueError('not a WAV file')
    pos, fmt = 12, None
    while pos + 8 <= len(data):
        name, size = data[pos:pos + 4], struct.unpack_from('<I', data, pos + 4)[0]
        body = data[pos + 8:pos + 8 + size]
        if name == b'data' and not size:
            body = data[pos + 8:]  # a streamed file may leave the length unset
        if name == b'fmt ':
            fmt = struct.unpack_from('<HHIIHH', body)
        elif name == b'data' and fmt:
            code, channels, rate, bits = fmt[0], fmt[1], fmt[2], fmt[5]
            kind = {(1, 16): 'h', (3, 32): 'f'}.get((code, bits))
            if not kind:
                raise ValueError(f'unsupported WAV encoding {code}/{bits}')
            values = array.array(kind)
            values.frombytes(body[:len(body) - len(body) % values.itemsize])
            if sys.byteorder == 'big':
                values.byteswap()
            scale = 32768.0 if kind == 'h' else 1.0
            return [v / scale for v in values[::channels]], rate
        pos += 8 + size + size % 2
    raise ValueError('WAV file has no audio')


def write_wav(samples, rate):
    pcm = array.array('h', (int(max(-1.0, min(1.0, v)) * 32767) for v in samples))
    if sys.byteorder == 'big':
        pcm.byteswap()
    data = pcm.tobytes()
    return (b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' +
            struct.pack('<IHHIIHH', 16, 1, 1, rate, rate * 2, 2, 16) + b'data' + struct.pack('<I', len(data)) + data)


def trim(samples, rate):
    loud = [i for i, v in enumerate(samples) if abs(v) > QUIET]
    if not loud:
        return []
    margin = int(rate * MARGIN)
    return samples[max(0, loud[0] - margin):loud[-1] + margin]


def keep(raw, path):
    """Check, trim and store what the model returned."""
    samples, rate = read_wav(raw)
    samples = trim(samples, rate)
    if not samples:
        raise ValueError('the model returned silence')
    write_atomic(path, write_wav(samples, rate))


# Requests

def request_for(clip, ref, ref_text):
    """A line cloned from its voice's clip."""
    options = {'seed': str(int(clip['key'][:7], 16) + 1)}
    if clip['instruction']:
        options['instruction'], options['guidance_scale'] = clip['instruction'], GUIDANCE
    return {'text': clip['text'], 'voice_ref': ref, 'reference_text': ref_text, 'options': options}


def design_request(voice, ref_text):
    return {'text': ref_text,
            'options': {'instruction': voice['description'], 'guidance_scale': GUIDANCE, 'seed': str(voice['seed'])}}


class Server:
    """A running audiocpp_server."""

    def __init__(self, url, model_id, timeout, jobs):
        self.url, self.model_id, self.timeout, self.jobs = url.rstrip('/'), model_id, timeout, jobs

    def _one(self, request, path):
        body = dict(request, model=self.model_id, input=request['text'])
        del body['text']
        post = urllib.request.Request(f'{self.url}/v1/audio/speech', json.dumps(body).encode(),
                                      {'Content-Type': 'application/json'})
        with urllib.request.urlopen(post, timeout=self.timeout) as reply:
            keep(reply.read(), path)

    def run(self, work, done):
        """work is [(request, path)]; done(path, error or None) is called for each."""
        with concurrent.futures.ThreadPoolExecutor(self.jobs) as pool:
            futures = {pool.submit(self._one, request, path): path for request, path in work}
            for future in concurrent.futures.as_completed(futures):
                error = future.exception()
                done(futures[future], None if error is None else str(error))


class Cli:
    """audiocpp_cli, run once for each batch of requests and gone afterwards."""

    def __init__(self, binary, model, backend, timeout, jobs):
        self.binary, self.model, self.backend, self.timeout, self.jobs = binary, model, backend, timeout, jobs

    def run(self, work, done):
        batches = [work[i:i + BATCH] for i in range(0, len(work), BATCH)]
        with concurrent.futures.ThreadPoolExecutor(self.jobs) as pool:
            for future in [pool.submit(self._batch, batch, done) for batch in batches]:
                future.result()

    def _batch(self, batch, done):
        """A request that fails ends the run, so what is left after it goes to another."""
        failures = 0
        while batch and failures < 3:
            batch, error = self._once(batch, done)
            if batch:
                done(batch[0][1], error)
                batch, failures = batch[1:], failures + 1
        for _, path in batch:
            done(path, 'given up after repeated failures')

    def _once(self, batch, done):
        """Run one audiocpp_cli: (requests it did not finish, why).

        Its report of each request is buffered when piped, so progress is read from the
        files it writes, one as each request ends."""
        with tempfile.TemporaryDirectory() as tmp:
            requests = os.path.join(tmp, 'requests.json')
            with open(requests, 'w', encoding='utf-8') as fh:
                json.dump({'requests': [dict(r, id=str(i)) for i, (r, _) in enumerate(batch)]}, fh)
            command = [self.binary, '--task', 'tts', '--family', 'breeze_tts', '--model', self.model,
                       '--backend', self.backend, '--session-option', 'breeze_tts.bf16_activations=on',
                       '--request-sequence', requests, '--out-dir', tmp]
            unfinished, error = dict(enumerate(batch)), None
            with open(os.path.join(tmp, 'log'), 'w+', encoding='utf-8', errors='replace') as log:
                process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
                deadline = time.monotonic() + self.timeout
                try:
                    while True:
                        ended = process.poll() is not None
                        for index, (_, path) in list(unfinished.items()):
                            raw = whole_wav(os.path.join(tmp, f'{index}.wav'))
                            if raw is None:
                                continue
                            try:
                                keep(raw, path)
                                done(path, None)
                            except (OSError, ValueError) as problem:
                                done(path, str(problem))
                            del unfinished[index]
                            deadline = time.monotonic() + self.timeout  # each request has its own limit
                        if ended:
                            break
                        if time.monotonic() > deadline:
                            error = f'no request finished for {self.timeout:.0f} s'
                            break
                        time.sleep(0.2)
                finally:
                    if process.poll() is None:
                        process.kill()
                        process.wait()
                log.seek(0)
                tail = ' | '.join(line.strip() for line in collections.deque(log, maxlen=3))
            return list(unfinished.values()), error or f'audiocpp_cli exit {process.returncode}: {tail}'


def whole_wav(path):
    """The bytes of a WAV file that has been written out, else None."""
    try:
        with open(path, 'rb') as fh:
            raw = fh.read()
    except OSError:
        return None
    if len(raw) < 44 or raw[:4] != b'RIFF' or struct.unpack_from('<I', raw, 4)[0] + 8 > len(raw):
        return None
    return raw


def generate(directory, backend, speakers=(), ids=(), limit=None, server_dir=None, log=print):
    """Make the missing clips asked for; returns (made, failed)."""
    cast = load_voices(directory)
    clips, _ = plan(directory)
    chosen = select(clips, speakers, ids, limit, directory)
    chosen.sort(key=lambda c: c['voice'])  # the model keeps the last reference clip it prepared
    ref_text = cast['ref_text']
    refs = {c['voice']: ref_name(c['voice'], cast['voices'][c['voice']], ref_text) for c in chosen}
    failed, made = [], []
    designs = [(design_request(cast['voices'][v], ref_text), os.path.join(directory, 'voices', name))
               for v, name in refs.items() if not os.path.exists(os.path.join(directory, 'voices', name))]

    def designed(path, error):
        if error:
            failed.append(path)
            log(f'design {os.path.basename(path)}: {error}')

    def said(path, error):
        if error:
            failed.append(path)
            log(f'{os.path.relpath(path, directory)}: {error}')
        else:
            made.append(path)
            log(f'{len(made)}/{len(chosen)} {os.path.relpath(path, directory)}')

    started = time.monotonic()
    if designs:
        backend.run(designs, designed)
        log(f'designed {len(designs)} voices in {time.monotonic() - started:.0f} s')
    work = []
    for clip in chosen:
        local = os.path.join(directory, 'voices', refs[clip['voice']])
        if os.path.exists(local):
            ref = os.path.join(server_dir, refs[clip['voice']]) if server_dir else os.path.abspath(local)
            work.append((request_for(clip, ref, ref_text), os.path.join(directory, clip['file'])))
    if server_dir and designs:
        log(f'copy {os.path.join(directory, "voices")} to {server_dir} on the server, then run this again')
        return 0, len(failed)
    started = time.monotonic()
    backend.run(work, said)
    write_manifest(directory, clips)
    log(f'made {len(made)} clips in {time.monotonic() - started:.0f} s, {len(failed)} failed')
    return len(made), len(failed)


def seconds_of(path):
    with open(path, 'rb') as fh:
        samples, rate = read_wav(fh.read())
    return len(samples) / rate


def read_manifest(directory):
    path = os.path.join(directory, 'audio', 'manifest.jsonl')
    if not os.path.exists(path):
        return []
    with open(path, encoding='utf-8') as fh:
        return [json.loads(line) for line in fh if line.strip()]


def write_manifest(directory, clips):
    """Every clip of the script that has its file."""
    known = {r['file']: r['seconds'] for r in read_manifest(directory)}
    out = []
    for clip in clips:
        path = os.path.join(directory, clip['file'])
        if not os.path.exists(path):
            continue
        if clip['file'] not in known:
            known[clip['file']] = round(seconds_of(path), 3)
        out.append(json.dumps({'id': clip['id'], 'speaker': clip['speaker'], 'voice': clip['voice'], 'key': clip['key'],
                               'file': clip['file'], 'seconds': known[clip['file']], 'chars': len(clip['text'])},
                              ensure_ascii=False) + '\n')
    write_atomic(os.path.join(directory, 'audio', 'manifest.jsonl'), ''.join(out).encode())


# Check

def measure(samples, rate):
    peak = max((abs(v) for v in samples), default=0.0)
    rms = math.sqrt(sum(v * v for v in samples) / len(samples)) if samples else 0.0
    step, longest, run = max(1, rate // 50), 0, 0
    for i in range(0, len(samples), step):
        run = run + 1 if max(abs(v) for v in samples[i:i + step]) <= QUIET else 0
        longest = max(longest, run)
    clipped = sum(abs(v) >= 0.999 for v in samples) / max(1, len(samples))
    return {'seconds': len(samples) / rate, 'peak': peak, 'dbfs': 20 * math.log10(rms) if rms else -120.0,
            'gap': longest * step / rate, 'clipped': clipped}


def problems(found, chars):
    """What is wrong with a clip of so many characters, as measured."""
    out = []
    seconds = found['seconds']
    if found['peak'] < 0.05:
        out.append('silent')
    elif found['dbfs'] < -40:
        out.append('very quiet')
    if found['gap'] > 2.5:
        out.append(f'{found["gap"]:.1f} s of silence inside')
    if found['clipped'] > 0.001:
        out.append('clipped')
    # speech runs at 10 to 20 characters a second; short lines are mostly margin
    if chars >= 25 and chars / seconds > 28:
        out.append('too short for its text')
    if seconds > 3 + chars / 7:
        out.append('too long for its text')
    return out


def words(text):
    return re.findall(r"[a-z0-9']+", text.lower().replace('’', "'"))


def match_rate(said, heard):
    """The share of the words to be said that the transcript has, in order."""
    want, got = words(said), words(heard)
    if not want:
        return 1.0
    return sum(b.size for b in difflib.SequenceMatcher(None, want, got, autojunk=False).get_matching_blocks()) / len(want)


def transcribe(binary, model, backend, paths, timeout):
    """{path: text} from audiocpp_cli's parakeet."""
    with tempfile.TemporaryDirectory() as tmp:
        for i, path in enumerate(paths):
            os.symlink(os.path.abspath(path), os.path.join(tmp, f'{i:06}.wav'))
        done = subprocess.run([binary, '--task', 'asr', '--family', 'parakeet_tdt', '--model', model, '--backend',
                               backend, '--batch-audio-dir', tmp], capture_output=True, text=True, errors='replace',
                              timeout=timeout, check=True)
    heard, current = {}, None
    for line in done.stdout.splitlines():
        name, _, value = line.partition('=')
        if name == 'request_id':
            current = int(re.search(r'\d+', value).group())
        elif name == 'text_output' and current is not None:
            heard[paths[current]] = value
    return heard


def check(directory, asr=None):
    """The report on every clip in the manifest. asr(paths) -> {path: text} adds a round trip."""
    records = {r['file']: r for r in read_manifest(directory)}
    out, measured, flagged = [], [], 0
    heard = asr([os.path.join(directory, f) for f in records]) if asr and records else None
    texts = {c['file']: c['text'] for c in plan(directory)[0]} if heard is not None else {}
    rates = []
    for file, record in sorted(records.items()):
        with open(os.path.join(directory, file), 'rb') as fh:
            found = measure(*read_wav(fh.read()))
        measured.append((found, record['chars']))
        wrong = problems(found, record['chars'])
        if heard is not None and file in texts:  # not a clip the script has moved on from
            rate = match_rate(texts[file], heard.get(os.path.join(directory, file), ''))
            rates.append(rate)
            if rate < 0.6:
                wrong.append(f'transcript has {rate:.0%} of the words')
        if wrong:
            flagged += 1
            out.append(f'{record["id"]} {file}: {", ".join(wrong)}')
    if measured:
        seconds = sum(m['seconds'] for m, _ in measured)
        chars = sum(c for _, c in measured)
        levels = sorted(m['dbfs'] for m, _ in measured)
        out.append(f'{len(measured)} clips, {seconds:.1f} s of audio, {chars / seconds:.1f} characters a second')
        out.append(f'loudness dBFS: min {levels[0]:.1f}, median {levels[len(levels) // 2]:.1f}, max {levels[-1]:.1f}')
    if rates:
        out.append(f'transcript word match: mean {sum(rates) / len(rates):.1%}, '
                   f'{sum(r == 1 for r in rates)} of {len(rates)} exact')
    out.append(f'{flagged} flagged')
    return ''.join(f'{line}\n' for line in out)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--dir', default=default_dir())
    commands = parser.add_subparsers(dest='command', required=True)
    voices = commands.add_parser('voices', help='write voices.json from the cast sheet')
    voices.add_argument('--reroll', action='append', default=[], metavar='VOICE', help='a new take of a voice')
    gen = commands.add_parser('generate', help='make the clips that are missing')
    gen.add_argument('--server', help='URL of a running audiocpp_server')
    gen.add_argument('--model-id', default='breeze', help="the speech model's id on the server")
    gen.add_argument('--server-dir', help='where the server has a copy of DIR/voices')
    gen.add_argument('--speaker', action='append', default=[], help='a cast entry or voice id')
    gen.add_argument('--ids', action='append', default=[], help='line ids, comma separated, or @file')
    gen.add_argument('--limit', type=int, help='at most this many clips')
    gen.add_argument('--jobs', type=int, default=1, help='requests or audiocpp_cli runs at once')
    gen.add_argument('--timeout', type=float, default=120, help='seconds one request may take')
    gen.add_argument('--dry-run', action='store_true', help='print what would be sent')
    chk = commands.add_parser('check', help='measure the clips')
    chk.add_argument('--transcribe', action='store_true', help='transcribe each clip and compare')
    chk.add_argument('--asr-model', default=os.environ.get('XENOGEARS_ASR_MODEL'), help='parakeet GGUF')
    for one in (gen, chk):
        one.add_argument('--cli', default='audiocpp_cli', help='the audiocpp_cli to run')
        one.add_argument('--backend', default='metal' if sys.platform == 'darwin' else 'cuda')
    gen.add_argument('--model', default=os.environ.get('XENOGEARS_TTS_MODEL'), help='Breeze TTS 2 GGUF')
    args = parser.parse_args(argv)

    if args.command == 'voices':
        made = build_voices(args.dir, args.reroll)
        pooled = sum(name.startswith('pool:') for name in made['voices'])
        print(f'{len(made["voices"])} voices: {len(made["voices"]) - pooled} of their own, {pooled} shared by npcs; '
              f'{len(made["speakers"])} cast entries mapped to one of their own')
    elif args.command == 'check':
        asr = None
        if args.transcribe:
            if not args.asr_model:
                parser.error('--transcribe needs --asr-model')
            asr = lambda paths: transcribe(args.cli, args.asr_model, args.backend, paths, 60 + 10 * len(paths))
        print(check(args.dir, asr), end='')
    elif args.dry_run:
        clips, left_out = plan(args.dir)
        chosen = select(clips, args.speaker, args.ids, args.limit, args.dir)
        for clip in chosen:
            print(json.dumps({k: clip[k] for k in ('id', 'voice', 'file', 'text', 'instruction')}, ensure_ascii=False))
        print(f'{len(chosen)} to make, {sum(len(c["text"]) for c in chosen)} characters, '
              f'{sum(bool(c["instruction"]) for c in chosen)} with a direction, '
              f'{len({c["voice"] for c in chosen})} voices', file=sys.stderr)
        for why, count in left_out.most_common():
            print(f'left out, {why}: {count}', file=sys.stderr)
    else:
        if args.server:
            backend = Server(args.server, args.model_id, args.timeout, args.jobs)
        elif args.model:
            backend = Cli(args.cli, args.model, args.backend, args.timeout, args.jobs)
        else:
            parser.error('give --server URL, or --model FILE for audiocpp_cli')
        _, failed = generate(args.dir, backend, args.speaker, args.ids, args.limit, args.server_dir,
                             lambda line: print(line, flush=True))
        return 1 if failed else 0
    return 0


if __name__ == '__main__':
    sys.exit(main())
