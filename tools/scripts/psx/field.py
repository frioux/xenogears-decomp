"""Field map scene files: reading them from a disc image, and their scripts and dialog.

The instruction table (psx/field_opcodes.py) is derived from the handlers in
src/field; this module only walks it. Everything read here is game data: it may be
printed or written under build/, never committed.
"""

import io
import struct
from collections import namedtuple

from psx import lzss
from psx.field_opcodes import OPCODES, OPCODES_FE

# include/system/archive.h: indices into the header's directory table
DIR_CORE = 0
DIR_FIELD = 4
CORE_FIRST_ENTRY = 1  # main() reads the core files with ArchiveSetIndex(ARCHIVE_DIR_CORE, 1)
CORE_FILE_FONT = 6  # MAIN_CORE_FILE_FONT
DIR_WORLD_MAP = 0x24
WORLD_FIRST_MAP_NUM = 0x400  # WORLD_MAP_FIRST_MAP_NUM
WORLD_MAP_NUM_MASK = 0x3FFF
# ArchiveLoadFileToPinnedBuffer (slus_006.64/system/temp3.c): map m is file 0xB8 + 2m
FIRST_MAP_FILE = 0xB8
ENTRIES_PER_MAP = 2
MAP_NUM_MASK = 0xFFF  # FIELD_MAP_NUM_MASK
MAP_COUNT_LIMIT = (0x6BA - FIRST_MAP_FILE) // ENTRIES_PER_MAP  # FIELD_ARCHIVE_MODEL_ENTRY follows

# enum FieldSceneSection and STAGED_SIZE/STAGED_OFFSET (field/main/misc3.c)
SECTIONS = ('tim_package', 'walkmesh', 'models', 'sprites', 'cluts', 'scripts',
            'encounter_records', 'dialogs', 'triggers')
SIZES_AT = 0x10C
OFFSETS_AT = 0x130
HEADER_END = 0x190

# ScriptsFile (include/field/actor.h): 0x80 bytes of variable signedness, the actor
# count, 32 routine offsets per actor, then the bytecode
ROUTINES_PER_ACTOR = 32
ROUTINE_NAMES = ('init', 'update', 'talk', 'touch')

ARG_IMMEDIATE = 0x8000  # FIELD_SCRIPT_ARG_IMMEDIATE
PREFIX = 0xFE

# (map, problem) the self-check accepts. Map 489 has a routine whose instruction runs
# past the end of the bytecode: its script does not fit FieldScriptStartStreamWithSeds
# as built (a 13-byte instruction with 11 bytes left).
KNOWN_PROBLEMS = {(489, 'instruction at 0x000d runs past the end')}


class Disc:
    """The archive of one raw disc image (libarchive.c's table of 7-byte entries)."""

    def __init__(self, path):
        from cdrom.cdxa import CdromXa
        from psx.overlay import OverlayExtractor  # needs pyyaml, which the tests do without
        self.cd = CdromXa(path).__enter__()
        archive = OverlayExtractor(self.cd)
        self.header = archive.header
        self.table = archive.table

    def close(self):
        self.cd.__exit__(None, None, None)

    def _entry(self, directory, index):
        base = struct.unpack_from('<H', self.header, 2 * directory)[0] - 1
        offset = (index + base - 1) * 7
        return (int.from_bytes(self.table[offset:offset + 3], 'little'),
                int.from_bytes(self.table[offset + 3:offset + 7], 'little', signed=True))

    def size(self, directory, index):
        return self._entry(directory, index)[1]

    def read(self, directory, index):
        sector, size = self._entry(directory, index)
        out = io.BytesIO()
        self.cd.extract_sectors(sector, size, out)
        return out.getvalue()[:size]

    def scene(self, map_num):
        """A map's scene file, or None when the map's entry is not one."""
        index = FIRST_MAP_FILE + ENTRIES_PER_MAP * map_num
        if self.size(DIR_FIELD, index) <= HEADER_END:
            return None
        data = self.read(DIR_FIELD, index)
        offsets = struct.unpack_from('<9I', data, OFFSETS_AT)
        if list(offsets) != sorted(offsets) or not HEADER_END <= offsets[0] <= offsets[-1] < len(data):
            return None
        return data

    def maps(self):
        return [m for m in range(MAP_COUNT_LIMIT) if self.scene(m) is not None]

    def font_lead_byte(self):
        """SystemFontFileHeader::leadByte: codes from it on are two bytes."""
        font = decompress(self.read(DIR_CORE + CORE_FIRST_ENTRY, CORE_FILE_FONT))
        return struct.unpack_from('<H', font, 4)[0]

    def world_entrances(self):
        """(files, [WorldMapRect.mapNum]) over every world map data file of the disc."""
        rects = self.world_rects()
        return len({r[0] for r in rects}), [r[5] for r in rects]

    def world_rects(self):
        """[(file, left, top, width, height, mapNum)] over every world map data file."""
        rects = []
        # the level files sit in subdirectories (entries of negative size) below index 200
        for index in range(1, 200):
            if self.size(DIR_WORLD_MAP, index) < 0x100:
                continue
            rects += [(index, *r) for r in _world_rects(self.read(DIR_WORLD_MAP, index)) or ()]
        return rects


def decompress(data):
    """An LZSS stream, as far as it goes up to its stated size."""
    size = struct.unpack_from('<I', data)[0]
    out = io.BytesIO()
    lzss.decompress(io.BytesIO(data), out)
    return out.getvalue()[:size]


def section(scene, name):
    """A section of a scene file, decompressed and cut to the size the file states."""
    i = SECTIONS.index(name)
    offset = struct.unpack_from('<I', scene, OFFSETS_AT + 4 * i)[0]
    size = struct.unpack_from('<I', scene, SIZES_AT + 4 * i)[0]
    data = decompress(scene[offset:])
    if len(data) < size:
        raise ValueError(f'the {name} section ends after {len(data)} of {size} bytes')
    return data[:size]


def zones(data):
    """(x, z) centres of the FieldTriggerZone records (include/field/main.h) of a triggers
    section."""
    result = []
    for at in range(0, len(data) - 0x17, 0x18):
        v = struct.unpack_from('<12h', data, at)
        result.append((sum(v[0::3]) // 4, sum(v[2::3]) // 4))
    return result


# FieldComponentsLoad's walkmesh section (field/main/misc3.c): u32 walkmeshes plus one,
# four triangle block sizes, the material words' offset, then (triangles, vertices) offsets
# per walkmesh. The top one of several is the camera's floor, not an actor's.
ATTR_SLIDE = 0x400000  # a ledge, jumped onto
ATTR_LAYER0_BLOCK = 0x800000  # on layer 0, no floor to stand on (a pit)


def floor(data):
    """The walkable triangles of a walkmesh section, as ((x, z), (x, z), (x, z))."""
    if len(data) < 0x18:
        return []
    count, *_, materials = struct.unpack_from('<6I', data)
    sizes = struct.unpack_from('<4I', data, 4)
    found = []
    for layer in range(max(1, min(count, 5) - 1)):
        at, vertices = struct.unpack_from('<2I', data, 0x18 + 8 * layer)
        for i in range(sizes[layer] // 14):
            *corners, _, _, _, material, _ = struct.unpack_from('<3H3hBb', data, at + 14 * i)
            flags = materials + 4 * material
            word = struct.unpack_from('<I', data, flags)[0] if flags + 4 <= len(data) else 0
            if word & ATTR_SLIDE or (layer == 0 and word & ATTR_LAYER0_BLOCK):
                continue
            points = [struct.unpack_from('<3h', data, vertices + 8 * v) for v in corners]
            found.append(tuple((x, z) for x, _, z in points))
    return found


# FieldActorFileData (include/field/actor.h): ActorFile::numEntitites and actorData
ACTOR_COUNT_AT = 0x18C


def spawns(scene):
    """(x, z, rotation y) FieldLoad (field/main/misc3.c) starts each actor of a scene at."""
    count = struct.unpack_from('<H', scene, ACTOR_COUNT_AT)[0]
    result = []
    for at in range(HEADER_END, min(HEADER_END + 0x10 * count, len(scene) - 0xF), 0x10):
        _, _, ry, _, x, _, z, _ = struct.unpack_from('<4H3hH', scene, at)
        result.append((x, z, ry))
    return result


def _world_rects(data):
    """(left, top, width, height, mapNum) of each WorldMapRect of a world map data file (WorldMapDecompressMapTables),
    or None if this is some other file."""
    size = struct.unpack_from('<I', data)[0]
    if not 0x100 <= size <= 0x200000:
        return None
    try:
        block = decompress(data)
        table = struct.unpack_from('<I', block, 4)[0]  # pointTableOffset
        if not 0x6C <= table < len(block):
            return None
        starts = table + struct.unpack_from('<i', block, table + 4)[0]
        rects = []
        for start in struct.unpack_from('<4i', block, starts):
            at = table + start
            if at < table:
                return None
            while True:
                left, top, width, height, map_num = struct.unpack_from('<5h', block, at)
                if map_num == -1:
                    break
                if map_num < 0 or width < 0 or height < 0:
                    return None
                rects.append((left, top, width, height, map_num))
                at += 0x10
        return rects
    except (struct.error, IndexError, ValueError):
        return None


class Scripts:
    def __init__(self, data):
        self.sign_bits = data[:0x80]
        self.actors = struct.unpack_from('<I', data, 0x80)[0]
        table_end = 0x84 + self.actors * ROUTINES_PER_ACTOR * 2
        if table_end > len(data):
            raise ValueError(f'{self.actors} actors do not fit the scripts section')
        self.routines = [struct.unpack_from(f'<{ROUTINES_PER_ACTOR}H', data, 0x84 + a * ROUTINES_PER_ACTOR * 2)
                         for a in range(self.actors)]
        self.code = data[table_end:]


# operands: [(offset from the opcode, kind, value, detail)] with kind one of
#   'imm'   an immediate value
#   'var'   the value of the variable at byte address `value`
#   'actor' an actor byte; 'u8' a plain byte; 'raw' a word the handler reads as is
#   'cond'  the conditional jump's operand/condition byte
Insn = namedtuple('Insn', 'pc opcode name length flow target successors operands writes')


class DecodeError(Exception):
    pass


def _u16(code, at):
    return code[at] | code[at + 1] << 8


def _s16(value):
    return value - 0x10000 if value & 0x8000 else value


def _operand(code, base, offset, kind, extra):
    at = base + offset
    if kind in ('u8', 'actor'):
        return (offset, kind, code[at], None)
    if kind == 'cond':
        return (offset, 'cond', code[at], None)
    value = _u16(code, at)
    if kind == 'arg':
        if value & ARG_IMMEDIATE:
            return (offset, 'imm', value & 0x7FFF, None)
        return (offset, 'var', value, None)
    if kind == 'flag':
        mask_at, bit = extra
        if code[base + mask_at] & bit:
            return (offset, 'imm', _s16(value), None)
        return (offset, 'var', value, None)
    if kind in ('cond_a', 'cond_b'):
        # FIELD_SCRIPT_VM_OPERANDS_*: 0x80 first value, 0x40 second value is immediate
        if code[base + extra] & (0x80 if kind == 'cond_a' else 0x40):
            return (offset, 'imm', _s16(value), None)
        return (offset, 'var', value, None)
    if kind == 's16':
        return (offset, 'imm', _s16(value), None)
    return (offset, 'raw', value, None)


def decode(code, pc):
    """The instruction at pc. Raises DecodeError if it is none, or runs off the end."""
    try:
        opcode = code[pc]
        base = pc
        if opcode == PREFIX:
            base = pc + 1
            if code[base] >= len(OPCODES_FE):
                raise DecodeError(f'unknown opcode FE {code[base]:02X} at {pc:#06x}')
            opcode = PREFIX << 8 | code[base]
            handler, spec = OPCODES_FE[code[base]]
        else:
            handler, spec = OPCODES[opcode]
        length = spec['length']
        if 'variant' in spec:
            at, mask, lengths = spec['variant']
            length = lengths.get(code[base + at] & mask, length)
        total = base - pc + length
        if pc + total > len(code):
            raise DecodeError(f'instruction at {pc:#06x} runs past the end')
        operands = [_operand(code, base, offset, kind, extra)
                    for offset, (kind, extra) in spec['operands'].items() if offset < length]
        flow = spec['flow']
        target = _u16(code, base + spec['target']) if 'target' in spec else None
        following = pc + total
        if flow in ('next', 'stall'):
            successors = (following,)
        elif flow == 'end':
            successors = ()
        elif flow == 'jump':
            successors = (target,)
        elif flow in ('branch', 'call'):
            successors = (following, target)
        elif flow == 'skip':
            successors = (following, following + spec['skip'])
        elif flow == 'switch':
            # FieldScriptVMHandlerSkipInstructions: over `argument` entries of 3 bytes
            count = operands[0]
            if count[1] == 'imm':
                successors = (following + 3 * count[2],)
            else:
                successors = []
                at = following
                while at + 3 <= len(code) and code[at] == 0x01:
                    successors.append(at)
                    at += 3
                successors = tuple(successors) or (following,)
        else:
            raise AssertionError(flow)
    except IndexError:
        raise DecodeError(f'instruction at {pc:#06x} runs past the end') from None
    name = handler.replace('FieldScriptVMHandler', '').replace('FieldScript', '')
    return Insn(pc, opcode, name, total, flow, target, successors, operands, spec['writes'])


def trace(code, entry):
    """Every instruction reachable from a routine's entry, {pc: Insn}, and the problems met."""
    insns, problems, pending = {}, [], [entry]
    while pending:
        pc = pending.pop()
        if pc in insns:
            continue
        if pc >= len(code):
            problems.append(f'target {pc:#06x} outside the bytecode')
            continue
        try:
            insn = decode(code, pc)
        except DecodeError as error:
            problems.append(str(error))
            continue
        insns[pc] = insn
        if insn.flow == 'stall':
            problems.append(f'{insn.name} at {pc:#06x} never advances')
            continue
        pending += insn.successors
    return insns, problems


def disassemble(scripts):
    """(routines, insns, problems): routines maps (actor, routine) to the pcs it reaches.

    Where the bytecode starts with 0xFF it has a leading block that is not code (1 + 7n
    bytes, up to the first routine) and offset 0 marks an unused routine; in the few
    files without it, offset 0 is a routine like any other.
    """
    routines, insns, problems, traced = {}, {}, [], {}
    for actor, offsets in enumerate(scripts.routines):
        for routine, entry in enumerate(offsets):
            if entry == 0 and scripts.code[:1] == b'\xff':
                continue
            if entry not in traced:
                found, bad = trace(scripts.code, entry)
                traced[entry] = sorted(found)
                insns.update(found)
                problems += bad
            routines[actor, routine] = traced[entry]
    end = 0
    for pc in sorted(insns):
        if pc < end:
            problems.append(f'instruction at {pc:#06x} starts inside the one before it')
        end = max(end, pc + insns[pc].length)
    return routines, insns, sorted(set(problems))


def format_operand(operand):
    _, kind, value, _ = operand
    if kind == 'var':
        return f'var[{value:#x}]'
    if kind == 'actor':
        return f'actor:{value:#04x}'
    if kind == 'cond':
        return f'cond:{value & 0xF}'
    return f'{value:#x}' if kind == 'raw' else str(value)


def format_insn(insn):
    parts = [f'{insn.pc:04X}', f'{insn.opcode:02X}' if insn.opcode < 0x100 else f'{insn.opcode:04X}', insn.name]
    operands = ', '.join(format_operand(o) for o in insn.operands)
    if operands:
        parts.append(operands)
    if insn.target is not None:
        parts.append(f'-> {insn.target:04X}')
    return '  '.join(parts)


# System string codes (src/slus_006.64/system/system.c)
STRING_END, STRING_NEWLINE, STRING_PAGE_BREAK, STRING_STOP, STRING_COMMAND = 0, 1, 2, 3, 0xF
# Bytes each command takes, as SystemStringTypeText advances over it
COMMAND_LENGTHS = {0: 3, 1: 3, 2: 3, 3: 4, 4: 2, 5: 3, 6: 3, 7: 3, 8: 3, 9: 3, 0xA: 3, 0xB: 2,
                   0xC: 3, 0xD: 3, 0xE: 3, 0xF: 3}


def dialog_strings(data):
    """The strings of a dialog section: the bank GetStringEntry indexes.

    The first word is the DialogDataHeader's dimensionOffset. The string offsets
    start at byte 4 and end where the dimensions begin (byte 6 + 2 * that word), so
    there is one more string than the word says.
    """
    if len(data) < 4:
        return []
    count = struct.unpack_from('<H', data)[0] + 1
    if 4 + 2 * count > len(data):
        return []
    offsets = struct.unpack_from(f'<{count}H', data, 4)
    if any(offset >= len(data) for offset in offsets):
        return []  # a map with no bank: the section holds something else
    return [data[offset:] for offset in offsets]


def split_pages(string, lead_byte):
    """[(glyph count, bytes)] for each page segment of a string that has any glyph."""
    pages = []
    at = start = glyphs = 0
    while at < len(string):
        code = string[at]
        if code in (STRING_END, STRING_PAGE_BREAK, STRING_STOP):
            if glyphs:
                pages.append((glyphs, bytes(string[start:at])))
            if code == STRING_END:
                return pages
            at += 1
            start, glyphs = at, 0
        elif code == STRING_NEWLINE:
            at += 1
        elif code == STRING_COMMAND:
            at += COMMAND_LENGTHS.get(string[at + 1], 2)
        else:
            glyphs += 1
            at += 2 if code >= lead_byte else 1
    raise ValueError('string without an end')
