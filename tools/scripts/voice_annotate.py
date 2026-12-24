#!/usr/bin/env python3
"""Turn the voice manifest into a voice-acting script: who says each line, and how.

    python3 tools/scripts/voice_annotate.py prepare        # speakers and scene packets
    python3 tools/scripts/voice_annotate.py view 7         # a packet, compactly
    python3 tools/scripts/voice_annotate.py prompt 7       # the prompt for packet 007
    python3 tools/scripts/voice_annotate.py check 7        # is its annotation file valid?
    python3 tools/scripts/voice_annotate.py merge [7 ...]  # write script.jsonl
    python3 tools/scripts/voice_annotate.py cast           # lines per speaker, sheet coverage
    python3 tools/scripts/voice_annotate.py cast-prepare   # packets to cast the speakers from
    python3 tools/scripts/voice_annotate.py cast-check     # is cast.json valid?
    python3 tools/scripts/voice_annotate.py cast-pools     # share voices among the npcs

Everything lives in one directory (--dir, else XENOGEARS_VOICE_DIR, else build/voice)
and all of it is game data: manifest.jsonl (voice_script.py's), and what this writes.

  speakers.json       the canonical speaker names
  review.tsv          the speaker labels that were merged or distrusted, to look over
  overrides.json      yours, optional: {"labels": {"a label": "Name" or false},
                      "segments": {"f1.2.0": "Name"}}. labels acts on prepare;
                      segments names the speaker of single lines, on merge:
                      a canonical name, or one that has its own cast.json entry
  packets/NNN.jsonl   scenes to annotate, about PACKET_CHARS of text each
  annotations/NNN.jsonl  one annotation per packet line that has an "id"
  script.jsonl        every segment to voice with its speaker and delivery
  cast.json, cast/    the cast sheet and what goes into it (voice_cast.py)
  forms.json          which form speaks each line of a speaker with two (voice_cast.py)

A speaker is resolved from the label the line carries, else from its portrait (a face
id whose labelled lines are nearly all one name's, first within the map), else from the
script actor that opens it (the same, within its map only), else not at all.
"""

import argparse
import collections
import json
import os
import re
import sys

import voice_cast

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PROMPT = os.path.join(ROOT, 'tools', 'scripts', 'voice_annotator_prompt.txt')

PACKET_CHARS = 30000
RARE_LABEL = 2  # a label this rare is checked for being a typo or no name at all
COMMON_LABEL = 20  # one this common can have typos
DOMINANCE = 0.9  # the share of labelled lines a name needs to claim a face or an actor
SURE = 0.98  # and the share from which a face is certain
FACE_SAMPLES = 3
ACTOR_SAMPLES = 2
PARTICLES = {'of', 'the', 'in', 'de', 'and'}

FIELDS = ('id', 'speaker', 'speaker_conf', 'voice', 'delivery', 'emphasis', 'skip')
DEFAULTS = {'voice': None, 'delivery': '', 'emphasis': None, 'skip': False}
CONFIDENCE = ('high', 'medium', 'low')
DELIVERY_WORDS = 8
DELIVERY_CHARS = 60


def read_jsonl(path):
    with open(path, encoding='utf-8') as fh:
        return [json.loads(line) for line in fh if line.strip()]


def write_jsonl(path, rows):
    with open(path, 'w', encoding='utf-8') as fh:
        for row in rows:
            fh.write(json.dumps(row, ensure_ascii=False, separators=(',', ':')) + '\n')


def write_json(path, value):
    with open(path, 'w', encoding='utf-8') as fh:
        json.dump(value, fh, ensure_ascii=False, indent=1)
        fh.write('\n')


def voiceable(record):
    return not (record.get('test_menu') or record.get('dummy_glyph') or record['non_verbal'])


def place(record):
    """('field', map) or ('battle', event): where a segment is."""
    return record['source'], record['map' if record['source'] == 'field' else 'event']


def order(record):
    source, number = place(record)
    return source != 'field', number, record['dialog'], record['segment']


def segment_id(record):
    source, number = place(record)
    return f'{source[0]}{number}.{record["dialog"]}.{record["segment"]}'


def only_face(record):
    """The one portrait every script that opens the segment gives it, or None."""
    found = {f for site in record['sites'] for f in site['faces']}
    return record['faces'][0] if len(found) == 1 and len(record['faces']) == 1 else None


def box_actor(record):
    """The one actor the segment's box belongs to, or None."""
    found = {site.get('speaker', site['actor']) for site in record['sites']}
    actor = found.pop() if len(found) == 1 else None
    return actor if isinstance(actor, int) else None


# Canonical names

def tidy(label):
    """A label without stray quote marks and punctuation."""
    label = re.sub(r'\s+', ' ', label).strip(' .,:;!-')
    if len(label) > 1 and label[0] == label[-1] == "'":
        label = label[1:-1].strip()
    return label


def fold(label):
    return re.sub(r'[^a-z0-9]', '', label.lower())


def one_slip(a, b):
    """Whether b is a with one letter wrong, missing, added or swapped with the next."""
    if a == b or abs(len(a) - len(b)) > 1:
        return False
    start = 0
    while start < min(len(a), len(b)) and a[start] == b[start]:
        start += 1
    a, b = a[start:], b[start:]
    if len(a) != len(b):
        return (a[1:] == b) if len(a) > len(b) else (b[1:] == a)
    return a[1:] == b[1:] or (a[:2] == b[1::-1] and a[2:] == b[2:])


def not_a_name(label):
    """Whether a label is shaped like the start of a sentence rather than a name."""
    words = label.split(' ')
    return len(words) > 1 and any(w[:1].islower() and w not in PARTICLES for w in words[1:])


def canonical_labels(records, overrides):
    """({label as extracted: canonical name or None}, [review rows])."""
    counts = collections.Counter(r['speaker_label'] for r in records if r['speaker_label'] and voiceable(r))
    faces = collections.defaultdict(collections.Counter)  # fold -> faces
    for r in records:
        if r['speaker_label'] and only_face(r) is not None:
            faces[fold(tidy(r['speaker_label']))][only_face(r)] += 1

    names, review, groups = {}, [], collections.defaultdict(collections.Counter)
    for label, count in counts.items():
        if label in overrides:
            names[label] = overrides[label] or None
        elif '{' in label:
            names[label] = None
            review.append((label, count, 'name from a variable', ''))
        else:
            groups[fold(tidy(label))][label] += count
    total = {key: sum(group.values()) for key, group in groups.items()}
    spelled = {}
    for key, group in groups.items():
        spellings = collections.Counter()
        for label, count in group.items():
            spellings[tidy(label)] += count
        spelled[key] = max(spellings, key=lambda s: (spellings[s], s))

    merged = {}
    for key, name in spelled.items():
        head = fold(name.split(' - ')[0])
        words = name.split(' ')
        last = fold(words[-1])
        if ' - ' in name and head in spelled:
            merged[key] = head, 'alias'
        elif len(words) > 1 and last != key and last in spelled and total[last] >= total[key] \
                and faces[last] and faces[last].most_common(1)[0][0] in faces[key]:
            merged[key] = last, 'alias'
        elif total[key] <= RARE_LABEL and len(words) == 1 and len(key) >= 4:
            near = [other for other in spelled if total[other] >= COMMON_LABEL
                    and other[0] == key[0] and one_slip(key, other)]
            if len(near) == 1:
                merged[key] = near[0], 'typo'

    for key, group in groups.items():
        target, verdict = merged.get(key, (key, None))
        name = spelled[target]
        if not verdict and total[key] <= RARE_LABEL and not_a_name(name):
            name, verdict = None, 'suspect: not used as a name'
        for label, count in group.items():
            names[label] = name
            if verdict:
                review.append((label, count, verdict, name or ''))
    return names, sorted(review, key=lambda row: (row[2], -row[1], row[0]))


# Speakers

def claim(counter, samples):
    """(name, share, count) when one name dominates the counter, else None."""
    if not counter:
        return None
    name, count = counter.most_common(1)[0]
    total = sum(counter.values())
    share = count / total
    return (name, share, total) if total >= samples and share >= DOMINANCE else None


class Speakers:
    """What the labelled lines say about faces and actors."""

    def __init__(self, records, names):
        self.names = names
        self.faces = collections.defaultdict(collections.Counter)
        self.local_faces = collections.defaultdict(collections.Counter)
        self.actors = collections.defaultdict(collections.Counter)
        for r in records:
            name = self.label(r)
            if not name or r.get('test_menu'):
                continue
            if only_face(r) is not None:
                self.faces[only_face(r)][name] += 1
                self.local_faces[place(r), only_face(r)][name] += 1
            if box_actor(r) is not None:
                self.actors[place(r), box_actor(r)][name] += 1

    def label(self, record):
        return self.names.get(record['speaker_label']) if record['speaker_label'] else None

    def resolve(self, record):
        """(speaker or None, source, confidence or None)"""
        name = self.label(record)
        if name:
            return name, 'label', 'high'
        face = only_face(record)
        if face is not None:
            found = claim(self.local_faces.get((place(record), face)), FACE_SAMPLES) \
                or claim(self.faces.get(face), FACE_SAMPLES)
            if found:
                return found[0], 'face', 'high' if found[1] >= SURE else 'medium'
        actor = box_actor(record)
        if actor is not None:
            found = claim(self.actors.get((place(record), actor)), ACTOR_SAMPLES)
            if found:
                return found[0], 'actor', 'medium' if found[2] > ACTOR_SAMPLES else 'low'
        return None, 'none', None

    def resolved_faces(self):
        """(faces with a labelled line, those one name claims)"""
        return len(self.faces), sum(claim(c, FACE_SAMPLES) is not None for c in self.faces.values())


def spoken(record, names):
    """What is voiced: a label that turned out to be no name is part of the sentence."""
    label = record['speaker_label']
    if label and not names.get(label) and '{' not in label and record['text'].startswith(label):
        return record['text']
    return record['spoken_text']


def without_choices(text, options):
    """The line without the rows the player picks from, which nobody says."""
    # a quote that closes before the end closes the speech: the rest is the menu
    if text.count('"') % 2 and not text.startswith('"'):
        return text[:text.rindex('"')].rstrip()
    rest = text
    for option in reversed(options):
        words = re.sub(' +', ' ', option).strip(' "')
        pattern = re.sub(r'\\\{name:\w+\\\}', r'\\S+', re.escape(words))
        rest = re.sub(f'(?:{pattern})["\\s]*$', '', rest)
    if rest == text:
        return text
    return rest.rstrip()


def resolve(records, overrides):
    """(segments to voice in scene order, Speakers, review rows)"""
    names, review = canonical_labels(records, overrides)
    speakers = Speakers(records, names)
    segments = []
    for r in sorted(filter(voiceable, records), key=order):
        speaker, source, confidence = speakers.resolve(r)
        text, choice = spoken(r, names), r['choice']['options'] if r['choice'] else None
        if choice:
            text = without_choices(text, choice)
        if not text:
            continue  # a menu and nothing else
        segments.append({'id': segment_id(r), 'place': place(r), 'dialog': r['dialog'], 'page': r['segment'],
                         'speaker': speaker, 'speaker_source': source, 'confidence': confidence,
                         'actor': box_actor(r), 'face': only_face(r), 'text': text, 'choice': choice})
    return segments, speakers, review


# Packets

def duplicates(segments):
    """{id: the id of the earlier segment whose annotation it takes}. A line of an
    unresolved speaker is only the same line when the same actor of the same map says it."""
    first, found = {}, {}
    for s in segments:
        key = (s['text'], s['speaker']) if s['speaker'] else (s['text'], None, s['place'], s['actor'])
        if key in first:
            found[s['id']] = first[key]
        else:
            first[key] = s['id']
    return found


def packet_line(segment, duplicate):
    source, number = segment['place']
    line = {} if duplicate else {'id': segment['id']}
    line.update({'map' if source == 'field' else 'battle': number, 'dialog': segment['dialog'],
                 'page': segment['page'], 'speaker': segment['speaker']})
    if duplicate:
        line['ctx'] = True
    else:
        line['src'] = segment['speaker_source']
        for name in ('actor', 'face', 'choice'):
            if segment[name] is not None:
                line[name] = segment[name]
    line['text'] = segment['text']
    return line


def packets(segments, dups, limit=PACKET_CHARS):
    """[[packet line]]: whole maps together, a map only being split when it alone is over
    the limit. Duplicates are shown, without an id, in dialogs that have lines to do."""
    active = {(s['place'], s['dialog']) for s in segments if s['id'] not in dups}
    maps = collections.defaultdict(list)
    for s in segments:
        if (s['place'], s['dialog']) in active:
            maps[s['place']].append(s)

    def size(rows):
        return sum(len(s['text']) for s in rows)

    out, current, used = [], [], 0

    def flush():
        nonlocal current, used
        if current:
            out.append(current)
        current, used = [], 0

    for rows in maps.values():
        if used + size(rows) > limit:
            flush()
        for s in rows:
            # only reached for a map that is over the limit by itself
            if current and used + len(s['text']) > limit:
                flush()
            current.append(s)
            used += len(s['text'])
    flush()
    return [[packet_line(s, s['id'] in dups) for s in rows] for rows in out]


def load_overrides(directory, part='labels'):
    path = os.path.join(directory, 'overrides.json')
    if not os.path.exists(path):
        return {}
    with open(path, encoding='utf-8') as fh:
        return json.load(fh).get(part, {})


def prepare(directory, limit=PACKET_CHARS):
    records = read_jsonl(os.path.join(directory, 'manifest.jsonl'))
    segments, speakers, review = resolve(records, load_overrides(directory))
    dups = duplicates(segments)
    made = packets(segments, dups, limit)

    lines = collections.Counter(s['speaker'] for s in segments if s['speaker'])
    write_json(os.path.join(directory, 'speakers.json'),
               {'speakers': [{'name': n, 'lines': c} for n, c in lines.most_common()]})
    with open(os.path.join(directory, 'review.tsv'), 'w', encoding='utf-8') as fh:
        fh.write('label\tlines\tverdict\tused as\n')
        fh.writelines('\t'.join(map(str, row)) + '\n' for row in review)

    target = os.path.join(directory, 'packets')
    os.makedirs(target, exist_ok=True)
    os.makedirs(os.path.join(directory, 'annotations'), exist_ok=True)
    for name in os.listdir(target):
        if re.fullmatch(r'\d+\.jsonl', name):
            os.remove(os.path.join(target, name))
    for number, rows in enumerate(made, 1):
        write_jsonl(os.path.join(target, f'{number:03}.jsonl'), rows)
    write_json(os.path.join(target, 'segments.json'), {'segments': segments, 'duplicates': dups})

    total, chars = len(segments), sum(len(s['text']) for s in segments)
    print(f'to voice: {total} segments, {chars} characters')
    for source in ('label', 'face', 'actor', 'none'):
        rows = [s for s in segments if s['speaker_source'] == source]
        print(f'  speaker from {source}: {len(rows)} ({len(rows) / max(total, 1):.1%}), '
              f'{sum(len(s["text"]) for s in rows)} characters')
    seen, claimed = speakers.resolved_faces()
    print(f'faces with a labelled line: {seen}, of which {claimed} resolve to one name '
          f'(at least {DOMINANCE:.0%} of at least {FACE_SAMPLES} lines)')
    print(f'canonical speakers: {len(lines)}; labels to review: {len(review)}')
    ids = sum('id' in line for rows in made for line in rows)
    print(f'packets: {len(made)}, {ids} lines to annotate, {len(dups)} duplicates inherit')


def view(packet):
    """A packet as compact text: a heading per map, then `id speaker actor face | text`.
    A speaker ending in ~face or ~actor was inferred that way, ? is unresolved."""
    out, at = [], None
    for line in packet:
        where = ('map', line['map']) if 'map' in line else ('battle', line['battle'])
        if where != at:
            out.append(f'== {where[0]} {where[1]}')
            at = where
        if line.get('ctx'):
            parts = [f'(ctx {line["dialog"]}.{line["page"]})', line['speaker'] or '?']
        else:
            source = line['src']
            parts = [line['id'], '?' if source == 'none' else
                     line['speaker'] + ('' if source == 'label' else f'~{source}')]
            parts += [f'{name[0]}{line[name]}' for name in ('actor', 'face') if name in line]
        out.append(' '.join(parts) + ' | ' + line['text'])
        if line.get('choice'):
            out.append('    choice: ' + ' / '.join(line['choice']))
    return ''.join(row + '\n' for row in out)


# Annotations

def problems_with(annotation, line, canon):
    """What is wrong with one annotation of a packet line."""
    found = []
    extra = set(annotation) - set(FIELDS)
    if extra:
        found.append(f'unknown field(s) {", ".join(sorted(extra))}')
    a = dict(DEFAULTS, **annotation)
    speaker = a.get('speaker')
    npc = isinstance(speaker, str) and speaker.startswith('npc:')
    if not isinstance(speaker, str) or not (speaker in canon or speaker in ('narration', 'unknown')
                                            or (npc and speaker[4:].strip())):
        found.append('speaker is not a canonical name, npc:<role>, narration or unknown')
    if a.get('speaker_conf') not in CONFIDENCE:
        found.append('speaker_conf is not high, medium or low')
    if a['voice'] is not None and not (npc and isinstance(a['voice'], str)):
        found.append('voice is only for npc speakers, as a string')
    delivery = a['delivery']
    if not isinstance(delivery, str):
        found.append('delivery is not a string')
    elif len(delivery.split()) > DELIVERY_WORDS or len(delivery) > DELIVERY_CHARS:
        found.append(f'delivery is over {DELIVERY_WORDS} words or {DELIVERY_CHARS} characters')
    emphasis = a['emphasis']
    if emphasis is not None and not (isinstance(emphasis, str) and emphasis
                                     and emphasis.lower() in line['text'].lower()):
        found.append('emphasis is not null or words of the line')
    if not isinstance(a['skip'], bool):
        found.append('skip is not true or false')
    return found


def check_packet(packet, path, canon):
    """({id: annotation}, [failure]) of one packet's annotation file."""
    lines = {line['id']: line for line in packet if 'id' in line}
    if not os.path.exists(path):
        return {}, [f'not annotated: no {os.path.basename(path)}']
    found, failures = {}, []
    with open(path, encoding='utf-8') as fh:
        for number, text in enumerate(fh, 1):
            if not text.strip():
                continue
            try:
                annotation = json.loads(text)
                key = annotation['id']
                line = lines.get(key)
            except (ValueError, KeyError, TypeError):
                failures.append(f'line {number}: not a JSON object with an id')
                continue
            if line is None:
                failures.append(f'line {number}: unknown id {key}')
            elif key in found:
                failures.append(f'line {number}: {key} annotated twice')
            else:
                found[key] = dict(DEFAULTS, **annotation)
                failures += [f'line {number}: {key}: {p}' for p in problems_with(annotation, line, canon)]
    missing = [key for key in lines if key not in found]
    if missing:
        failures.append(f'{len(missing)} ids not annotated, first {", ".join(missing[:5])}')
    return found, failures


def canonical_speakers(directory):
    with open(os.path.join(directory, 'speakers.json'), encoding='utf-8') as fh:
        return {s['name'] for s in json.load(fh)['speakers']}


def cast_speakers(directory):
    """The names cast.json has an entry for that can speak lines of their own: a way to
    give some of a speaker's lines to another self the game does not name apart."""
    if not os.path.exists(os.path.join(directory, 'cast.json')):
        return set()
    return {name for name, entry in voice_cast.load_sheet(directory).items()
            if '@' not in name and 'form_of' not in entry and not name.startswith(voice_cast.NPC)}


def packet_numbers(directory):
    return sorted(int(n[:-6]) for n in os.listdir(os.path.join(directory, 'packets'))
                  if re.fullmatch(r'\d+\.jsonl', n))


def packet_paths(directory, number):
    return tuple(os.path.join(directory, kind, f'{number:03}.jsonl') for kind in ('packets', 'annotations'))


def measures(packet, found):
    """Counts over one packet's annotations."""
    out = collections.Counter()
    for line in packet:
        a = found.get(line.get('id'))
        if a is None:
            continue
        out['lines'] += 1
        out['with delivery'] += bool(a['delivery'])
        out['with emphasis'] += a['emphasis'] is not None
        out['skipped'] += a['skip'] is True
        if line['speaker'] is None:
            out['unresolved'] += 1
            out['filled'] += a['speaker'] != 'unknown'
        else:
            out['changed'] += a['speaker'] != line['speaker']
    return out


def report_measures(name, counts):
    lines = counts['lines']
    print(f'{name}: {lines} lines; ' + ', '.join(
        f'{key} {counts[key]} ({counts[key] / max(lines, 1):.1%})'
        for key in ('with delivery', 'with emphasis', 'changed', 'filled', 'skipped'))
          + f'; {counts["unresolved"]} came unresolved')


def merge(directory, numbers=()):
    """Write script.jsonl from the packets whose annotations pass; returns the failures."""
    canon = canonical_speakers(directory)
    with open(os.path.join(directory, 'packets', 'segments.json'), encoding='utf-8') as fh:
        index = json.load(fh)
    annotations, failures, total = {}, {}, collections.Counter()
    for number in numbers or packet_numbers(directory):
        packet_path, annotation_path = packet_paths(directory, number)
        packet = read_jsonl(packet_path)
        found, bad = check_packet(packet, annotation_path, canon)
        if bad:
            failures[number] = bad
        else:
            annotations.update(found)
            counts = measures(packet, found)
            report_measures(f'packet {number:03}', counts)
            total += counts

    forms = voice_cast.load_forms(directory)
    overrides = load_overrides(directory, 'segments')
    ids = {s['id'] for s in index['segments']}
    named = canon | cast_speakers(directory) | {'narration', 'unknown'}
    wrong = sorted(k for k, name in overrides.items() if k not in ids or name not in named)
    if wrong:
        raise ValueError(f'overrides.json: unknown segment or speaker: {", ".join(wrong)}')
    script = []
    for s in index['segments']:
        source = index['duplicates'].get(s['id'], s['id'])
        a = annotations.get(source)
        if a is None:
            continue
        where, number = s['place']
        row = {'id': s['id'], 'map' if where == 'field' else 'battle': number, 'dialog': s['dialog'],
               'page': s['page'], 'speaker': a['speaker'], 'speaker_conf': a['speaker_conf'],
               'speaker_source': s['speaker_source'], 'actor': s['actor'], **{k: a[k] for k in DEFAULTS}, 'text': s['text']}
        if source != s['id']:
            row['inherited_from'] = source
        if s['id'] in overrides:
            # voice describes an npc, which an override never names
            row.update(speaker=overrides[s['id']], speaker_conf='high', speaker_source='override', voice=None)
        if s['id'] in forms:
            row['form'] = forms[s['id']]
        script.append(row)
    write_jsonl(os.path.join(directory, 'script.jsonl'), script)

    report_measures('all merged packets', total)
    print(f'script.jsonl: {len(script)} of {len(index["segments"])} segments')
    for number, bad in failures.items():
        print(f'packet {number:03} FAILED ({len(bad)}):')
        for failure in bad[:20]:
            print(f'  {failure}')
        if len(bad) > 20:
            print(f'  and {len(bad) - 20} more')
    return failures


def cast(directory):
    """[(speaker, lines, characters)] of script.jsonl, most lines first. A speaker with
    two forms is counted by form (voice_cast.voiced_by)."""
    has_sheet = os.path.exists(os.path.join(directory, 'cast.json'))
    others = voice_cast.form_entries(voice_cast.load_sheet(directory)) if has_sheet else {}
    forms = voice_cast.load_forms(directory)
    totals = collections.defaultdict(lambda: [0, 0])
    for row in read_jsonl(os.path.join(directory, 'script.jsonl')):
        if not row['skip']:
            # an unclassified line is left to cast-check, and counted under its speaker
            known = row['speaker'] not in others or row['id'] in forms
            for name in voice_cast.voiced_by(row, others, forms) if known else [row['speaker']]:
                entry = totals[name]
                entry[0] += 1
                entry[1] += len(row['text'])
    return sorted(((s, n, c) for s, (n, c) in totals.items()), key=lambda row: (-row[1], row[0]))


def prompt(directory, number):
    with open(PROMPT, encoding='utf-8') as fh:
        template = fh.read()
    packet, output = packet_paths(directory, number)
    values = {'packet': packet, 'output': output, 'speakers': os.path.join(directory, 'speakers.json'),
              'tool': os.path.abspath(__file__), 'directory': directory, 'number': str(number)}
    return re.sub(r'\{\{(\w+)\}\}', lambda m: values[m.group(1)], template)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--dir', default=os.environ.get('XENOGEARS_VOICE_DIR')
                        or os.path.join(ROOT, 'build', 'voice'), help='where the voice data is')
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('prepare', help='resolve speakers and write the scene packets')
    commands.add_parser('prompt', help="print a packet's annotator prompt").add_argument('packet', type=int)
    command = commands.add_parser('view', help='print a packet compactly, to read it')
    command.add_argument('packet', type=int)
    command.add_argument('--from', dest='first', type=int, default=1, help='first line of the view')
    command.add_argument('--lines', type=int, help='how many lines of it')
    commands.add_parser('check', help="validate a packet's annotations").add_argument('packet', type=int)
    commands.add_parser('merge', help='write script.jsonl').add_argument('packet', type=int, nargs='*')
    commands.add_parser('cast', help='lines and characters per speaker, and the cast sheet')
    commands.add_parser('cast-prepare', help='write the casting packets')
    commands.add_parser('cast-check', help='validate cast.json')
    commands.add_parser('cast-pools', help='assign npc voice pools').add_argument(
        '--cap', type=int, default=voice_cast.POOL_CAP, help='most voices in a pool')
    options = parser.parse_args()
    directory = os.path.abspath(options.dir)

    if options.command == 'prepare':
        prepare(directory)
    elif options.command == 'prompt':
        print(prompt(directory, options.packet), end='')
    elif options.command == 'view':
        rows = view(read_jsonl(packet_paths(directory, options.packet)[0])).splitlines(keepends=True)
        start = options.first - 1
        print(''.join(rows[start:start + options.lines if options.lines else None]), end='')
    elif options.command == 'check':
        packet_path, annotation_path = packet_paths(directory, options.packet)
        packet = read_jsonl(packet_path)
        found, bad = check_packet(packet, annotation_path, canonical_speakers(directory))
        for failure in bad:
            print(failure)
        report_measures(f'packet {options.packet:03}', measures(packet, {} if bad else found))
        print('FAILED' if bad else f'OK: {len(found)} annotations')
        return 1 if bad else 0
    elif options.command == 'merge':
        return 1 if merge(directory, options.packet) else 0
    elif options.command == 'cast-prepare':
        named, roles = voice_cast.prepare(directory)
        print(f'casting packets: {named} named speakers, {roles} npc roles')
    elif options.command == 'cast-check':
        failures = voice_cast.check(directory)
        for failure in failures:
            print(failure)
        print(f'FAILED ({len(failures)})' if failures else 'OK')
        return 1 if failures else 0
    elif options.command == 'cast-pools':
        print(voice_cast.pools(directory, options.cap), end='')
    else:
        for speaker, lines, characters in cast(directory):
            print(f'{lines:6} {characters:8}  {speaker}')
        if os.path.exists(os.path.join(directory, 'cast.json')):
            print(voice_cast.coverage(directory), end='')
    return 0


if __name__ == '__main__':
    sys.exit(main())
