"""The cast sheet: what a voice-casting step needs to know about every speaker.
Used through voice_annotate.py (cast-prepare, cast-check, cast-pools, cast).

  cast/named/NNN.json  what the script holds about one named speaker, to cast them from
  cast/npc.jsonl       one line per npc role: where it is, its casting hints, samples
  cast.json            {speaker: entry}, filled in by whoever casts:
                         gender, age, kind, origin, voice, conf, basis, same_as, split
                       A name that covers several people has "split": true and an entry
                       "name@map" (name@b<event> in a battle) for every place it speaks.
                       npc entries need no voice or basis, and carry the pool they share.
                       distinct_from lists entries that must be given a different voice,
                       and each of them lists this one back. form_of makes an entry the
                       second voice of a speaker who has two forms; its name is no
                       speaker of the script, and forms.json says which lines it speaks.
                       Optionally, all three or none: ethnicity, the real-world race or
                       ethnicity the character is depicted or coded as, to help assign a
                       voice (it says nothing about accent); ethnicity_conf; and
                       ethnicity_basis, a comma separated list of what it rests on.
                       Optionally portrait, what the dialog portraits show of the speaker:
                       {faces: face ids, seen: a sentence, gender_seen, age_seen,
                       ethnicity_seen, conf}. It records the picture as read, and may
                       differ from the fields the entry is cast by.
  cast/pools.json      the voice pools, and the pool voice of every npc actor of a map
  forms.json           {segment id: "child", "grown" or "either"} for every line of a
                       speaker with a form_of entry: "child" is voiced by the speaker's
                       own entry, "grown" by the other, "either" by both

kind and origin are the game's own species and nations, nothing from outside it; only
the ethnicity fields look outside.
"""

import collections
import json
import os
import re

GENDERS = ('male', 'female', 'nonbinary-or-unclear', 'n/a')
AGES = ('child', 'teen', 'young-adult', 'adult', 'middle-aged', 'elderly', 'ageless/unclear')
CONFIDENCE = ('high', 'medium', 'low')
ETHNICITIES = ('East Asian', 'South Asian', 'Southeast Asian', 'Middle Eastern', 'Black', 'Latino/Hispanic',
               'white/European', 'mixed or ambiguous', 'ambiguous (anime-default)', 'n/a', 'unclear')
ETHNICITY_BASES = ('portrait/design', 'name', 'cultural styling', 'general knowledge of the game', 'nation default',
                   'official profile', 'fan wiki')
ETHNICITY_FIELDS = ('ethnicity', 'ethnicity_conf', 'ethnicity_basis')
FORMS = ('child', 'grown', 'either')
PORTRAIT_FIELDS = ('faces', 'seen', 'gender_seen', 'age_seen', 'ethnicity_seen', 'conf')
FIELDS = ('gender', 'age', 'kind', 'origin', 'voice', 'conf', 'basis', 'same_as', 'split', 'pool', 'distinct_from', 'form_of',
          'portrait') + ETHNICITY_FIELDS
NPC = 'npc:'
SAMPLES = 40
MENTIONS = 15
NPC_SAMPLES = 5
POOL_CAP = 6  # the most voices one pool is given

# the words casting hints use
HINT_GENDER = (('female', r'\b(female|woman|women|girl|lady|feminine|mother|old woman)\b'),
               ('male', r'\b(male|man|men|boy|masculine|father|gentleman)\b'))
HINT_AGE = (('child', r'\b(child|kid|little|boy|girl)\b'), ('teen', r'\b(teens?|teenage[rd]?|adolescent)\b'),
            ('young-adult', r'\byoung\b(?! (child|boy|girl))'), ('middle-aged', r'\bmiddle[- ]aged?\b'),
            ('elderly', r'\b(elderly|old|(?<!middle[- ])aged(?!-)|grand(ma|pa|mother|father))\b'), ('adult', r'\badult\b'))


def _read_jsonl(path):
    with open(path, encoding='utf-8') as fh:
        return [json.loads(line) for line in fh if line.strip()]


def _write_json(path, value):
    with open(path, 'w', encoding='utf-8') as fh:
        json.dump(value, fh, ensure_ascii=False, indent=1)
        fh.write('\n')


def place_key(row):
    """'12' for field map 12, 'b3' for battle event 3."""
    return str(row['map']) if 'map' in row else f'b{row["battle"]}'


def _spread(rows, limit):
    """Up to limit rows, evenly spaced from the first to the last."""
    if len(rows) <= limit:
        return list(rows)
    return [rows[round(i * (len(rows) - 1) / (limit - 1))] for i in range(limit)]


def _script(directory):
    return [r for r in _read_jsonl(os.path.join(directory, 'script.jsonl')) if not r['skip']]


def _by_speaker(rows):
    out = collections.defaultdict(list)
    for row in rows:
        out[row['speaker']].append(row)
    return out


def hint_attributes(hint):
    """(genders, ages) a free-text casting hint names."""
    text = hint.lower()
    genders = {name for name, pattern in HINT_GENDER if re.search(pattern, text)}
    ages = {name for name, pattern in HINT_AGE if re.search(pattern, text)}
    if 'child' in ages and ages & {'elderly', 'middle-aged', 'adult'}:
        ages.discard('child')  # "old man ... little"
    if ages - {'adult'}:
        ages.discard('adult')  # "adult" only says not a child beside a narrower band
    return genders, ages


def hints_conflict(hints):
    """Whether two hints of one role cannot both be right."""
    parsed = [hint_attributes(h) for h in hints]
    for i, (genders, ages) in enumerate(parsed):
        for other_genders, other_ages in parsed[i + 1:]:
            if genders and other_genders and not genders & other_genders:
                return True
            if ages and other_ages and not ages & other_ages:
                return True
    return False


def prepare(directory):
    """Write cast/named/*.json and cast/npc.jsonl; returns (named speakers, npc roles)."""
    rows = _script(directory)
    with open(os.path.join(directory, 'packets', 'segments.json'), encoding='utf-8') as fh:
        faces = {s['id']: s['face'] for s in json.load(fh)['segments']}
    speakers = _by_speaker(rows)
    named = sorted((s for s in speakers if not s.startswith(NPC) and s not in ('narration', 'unknown')),
                   key=lambda s: (-len(speakers[s]), s))
    target = os.path.join(directory, 'cast', 'named')
    os.makedirs(target, exist_ok=True)
    for name in os.listdir(target):
        if re.fullmatch(r'\d+\.json', name):
            os.remove(os.path.join(target, name))
    for number, speaker in enumerate(named, 1):
        own = speakers[speaker]
        word = re.compile(rf'(?<!\w){re.escape(speaker)}(?!\w)')
        mentions = [r for r in rows if r['speaker'] != speaker and word.search(r['text'])]
        seen = collections.Counter(faces.get(r['id']) for r in own)
        seen.pop(None, None)
        _write_json(os.path.join(target, f'{number:03}.json'), {
            'speaker': speaker, 'lines': len(own), 'characters': sum(len(r['text']) for r in own),
            'maps': dict(collections.Counter(place_key(r) for r in own)),
            'portraits': dict(seen.most_common()),
            'samples': [{'map': place_key(r), 'text': r['text']} for r in _spread(own, SAMPLES)],
            'mentions': [{'map': place_key(r), 'by': r['speaker'], 'text': r['text']}
                         for r in _spread(mentions, MENTIONS)]})

    roles = sorted(s for s in speakers if s.startswith(NPC))
    with open(os.path.join(directory, 'cast', 'npc.jsonl'), 'w', encoding='utf-8') as fh:
        for role in roles:
            own = speakers[role]
            hints = collections.Counter(r['voice'] for r in own if r['voice'])
            actors = sorted({(place_key(r), r['actor']) for r in own}, key=str)
            fh.write(json.dumps({
                'speaker': role, 'lines': len(own), 'characters': sum(len(r['text']) for r in own),
                'actors': [{'map': where, 'actor': actor} for where, actor in actors],
                'hints': dict(hints.most_common()), 'conflict': hints_conflict(list(hints)),
                'samples': [{'map': place_key(r), 'text': r['text']} for r in _spread(own, NPC_SAMPLES)]},
                ensure_ascii=False, separators=(',', ':')) + '\n')
    return len(named), len(roles)


# The sheet

def load_sheet(directory):
    with open(os.path.join(directory, 'cast.json'), encoding='utf-8') as fh:
        return json.load(fh)


def pool_key(entry):
    """What npc voices have to agree on to be shared."""
    gender = {'nonbinary-or-unclear': 'unclear'}.get(entry['gender'], entry['gender'])
    kind = entry['kind'].split(' (')[0]
    return f'{gender}/{entry["age"]}/{kind}'


def _entry_problems(key, entry, sheet):
    npc = key.startswith(NPC)
    found = []
    extra = set(entry) - set(FIELDS)
    if extra:
        found.append(f'unknown field(s) {", ".join(sorted(extra))}')
    for field, allowed in (('gender', GENDERS), ('age', AGES), ('conf', CONFIDENCE)):
        if entry.get(field) not in allowed:
            found.append(f'{field} is not one of {", ".join(allowed)}')
    kind = entry.get('kind')
    if not isinstance(kind, str) or not kind.strip():
        found.append('kind is not a non-empty string')
    if 'origin' not in entry or not (entry['origin'] is None or isinstance(entry['origin'], str) and entry['origin']):
        found.append('origin is not null or a non-empty string')
    for field in ('voice', 'basis'):
        value = entry.get(field)
        if not (isinstance(value, str) and value.strip()) and not (npc and value is None):
            found.append(f'{field} is missing')
    if isinstance(entry.get('basis'), str) and '"' in entry['basis']:
        found.append('basis quotes the script')
    if any(field in entry for field in ETHNICITY_FIELDS):
        for field, allowed in (('ethnicity', ETHNICITIES), ('ethnicity_conf', CONFIDENCE)):
            if entry.get(field) not in allowed:
                found.append(f'{field} is not one of {", ".join(allowed)}')
        value = entry.get('ethnicity_basis')
        if not isinstance(value, str) or not set(value.split(', ')) <= set(ETHNICITY_BASES):
            found.append(f'ethnicity_basis is not made of {", ".join(ETHNICITY_BASES)}')
    if 'portrait' in entry:
        found += _portrait_problems(entry['portrait'])
    if 'same_as' in entry:
        other = entry['same_as']
        if other == key or other not in sheet or 'same_as' in sheet[other]:
            found.append('same_as is not another entry that stands for itself')
    if 'distinct_from' in entry:
        found += _distinct_problems(key, entry, sheet)
    if 'form_of' in entry:
        other = entry['form_of']
        base = sheet.get(other) if isinstance(other, str) else None
        if other == key or not isinstance(base, dict) or {'form_of', 'same_as', 'split'} & set(base):
            found.append('form_of is not another entry that stands for itself')
        elif npc or {'same_as', 'split'} & set(entry):
            found.append('a form is neither an npc nor an alias nor split')
        elif other not in entry.get('distinct_from', ()):
            found.append(f'distinct_from does not name {other}, the other form')
    if not isinstance(entry.get('split', False), bool):
        found.append('split is not true or false')
    if npc and not found and entry.get('pool') != pool_key(entry):
        found.append(f'pool is not {pool_key(entry)}')
    return found


def _portrait_problems(portrait):
    if not isinstance(portrait, dict) or set(portrait) != set(PORTRAIT_FIELDS):
        return [f'portrait does not have exactly {", ".join(PORTRAIT_FIELDS)}']
    found = []
    faces = portrait['faces']
    if not (isinstance(faces, list) and faces and all(type(f) is int and f >= 0 for f in faces)):
        found.append('portrait faces is not a list of face ids')
    if not isinstance(portrait['seen'], str) or not portrait['seen'].strip():
        found.append('portrait seen is missing')
    for field, allowed in (('gender_seen', ('male', 'female', 'unclear')), ('age_seen', AGES[:-1] + ('unclear',)),
                           ('ethnicity_seen', ETHNICITIES), ('conf', CONFIDENCE)):
        if portrait[field] not in allowed:
            found.append(f'portrait {field} is not one of {", ".join(allowed)}')
    return found


def _distinct_problems(key, entry, sheet):
    names = entry['distinct_from']
    if not isinstance(names, list) or not names or not all(isinstance(n, str) for n in names):
        return ['distinct_from is not a list of names']
    found = []
    own = entry.get('same_as', key)
    for name in names:
        other = sheet.get(name)
        if name == key or not isinstance(other, dict):
            found.append(f'distinct_from: {name} is not another entry')
            continue
        if key not in (other.get('distinct_from') or ()):
            found.append(f'distinct_from: {name} does not name {key} back')
        if other.get('same_as', name) == own:
            found.append(f'distinct_from: {name} is the same voice by same_as')
    return found


def form_entries(sheet):
    """{speaker: the entry of their other form}."""
    return {entry['form_of']: key for key, entry in sheet.items() if isinstance(entry, dict) and 'form_of' in entry}


def _unique(pairs):
    seen = collections.Counter(key for key, _ in pairs)
    twice = sorted(key for key, count in seen.items() if count > 1)
    if twice:
        raise ValueError(f'forms.json: {", ".join(twice)} classified more than once')
    return dict(pairs)


def load_forms(directory):
    """forms.json as {segment id: form}, or {} without one."""
    path = os.path.join(directory, 'forms.json')
    if not os.path.exists(path):
        return {}
    with open(path, encoding='utf-8') as fh:
        return json.load(fh, object_pairs_hook=_unique)


def voiced_by(row, others, forms):
    """The speakers whose voice a script row is generated in. others is form_entries()."""
    speaker = row['speaker']
    if speaker not in others:
        return [speaker]
    form = forms[row['id']]
    return ([speaker] if form != 'grown' else []) + ([others[speaker]] if form != 'child' else [])


def _form_problems(directory, sheet, speakers):
    """[failure] of forms.json against the sheet's form_of entries."""
    bases = [e['form_of'] for e in sheet.values() if isinstance(e, dict) and isinstance(e.get('form_of'), str)]
    failures = [f'{base}: more than one form_of entry' for base, n in collections.Counter(bases).items() if n > 1]
    try:
        forms = load_forms(directory)
    except ValueError as error:
        return failures + [str(error)]
    if not isinstance(forms, dict):
        return failures + ['forms.json: not an object']
    wanted = {row['id']: base for base in bases for row in speakers.get(base, ())}
    failures += [f'forms.json: {i} ({wanted[i]}) is not classified' for i in wanted if i not in forms]
    for line, form in forms.items():
        if line not in wanted:
            failures.append(f'forms.json: {line} is not a voiced line of a speaker with two forms')
        elif form not in FORMS:
            failures.append(f'forms.json: {line} is not one of {", ".join(FORMS)}')
    return failures


def check(directory, sheet=None):
    """[failure] of cast.json against script.jsonl."""
    sheet = load_sheet(directory) if sheet is None else sheet
    speakers = _by_speaker(_script(directory))
    failures = []
    for key, entry in sheet.items():
        if not isinstance(entry, dict):
            failures.append(f'{key}: not an object')
            continue
        failures += [f'{key}: {p}' for p in _entry_problems(key, entry, sheet)]
        parent, at, where = key.rpartition('@')
        if 'form_of' in entry:
            if key in speakers:
                failures.append(f'{key}: a form is not a speaker of the script')
        elif not at:
            if key not in speakers:
                failures.append(f'{key}: no such speaker')
        elif not sheet.get(parent, {}).get('split'):
            failures.append(f'{key}: {parent} is not split')
        elif where not in {place_key(r) for r in speakers.get(parent, ())}:
            failures.append(f'{key}: speaks nowhere there')
    for speaker, rows in sorted(speakers.items()):
        if speaker not in sheet:
            failures.append(f'{speaker}: no entry')
        elif sheet[speaker].get('split'):
            missing = sorted({f'{speaker}@{place_key(r)}' for r in rows} - set(sheet))
            failures += [f'{key}: no entry' for key in missing]
    return failures + _form_problems(directory, sheet, speakers)


def entry_key(sheet, row):
    """The sheet entry a script row is voiced by."""
    speaker = row['speaker']
    return f'{speaker}@{place_key(row)}' if sheet[speaker].get('split') else speaker


def coverage(directory):
    """The report on a valid sheet, as text."""
    sheet = load_sheet(directory)
    failures = check(directory, sheet)
    if failures:
        return ''.join(f'{f}\n' for f in failures) + f'cast.json FAILED ({len(failures)})\n'
    rows = _script(directory)
    others, forms = form_entries(sheet), load_forms(directory)
    characters = collections.Counter()
    for row in rows:
        for key in voiced_by(row, others, forms) if row['speaker'] in others else [entry_key(sheet, row)]:
            characters[key] += len(row['text'])
    out = [f'cast sheet: {len(characters)} speakers, {sum(characters.values())} characters']
    pictured = [k for k in characters if 'portrait' in sheet[k]]
    out.append(f'with a portrait: {len(pictured)} speakers, {sum(characters[k] for k in pictured)} characters')
    for field, allowed in (('gender', GENDERS), ('age', AGES), ('conf', CONFIDENCE),
                           ('ethnicity', ETHNICITIES + (None,)), ('ethnicity_conf', CONFIDENCE + (None,))):
        out.append(f'by {field}:')
        for value in allowed:
            keys = [k for k in characters if sheet[k].get(field) == value]
            out.append(f'  {value or "(unset)":25} {len(keys):5} speakers '
                       f'{sum(characters[k] for k in keys):8} characters')
    for base, other in sorted(others.items()):
        out.append(f'forms of {base} ("either" lines are voiced in both):')
        own = [r for r in rows if r['speaker'] == base]
        for title, wanted in ((base, ('child', 'either')), (other, ('grown', 'either')),
                              ('child only', ('child',)), ('grown only', ('grown',)), ('either', ('either',))):
            picked = [r for r in own if forms[r['id']] in wanted]
            out.append(f'  {title:25} {len(picked):5} lines {sum(len(r["text"]) for r in picked):8} characters')
    unresolved = sorted(k for k in characters
                        if k == 'unknown' or sheet[k]['gender'] == 'nonbinary-or-unclear'
                        or sheet[k]['age'] == 'ageless/unclear')
    conflicting = sorted(role for role, own in _by_speaker(rows).items()
                         if role.startswith(NPC) and hints_conflict([r['voice'] for r in own if r['voice']]))
    low = sorted(k for k in characters if sheet[k]['conf'] == 'low')
    for title, names in (('unresolved (gender or age unclear)', unresolved),
                         ('conflicting casting hints', conflicting), ('low confidence', low)):
        out.append(f'{title}: {len(names)}')
        out += [f'  {name}' for name in names]
    return ''.join(f'{line}\n' for line in out)


# Npc voice pools

def assign_pools(sheet, rows, cap=POOL_CAP):
    """Give every npc actor of a place one voice of its pool: {pool: size}, [instance].
    Actors with neighbouring dialogs are taken to be talking to each other."""
    lines = collections.defaultdict(list)
    for row in rows:
        if row['speaker'].startswith(NPC):
            actor = row['actor'] if row['actor'] is not None else row['speaker']
            lines[place_key(row), actor].append(row)
    places = collections.defaultdict(list)
    for (where, actor), own in lines.items():
        # an actor under two roles is voiced as the one with the most lines
        entry = collections.Counter(entry_key(sheet, r) for r in own).most_common(1)[0][0]
        places[where].append({'map': where, 'actor': actor, 'role': entry, 'pool': pool_key(sheet[entry]),
                              'dialogs': {r['dialog'] for r in own}})
    sizes = collections.Counter()
    for found in places.values():
        for pool, count in collections.Counter(i['pool'] for i in found).items():
            sizes[pool] = max(sizes[pool], min(count, cap))

    used, out = collections.Counter(), []
    for where in sorted(places):
        found = places[where]
        near = [[j for j, other in enumerate(found) if j != i
                 and any(abs(a - b) <= 1 for a in one['dialogs'] for b in other['dialogs'])]
                for i, one in enumerate(found)]
        here = collections.Counter()
        for i in sorted(range(len(found)), key=lambda i: (-len(near[i]), str(found[i]['actor']))):
            pool = found[i]['pool']
            taken = collections.Counter(found[j]['voice'] for j in near[i] if 'voice' in found[j])
            voice = min((f'{pool}#{n}' for n in range(1, sizes[pool] + 1)),
                        key=lambda v: (taken[v], here[v], used[v], v))
            found[i]['voice'] = voice
            here[voice] += 1
            used[voice] += 1
        out += [dict(one, talks_to=[found[j]['actor'] for j in near[i]]) for i, one in enumerate(found)]
    for one in out:
        del one['dialogs']
    return dict(sorted(sizes.items())), out


def shared_voices(instances):
    """(pairs talking to each other, pairs of one place) that share a voice."""
    at = {(i['map'], i['actor']): i for i in instances}
    talking = sum(at[i['map'], other]['voice'] == i['voice'] for i in instances for other in i['talks_to']) // 2
    counts = collections.Counter((i['map'], i['voice']) for i in instances)
    return talking, sum(n * (n - 1) // 2 for n in counts.values())


def pools(directory, cap=POOL_CAP):
    """Write cast/pools.json; returns the report."""
    sheet = load_sheet(directory)
    sizes, instances = assign_pools(sheet, _script(directory), cap)
    talking, together = shared_voices(instances)
    os.makedirs(os.path.join(directory, 'cast'), exist_ok=True)
    _write_json(os.path.join(directory, 'cast', 'pools.json'), {'sizes': sizes, 'actors': instances})
    out = [f'{n:3}  {pool}' for pool, n in sizes.items()]
    out.append(f'{len(sizes)} pools, {sum(sizes.values())} voices (at most {cap} a pool) for '
               f'{len(instances)} npc actors')
    out.append(f'sharing a voice: {talking} pairs talking to each other, {together} pairs in one map')
    return ''.join(f'{line}\n' for line in out)
