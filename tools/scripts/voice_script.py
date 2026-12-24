#!/usr/bin/env python3
"""Write the manifest of every voiceable line, from the user's own disc images.

    python3 tools/scripts/voice_script.py extract [DISC1.bin DISC2.bin]
    python3 tools/scripts/voice_script.py stats

`extract` writes build/voice/manifest.jsonl, one JSON record per page segment (what one
text box shows before it waits) of every field map's dialog bank and every battle
event's string bank. Without disc arguments it takes XENOGEARS_DISCS (colon separated)
or the images under disc/. `stats` prints counts over that manifest. Everything in the
manifest is game data: it stays under build/.

A record:
  key          hash of `text`; equal lines share it
  source       "field" (with map, test_menu) or "battle" (with event)
  discs, dialog, segment
  text         decoded text. Line breaks are spaces; {name:N}, {number:N}, {reference}
               and {button:N} stand for what the game fills in at run time
  spoken_text  what a voice says: without the speaker label and its quote marks, rows
               joined, {name:N} replaced by the default name
  speaker_label
               the name the line itself puts above its opening quote (the default name,
               for an inserted one), carried over the segments that quote runs on for;
               else null
  dummy_glyph  true when the line holds the font's placeholder glyph; absent otherwise
  controls     [{type, at, ...}], `at` being an offset into `text`
  choice       null, or the rows of the segment that the player picks from
  non_verbal   nothing but punctuation, numbers and item names
  tier         "face": a portrait id is known; "actor": only the script actor that
               opens it; "none": no script opens it
  faces        the portrait ids found, as numbers
  sites        one per opening instruction and actor. Field: actor, routines, opener
               ("own" or "explicit"), speaker (the actor the box belongs to) and faces
               (numbers, "party:K", "variable" or "none"). Battle: actor, scripts, faces.

Characters: a dialog byte is a glyph code, one byte below the font's lead byte and two
from it on (SystemFontDrawGlyph). The font file says nothing about which character a
glyph is, so CHARSET below records the order of the glyph bitmaps. load_text_data
checks it against the disc: the font's bitmaps must be the ones it was read from, and
the digit and sign codes of the system glyph table (SystemFormatNumberGlyphs) must
name the characters CHARSET gives them.
"""

import argparse
import collections
import hashlib
import json
import os
import re
import struct
import sys

from psx import field, field_analysis

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MANIFEST = os.path.join(ROOT, 'build', 'voice', 'manifest.jsonl')


def _span(first, last, without=''):
    return ''.join(c for c in map(chr, range(ord(first), ord(last) + 1)) if c not in without)


# The font's glyphs in order: a Latin set, full-width digits and symbols, then kana
CHARSET = (' +,-./' + _span('0', '9') + _span('A', 'Z') + '[]=' + _span('a', 'z') + '!"#%&\'():?'
           + _span('０', '９') + '％＆☆○□△※→←↑↓．：－／‥“」＋−×＜＞％＆『』＃、。・？！＿～…”（）「'
           + _span('ぁ', 'ん') + _span('ァ', 'ヶ', without='ヰヱ') + 'ー')
# SHA-256 of the glyph bitmaps CHARSET was read from
FONT_DIGEST = '15561fce21b8702af3c13fbcfcef0c80210f0e74a33899d5a87563548e9989a3'
GLYPH_BYTES = 0x16  # SYSTEM_FONT_GLYPH_SIZE
DUMMY_CODE = 0xFF  # SYSTEM_FONT_DUMMY_CODE
DUMMY_CHAR = '⌧'  # g_SystemFontDummyGlyph, a crossed box
LABEL_LIMIT = 30  # no speaker label is longer

CORE_FILE_SYSDATA = 7  # MAIN_CORE_FILE_SYSDATA
BANK_WEAPON, BANK_GLYPH = 0x17, 0x1B  # SYSTEM_STRING_BANK_*
BANK_BUTTON_NAMES = 0x31
DIR_MENUS = 0x10  # ARCHIVE_DIR_MENUS
MENU_FILE_DEFAULT_STATE = 3  # GameLoadDefaultState
NAME_COUNT, NAME_BYTES = 31, 20  # GameState.strings
NAME_END = 0x0F
DIR_BATTLE_EVENT = 0x20  # ARCHIVE_DIR_BATTLE_EVENT
BATTLE_EVENT_FILE = 2  # BattleEventInit

# SYSTEM_STRING_COMMAND_* that insert a string of a fixed bank of the system data
BANK_INSERTS = {6: BANK_WEAPON, 7: 0x18, 8: 0x19}
NUMBER_COMMANDS = {9: '', 0xA: '-', 0xC: '+'}

FACE_NONE = 'none'  # FIELD_FACE_ID_NONE
PARTY_CHARACTERS = {0xFD: 'party:0', 0xFE: 'party:1', 0xFF: 'party:2'}  # FIELD_SCRIPT_CHARACTER_PARTY_*
PARTY_ACTORS = {0xFF: 'party:0', 0xFE: 'party:1', 0xFD: 'party:2'}  # FIELD_SCRIPT_ACTOR_PARTY_*
SELF_ACTOR = 0xFB
SET_FACE, BOX_WITH_ACTOR_FACE = 0xFE0D, 0xFC
CHOICE_LINES = 0xA9
NO_PORTRAIT = 0x2  # FIELD_DIALOG_FLAG_NO_PORTRAIT, of the flags byte that ends a box

# The battle event script VM (src/battle_event/main): bytes each opcode takes, as its
# handler returns them. Return, Jump and JumpUnless move the script themselves.
EVENT_LENGTHS = dict(enumerate((
    1, 3, 8, 3, 3, 3, 6, 3, 3, 6, 6, 6, 6, 3, 3, 6, 6, 6, 5, 5, 3, 5, 6, 6,  # 00-17
    4, 5, 0xB, 2, 1, 1, 3, 3, 1, 1, 1, 7, 5, 1, 9, 9, 6, 9, 5, 3, 3, 3, 3, 5,  # 18-2F
    3, 9, 1, 1, 1, 5, 3, 1, 7, 1, 5, 3, 3, 3, 9, 9, 3, 7, 1, 1, 1, 9, 7, 1,  # 30-47
    5, 3, 1, 3)))  # 48-4B
EVENT_RETURN, EVENT_JUMP, EVENT_JUMP_UNLESS = 0, 1, 2
EVENT_SHOW, EVENT_SHOW_AS, EVENT_SET_SPEAKER = 0x18, 0x19, 0x1B
EVENT_ACTOR_BYTES, EVENT_ACTORS_AT = 0x10, 0x44
EVENT_PARTY_SLOT = 0xF3  # BATTLE_EVENT_ACTOR_PARTY_SLOT
EVENT_SPEAKER_NONE = 0xFF


class Text:
    """What decoding needs from a disc: the font's code layout and the system strings."""

    def __init__(self, lead_byte, single_base, double_glyph, banks=(), names=()):
        self.lead_byte, self.single_base, self.double_glyph = lead_byte, single_base, double_glyph
        self.banks, self.names = banks, list(names)
        self.unknown = collections.Counter()

    def char(self, first, second):
        """The character of a glyph code; `first` is 0 for a one-byte code."""
        if not first:
            glyph = second - self.single_base
        elif (first, second) == (DUMMY_CODE, DUMMY_CODE):
            return DUMMY_CHAR
        else:
            glyph = self.double_glyph + (first - self.lead_byte) * 0x100 + second
        if 0 <= glyph < len(CHARSET):
            return CHARSET[glyph]
        self.unknown[first, second] += 1
        return '�'

    def bank_string(self, bank, entry):
        """A system string (GetStringEntry), or None when there is no such entry."""
        if bank >= len(self.banks) or len(self.banks[bank]) < 6 + 2 * entry:
            return None
        offset = struct.unpack_from('<H', self.banks[bank], 4 + 2 * entry)[0]
        return self.banks[bank][offset:] if offset < len(self.banks[bank]) else None


def load_text_data(disc):
    font = field.decompress(disc.read(field.DIR_CORE + field.CORE_FIRST_ENTRY, field.CORE_FILE_FONT))
    data_at, lead_byte, double_offset = struct.unpack_from('<3H', font, 2)
    single_base = struct.unpack_from('<H', font, 0xC)[0]
    glyphs = font[data_at:data_at + len(CHARSET) * GLYPH_BYTES]
    digest = hashlib.sha256(glyphs).hexdigest()
    if (len(font) - data_at) // GLYPH_BYTES != len(CHARSET) or digest != FONT_DIGEST:
        sys.exit(f'this disc has another font (digest {digest[:8]}): CHARSET does not describe it')

    data = field.decompress(disc.read(field.DIR_CORE + field.CORE_FIRST_ENTRY, CORE_FILE_SYSDATA))
    count = struct.unpack_from('<I', data)[0]
    offsets = list(struct.unpack_from(f'<{count}I', data, 4)) + [len(data)]
    # a bank's strings are addressed from its start and may be read past the next one
    banks = [data[offset:] for offset in offsets[:-1]]
    text = Text(lead_byte, single_base, double_offset // GLYPH_BYTES, banks)

    table = banks[BANK_GLYPH]

    def table_char(code):
        return text.char(table[2 * code], table[2 * code + 1])

    digits = ''.join(table_char(code) for code in range(10))
    half = ''.join(table_char(0x10 + code) for code in range(10))
    signs = table_char(10) + table_char(11)
    if (digits, half, signs) != (_span('０', '９'), _span('0', '9'), '−＋'):
        sys.exit("the system glyph table's digits and signs do not match CHARSET")

    state = disc.read(DIR_MENUS, MENU_FILE_DEFAULT_STATE)
    for slot in range(NAME_COUNT):
        codes = struct.unpack_from(f'<{NAME_BYTES // 2}H', state, slot * NAME_BYTES)
        name = []
        for code in codes:
            if code == NAME_END:
                break
            name.append(table_char(code))
        text.names.append(''.join(name).rstrip())
    return text


def tokenize(string, lead_byte):
    """The page segments of a string, each a list of ('glyph', first, second),
    ('newline',) and ('command', number, argument bytes)."""
    segments, tokens, at = [], [], 0
    while at < len(string):
        code = string[at]
        if code in (field.STRING_END, field.STRING_PAGE_BREAK, field.STRING_STOP):
            if any(t[0] == 'glyph' or (t[0] == 'command' and _inserts(t[1])) for t in tokens):
                segments.append(tokens)
            if code == field.STRING_END:
                return segments
            tokens = []
            at += 1
        elif code == field.STRING_NEWLINE:
            tokens.append(('newline',))
            at += 1
        elif code == field.STRING_COMMAND:
            number = string[at + 1]
            length = field.COMMAND_LENGTHS.get(number, 2)
            tokens.append(('command', number, bytes(string[at + 2:at + length])))
            at += length
        elif code >= lead_byte:
            tokens.append(('glyph', code, string[at + 1]))
            at += 2
        else:
            tokens.append(('glyph', 0, code))
            at += 1
    raise ValueError('string without an end')


def _inserts(command):
    return command in (3, 4, 5, 0xF) or command in BANK_INSERTS or command in NUMBER_COMMANDS


class Line:
    """One page segment, decoded."""

    def __init__(self, tokens, text):
        parts, controls = [], []
        rows, spoken = [''], ['']  # as shown, and with names filled in
        at = 0
        verbal = False

        def put(piece, said=None):
            nonlocal at
            parts.append(piece)
            rows[-1] += piece
            spoken[-1] += piece if said is None else said
            at += len(piece)

        for token in tokens:
            if token[0] == 'glyph':
                char = text.char(*token[1:])
                verbal |= char.isalpha()
                put(char)
                continue
            if token[0] == 'newline':
                controls.append({'type': 'newline', 'at': at})
                parts.append(' ')
                at += 1
                rows.append('')
                spoken.append('')
                continue
            _, number, args = token
            control = {'at': at}
            if number in (0, 2, 0xD):
                control.update(type={0: 'pause', 2: 'auto_advance', 0xD: 'skippable_pause'}[number], frames=args[0])
            elif number == 1:
                control.update(type='speed', glyphs_per_step=args[0])
            elif number == 0xE:
                control.update(type='glyph_delay', frames=args[0])
            elif number == 3 or number in BANK_INSERTS:
                bank, entry = (args[0], args[1]) if number == 3 else (BANK_INSERTS[number], args[0])
                inserted = plain_string(text, text.bank_string(bank, entry))
                control.update(type='insert', bank=bank, entry=entry, length=len(inserted))
                put(inserted)
            elif number == 4:
                control.update(type='reference')
                put('{reference}')
            elif number == 5:
                verbal = True
                slot = args[0]
                # from 0x80 on the slot is read from a script variable
                name = f'var{slot:02x}' if slot >= 0x80 else str(slot)
                control.update(type='name', slot=slot, variable=slot >= 0x80)
                put(f'{{name:{name}}}', text.names[slot] if slot < len(text.names) else None)
            elif number in NUMBER_COMMANDS:
                control.update(type='number', argument=args[0], sign=NUMBER_COMMANDS[number])
                put(f'{{number:{args[0]}}}')
            elif number == 0xF:
                control.update(type='button', button=args[0])
                put(f'{{button:{args[0]}}}')
            else:
                control.update(type='command', command=number, args=list(args))
            controls.append(control)

        whole = ''.join(parts)
        lead = len(whole) - len(whole.lstrip(' '))
        self.text = whole.strip(' ')
        self.spoken = [row.strip(' ') for row in spoken]
        self.controls = [dict(c, at=min(max(c['at'] - lead, 0), len(self.text))) for c in controls]
        self.rows = [row.strip(' ') for row in rows]
        self.dummy = DUMMY_CHAR in self.text
        self.non_verbal = not verbal
        self.key = hashlib.sha256(self.text.encode()).hexdigest()[:16]


def label(line):
    """The speaker's name above the quote the segment opens, or None."""
    if len(line.spoken) < 2 or not line.spoken[1].startswith('"'):
        return None
    name = line.spoken[0]
    return name if 0 < len(name) <= LABEL_LIMIT and '"' not in name and name[-1] not in '.,!' else None


def say(rows, quoted):
    """The rows of a segment as one spoken line; `quoted` drops the outer quote marks."""
    out = ''
    for row in filter(None, rows):
        # a word broken after its hyphen goes on without a space
        out += row if not out or re.search(r'\w-$', out) else ' ' + row
    out = re.sub('  +', ' ', out)
    if quoted:
        out = out[1:] if out.startswith('"') else out
        out = out[:-1] if out.endswith('"') else out
    return out


def plain_string(text, string):
    """A system string's characters, for inserting into a line."""
    if string is None:
        return '{reference}'
    out, at = [], 0
    while at < len(string) and string[at] != field.STRING_END:
        code = string[at]
        if code == field.STRING_COMMAND:
            at += field.COMMAND_LENGTHS.get(string[at + 1], 2)
        elif code in (field.STRING_NEWLINE, field.STRING_PAGE_BREAK, field.STRING_STOP):
            at += 1
        elif code >= text.lead_byte:
            out.append(text.char(code, string[at + 1]))
            at += 2
        else:
            out.append(text.char(0, code))
            at += 1
    return ''.join(out)


def reaching(successors, entry, defines):
    """{pc: the definitions that reach it} over the code from `entry`. A definition is
    the value `defines` gives for a pc, or None for the value held on entry."""
    state = {entry: {None}}
    pending = [entry]
    while pending:
        pc = pending.pop()
        value = defines(pc)
        out = state[pc] if value is None else {value}
        for following in successors(pc):
            if not out <= state.get(following, set()):
                state[following] = state.get(following, set()) | out
                pending.append(following)
    return state


class Faces:
    """The portrait ids an actor of one map can hold when it runs an instruction
    (ActorData::faceId, which only FE 0D and FC set)."""

    def __init__(self, m):
        self.m = m
        self.defs = collections.defaultdict(set)  # actor -> pcs that set its face
        for (actor, _), pcs in m.routines.items():
            self.defs[actor].update(pc for pc in pcs if pc in m.insns
                                    and m.insns[pc].opcode in (SET_FACE, BOX_WITH_ACTOR_FACE))
        self._ever = {}

    def set_by(self, actor, pc, seen):
        insn = self.m.insns[pc]
        if insn.opcode == SET_FACE:
            _, kind, value, _ = field_analysis.operand(insn, 1)
            if kind == 'var':
                return {'variable'}
            if value == 0xFC:  # FIELD_SCRIPT_CHARACTER_PARTY_NONE
                return {FACE_NONE}
            return {PARTY_CHARACTERS.get(value, FACE_NONE if value == 0xFF else value)}
        target = field_analysis.operand(insn, 1)[2]
        if target in PARTY_ACTORS:
            return {PARTY_ACTORS[target]}
        if target == SELF_ACTOR:
            target = actor
        return self.ever(target, seen) if target < self.m.scripts.actors else set()

    def ever(self, actor, seen=frozenset()):
        """Every face any of the actor's scripts gives it."""
        if actor in seen:
            return set()
        if actor not in self._ever or seen:
            found = set()
            for pc in self.defs.get(actor, ()):
                found |= self.set_by(actor, pc, seen | {actor})
            if seen:
                return found
            self._ever[actor] = found
        return self._ever[actor]

    def at(self, actor, routine, pc):
        """The faces the actor may have when `routine` reaches pc: those the routine
        itself sets on the way, else whatever the actor's scripts set, or none unless
        its init routine gives it one."""
        defs = self.defs.get(actor, set())
        state = reaching(lambda p: self.m.insns[p].successors if p in self.m.insns else (),
                         self.m.scripts.routines[actor][routine], lambda p: p if p in defs else None)
        found = set()
        for definition in state.get(pc, {None}):
            found |= (self.ever(actor) if definition is None else self.set_by(actor, definition, frozenset()))
        # an actor whose init routine sets no face may still hold none
        if None in state.get(pc, {None}) and not defs.intersection(self.m.routines.get((actor, 0), ())):
            found.add(FACE_NONE)
        # the box that copies another actor's face does so before it shows
        if self.m.insns[pc].opcode == BOX_WITH_ACTOR_FACE:
            found = self.set_by(actor, pc, frozenset())
        return found or {FACE_NONE}


def choice_lines(m, pc):
    """(first, last) rows of each choice the box opened at pc can be given."""
    found, seen, pending = set(), set(), list(m.insns[pc].successors)
    while pending:
        at = pending.pop()
        insn = m.insns.get(at)
        if insn is None or at in seen or insn.opcode in field_analysis.TEXT_BOXES:
            continue
        seen.add(at)
        if insn.opcode == CHOICE_LINES:
            lines = field_analysis.operand(insn, 1)[2]
            found.add((lines >> 4, lines & 0xF))
        else:
            pending += insn.successors
    return found


def _sorted(values):
    return sorted(values, key=lambda v: (isinstance(v, str), v))


def field_sites(m, faces):
    """({dialog id: [site]}, {dialog id: {(first, last) choice rows}})"""
    sites, choices = collections.defaultdict(dict), collections.defaultdict(set)
    for pc, insn in sorted(m.insns.items()):
        if insn.opcode not in field_analysis.TEXT_BOXES:
            continue
        dialog = field_analysis.operand(insn, field_analysis.TEXT_BOXES[insn.opcode])[2]
        choices[dialog] |= choice_lines(m, pc)
        explicit = insn.opcode in field_analysis.EXPLICIT_ACTOR_BOXES
        for actor, routine in m.owners[pc]:
            # unused routine slots repeat an earlier routine's address
            entries = m.scripts.routines[actor]
            if routine >= len(field.ROUTINE_NAMES) and entries[routine] in entries[:routine]:
                continue
            speaker = actor
            if explicit:
                target = field_analysis.operand(insn, 1)[2]
                speaker = PARTY_ACTORS.get(target, actor if target == SELF_ACTOR else target)
            site = sites[dialog].setdefault((pc, actor), {
                'pc': pc, 'actor': actor, 'routines': [], 'opener': 'explicit' if explicit else 'own',
                'speaker': speaker, 'faces': set()})
            site['routines'].append(routine)
            # a box that shows no portrait says nothing by the face the actor still holds
            hidden = insn.operands[-1][2] & NO_PORTRAIT
            site['faces'] |= {FACE_NONE} if hidden else faces.at(actor, routine, pc)
    return ({d: [dict(s, faces=_sorted(s['faces'])) for s in found.values()] for d, found in sites.items()},
            choices)


def records(source, where, dialog, string, text, sites, choices):
    """One record per page segment of a string."""
    lines = [Line(tokens, text) for tokens in tokenize(string, text.lead_byte)]
    faces = sorted({f for s in sites for f in s['faces'] if isinstance(f, int)})
    speaker, quote_open = None, False
    for index, line in enumerate(lines):
        opening = label(line)
        if opening:
            speaker, quote_open = opening, False
        elif not quote_open:
            speaker = None
        rows = line.spoken[1:] if opening else line.spoken
        record = {'key': line.key, 'source': source, **where, 'dialog': dialog, 'segment': index,
                  'text': line.text, 'spoken_text': say(rows, speaker is not None), 'speaker_label': speaker}
        if line.dummy:
            record['dummy_glyph'] = True
        quote_open ^= line.text.count('"') % 2 == 1
        choice = None
        # the choice is made on the rows of the text box's last page
        if choices and index == len(lines) - 1:
            first, last = sorted(choices)[0]
            choice = {'first': first, 'last': last, 'options': line.rows[first:last + 1]}
        record.update(controls=line.controls, choice=choice, non_verbal=line.non_verbal,
                      tier='face' if faces else 'actor' if sites else 'none', faces=faces, sites=sites)
        yield record


def field_records(maps, text):
    test_menus = field_analysis.debug_maps(maps)
    for m in maps:
        sites, choices = field_sites(m, Faces(m))
        for dialog, string in enumerate(m.dialogs):
            where = {'discs': m.discs, 'map': m.num, 'test_menu': m.num in test_menus}
            yield from records('field', where, dialog, string, text, sites.get(dialog, []),
                               choices.get(dialog, ()))


def event_step(code, pc):
    """(opcode, successors) of the battle event instruction at pc."""
    opcode = code[pc]
    length = EVENT_LENGTHS[opcode]
    if opcode == EVENT_RETURN:
        return opcode, ()
    if opcode == EVENT_JUMP:
        return opcode, (struct.unpack_from('<H', code, pc + 1)[0],)
    if opcode == EVENT_JUMP_UNLESS:
        return opcode, (pc + length, struct.unpack_from('<H', code, pc + 6)[0])
    return opcode, (pc + length,)


def event_sites(event):
    """({string id: [site]}, problems) of a battle event file."""
    actors = struct.unpack_from('<I', event, 0x40)[0]
    code = event[EVENT_ACTORS_AT + actors * EVENT_ACTOR_BYTES:]
    sites, problems = collections.defaultdict(dict), set()
    for actor in range(actors):
        entries = struct.unpack_from('<8H', event, EVENT_ACTORS_AT + actor * EVENT_ACTOR_BYTES)
        steps = {}  # pc -> (opcode, successors), of everything this actor's scripts reach
        pending = list(entries)
        while pending:
            pc = pending.pop()
            if pc in steps or pc == 0xFFFF:
                continue
            try:
                steps[pc] = event_step(code, pc)
            except (IndexError, KeyError, struct.error):
                problems.add(pc)
                continue
            pending += steps[pc][1]

        def speaker(pc):
            if pc not in steps or steps[pc][0] != EVENT_SET_SPEAKER:
                return None
            value = code[pc + 1]
            if value == EVENT_SPEAKER_NONE:
                return FACE_NONE
            return f'party:{value - EVENT_PARTY_SLOT}' if value >= EVENT_PARTY_SLOT else value

        ever = {speaker(pc) for pc in steps} - {None} or {FACE_NONE}
        for script, entry in enumerate(entries):
            state = reaching(lambda pc: steps[pc][1] if pc in steps else (), entry, speaker)
            for pc in sorted(state):
                if pc not in steps or steps[pc][0] not in (EVENT_SHOW, EVENT_SHOW_AS):
                    continue
                if steps[pc][0] == EVENT_SHOW_AS:
                    value = code[pc + 1]
                    string = struct.unpack_from('<H', code, pc + 2)[0]
                    found = {FACE_NONE if value == EVENT_SPEAKER_NONE else value}
                else:
                    string = struct.unpack_from('<H', code, pc + 1)[0]
                    found = set()
                    for definition in state[pc]:
                        found |= ever if definition is None else {definition}
                site = sites[string].setdefault((pc, actor), {'pc': pc, 'actor': actor, 'scripts': [], 'faces': set()})
                site['scripts'].append(script)
                site['faces'] |= found
    return ({s: [dict(v, faces=_sorted(v['faces'])) for v in found.values()] for s, found in sites.items()},
            problems)


def battle_events(disc):
    """[(event index, event file, string bank)] of a disc's event pack."""
    pack = disc.read(DIR_BATTLE_EVENT, BATTLE_EVENT_FILE)
    count = struct.unpack_from('<I', pack)[0]
    offsets = struct.unpack_from(f'<{count}I', pack, 4)
    return [(i, field.decompress(pack[offsets[2 * i]:]), field.decompress(pack[offsets[2 * i + 1]:]))
            for i in range(count // 2)]


def battle_records(discs, text):
    """(records, instructions that could not be followed)"""
    found, by_content = [], {}
    for number, disc in enumerate(discs, 1):
        for index, event, bank in battle_events(disc):
            digest = (index, hashlib.sha256(event + bank).digest())
            if digest in by_content:
                by_content[digest].append(number)
                continue
            by_content[digest] = [number]
            found.append((by_content[digest], index, event, bank))
    out, problems = [], 0
    for numbers, index, event, bank in found:
        sites, bad = event_sites(event)
        problems += len(bad)
        # laid out as a field map's dialog bank
        for dialog, string in enumerate(field.dialog_strings(bank)):
            out += records('battle', {'discs': numbers, 'event': index}, dialog, string, text,
                           sites.get(dialog, []), ())
    return out, problems


def extract(paths, output):
    discs = [field.Disc(path) for path in paths]
    try:
        text = load_text_data(discs[0])
        maps, _ = field_analysis.load(discs)
        manifest = list(field_records(maps, text))
        battle, problems = battle_records(discs, text)
        manifest += battle
    finally:
        for disc in discs:
            disc.close()
    os.makedirs(os.path.dirname(output), exist_ok=True)
    with open(output, 'w', encoding='utf-8') as fh:
        for record in manifest:
            fh.write(json.dumps(record, ensure_ascii=False) + '\n')
    print(f'{len(manifest)} records written to {output}')
    print(f'glyph codes outside the font: {sum(text.unknown.values())}; '
          f'battle script instructions not followed: {problems}')
    return manifest, text


def stats(manifest):
    """Counts over the records; no game text or names."""
    def size(rows):
        unique = {r['key']: len(r['text']) for r in rows}
        return (f'{len(rows)} segments, {sum(len(r["text"]) for r in rows)} characters; '
                f'unique {len(unique)} segments, {sum(unique.values())} characters')

    lines = [f'all: {size(manifest)}']
    groups = [('source', ('field', 'battle'), lambda r: r['source']),
              ('tier', ('face', 'actor', 'none'), lambda r: r['tier']),
              ('disc', (1, 2), None)]
    for name, values, get in groups:
        for value in values:
            rows = [r for r in manifest if (value in r['discs'] if get is None else get(r) == value)]
            lines.append(f'{name} {value}: {size(rows)}')
    voiced = [r for r in manifest if not (r.get('test_menu') or r.get('dummy_glyph') or r['non_verbal'])]
    lines.append(f'to voice (verbal, outside test menus, no placeholder glyph): {size(voiced)}')
    for tier in ('face', 'actor', 'none'):
        lines.append(f'to voice, tier {tier}: {size([r for r in voiced if r["tier"] == tier])}')

    labelled = [r for r in voiced if r['speaker_label']]
    lines.append(f'to voice with a speaker label: {len(labelled)} segments, '
                 f'{len({r["speaker_label"] for r in labelled})} distinct labels')
    for tier in ('face', 'actor', 'none'):
        lines.append(f'to voice, tier {tier} without a label: '
                     f'{sum(r["tier"] == tier and not r["speaker_label"] for r in voiced)}')

    def only_face(record):
        found = {f for s in record['sites'] for f in s['faces']}
        return record['faces'][0] if len(found) == 1 and len(record['faces']) == 1 else None

    # how well the two attributions agree: each label against its commonest face
    by_label = collections.defaultdict(collections.Counter)
    for record in labelled:
        if only_face(record) is not None:
            by_label[record['speaker_label']][only_face(record)] += 1
    total = sum(sum(c.values()) for c in by_label.values())
    agreeing = sum(max(c.values()) for c in by_label.values())
    lines.append(f"labelled segments with a single face: {total}, of which {agreeing} have their label's commonest face")

    faces = collections.Counter(f for r in manifest for f in r['faces'])
    one = collections.Counter(only_face(r) for r in manifest)
    lines.append(f'distinct face ids: {len(faces)}')
    lines.append('segments per face id (id: any site / only face of every site): '
                 + ', '.join(f'{f}: {n}/{one[f]}' for f, n in sorted(faces.items())))
    flags = {
        'test-menu map': lambda r: r.get('test_menu', False),
        'non-verbal': lambda r: r['non_verbal'],
        'placeholder glyph': lambda r: r.get('dummy_glyph', False),
        'choice': lambda r: r['choice'] is not None,
        'choice rows beyond the segment': lambda r: r['choice'] is not None and
        len(r['choice']['options']) <= r['choice']['last'] - r['choice']['first'],
        'name insert': lambda r: any(c['type'] == 'name' for c in r['controls']),
        'name from a variable': lambda r: any(c['type'] == 'name' and c['variable'] for c in r['controls']),
        'runtime value (number, reference, button)':
            lambda r: any(c['type'] in ('number', 'reference', 'button') for c in r['controls']),
        'fixed string insert': lambda r: any(c['type'] == 'insert' for c in r['controls']),
        'explicit-actor site': lambda r: any(s.get('opener') == 'explicit' for s in r['sites']),
        'face from a variable': lambda r: any('variable' in s['faces'] for s in r['sites']),
        'face of a party slot': lambda r: any(str(f).startswith('party') for s in r['sites'] for f in s['faces']),
        'more than one possible face': lambda r: len({f for s in r['sites'] for f in s['faces']}) > 1,
    }
    for name, test in flags.items():
        lines.append(f'{name}: {sum(map(test, manifest))}')
    return '\n'.join(lines) + '\n'


def disc_images():
    named = os.environ.get('XENOGEARS_DISCS')
    if named:
        return named.split(':')
    found = []
    for directory, _, files in os.walk(os.path.join(ROOT, 'disc')):
        found += [os.path.join(directory, f) for f in files if re.search(r'\(Disc [12]\)\.bin$', f)]
    return sorted(found, key=os.path.basename)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    command = commands.add_parser('extract', help='write the manifest')
    command.add_argument('disc', nargs='*', help='raw disc image(s), disc 1 first')
    command = commands.add_parser('stats', help='count what the manifest holds')
    for command in commands.choices.values():
        command.add_argument('--manifest', default=MANIFEST)
    options = parser.parse_args()

    if options.command == 'extract':
        paths = options.disc or disc_images()
        if not paths:
            parser.error('no disc image')
        extract(paths, options.manifest)
    else:
        if not os.path.exists(options.manifest):
            parser.error(f'no {options.manifest}: run extract first')
        with open(options.manifest, encoding='utf-8') as fh:
            print(stats([json.loads(line) for line in fh]), end='')


if __name__ == '__main__':
    main()
