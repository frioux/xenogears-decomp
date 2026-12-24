#!/usr/bin/env python3
"""Derive the field script VM's instruction table from the C source of its handlers
and write tools/scripts/psx/field_opcodes.py.

    python3 tools/scripts/gen_field_opcodes.py          # rewrite the table
    python3 tools/scripts/gen_field_opcodes.py --check  # fail if it is stale

No instruction has a length in any table of the game: each handler moves the
instruction pointer itself. This reads the two handler tables
(g_FieldScriptVMHandlers and g_FieldScriptVMHandlers2) and, for each handler and the
helpers it calls, collects the constant amounts added to the pointer, the operand
reads (and at which offset), the jump targets and the script variables written. A
handler this cannot decide (two lengths, a computed target, no advance at all) must
be listed in OVERRIDES with what its source does; anything else is an error.
"""

import argparse
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUTPUT = os.path.join(ROOT, 'tools', 'scripts', 'psx', 'field_opcodes.py')

# The argument readers; their offsets are collected, their bodies are not followed
READERS = re.compile(r'FieldScriptArgument\d|FieldScriptVMGet(InstructionArgument(S16)?|Argument|ActorIndex|ActorIndexOrDefault|'
                     r'Variable(Value|Sign))$')
# Helpers that run or move *other* actors' scripts, not the current instruction
NOT_FOLLOWED = {'FieldScriptVMRun', 'FieldScriptRunPartyModelRoutine', 'FieldPartyRemoveMemberActor',
                'FieldScriptMemoryWriteU16'}
# Script variables named in the source that a handler writes directly
CONSTANT_VARS = {}


def expand_macros(body):
    """Spell the operand macros of include/field/actor.h as offsets."""
    body = re.sub(r'\bARG\((\d+)\)', lambda m: str(2 * int(m[1]) - 1), body)
    body = re.sub(r'\bSCRIPT_IMM_ARG\((\d+)\)',
                  lambda m: f'FieldScriptVMGetInstructionArgument({2 * int(m[1]) - 1})', body)
    return re.sub(r'\bSCRIPT_IMM_ARG_ALIGNED\((\d+)\)',
                  lambda m: f'FieldScriptVMGetInstructionArgument({2 * int(m[1])})', body)


def parse_sources(root=ROOT):
    """{function name: (parameters, body without comments)} of the field overlay."""
    functions = {}
    for path in sorted(glob.glob(os.path.join(root, 'src', 'field', '**', '*.c'), recursive=True)):
        with open(path) as fh:
            text = re.sub(r'//[^\n]*|/\*.*?\*/', '', fh.read(), flags=re.S)
        for match in re.finditer(r'^(?!typedef|struct|extern|static const)[A-Za-z_][\w \t\*]*?\b(\w+)\s*'
                                 r'\(([^;{}]*)\)\s*\{', text, flags=re.M):
            depth = 0
            i = match.end() - 1
            while True:
                if text[i] == '{':
                    depth += 1
                elif text[i] == '}':
                    depth -= 1
                    if depth == 0:
                        break
                i += 1
            functions[match.group(1)] = (match.group(2), expand_macros(text[match.end():i]))
    with open(os.path.join(root, 'include', 'field', 'script_vm.h')) as fh:
        for name, value in re.findall(r'#define (SCRIPT_VAR_\w+) (0x[0-9A-Fa-f]+|\d+)', fh.read()):
            CONSTANT_VARS[name] = int(value, 0)
    with open(os.path.join(root, 'src', 'field', 'scripts', 'virtual_machine.c')) as fh:
        vm = fh.read()
    tables = []
    for name, size in (('g_FieldScriptVMHandlers', 0x100), ('g_FieldScriptVMHandlers2', 0xE3)):
        body = vm.split(name + '[', 1)[1].split('= {', 1)[1].split('};', 1)[0]
        entries = re.findall(r'/\* 0x([0-9A-F]{2}) \*/\s*(?:\(ScriptVMHandler\))?(\w+),', body)
        assert [int(code, 16) for code, _ in entries] == list(range(size)), name
        tables.append([handler for _, handler in entries])
    return functions, tables


def reachable_bodies(functions, name, seen=None):
    """The bodies of a handler and of the helpers that read operands or move the pointer."""
    seen = set() if seen is None else seen
    seen.add(name)
    body = functions[name][1]
    bodies = [body]
    for callee in re.findall(r'\b(\w+)\s*\(', body):
        if callee in seen or callee not in functions or callee in NOT_FOLLOWED or READERS.match(callee):
            continue
        if re.search(r'scriptInstructionPointer|SCRIPT_READ|SCRIPT_IMM|FieldScript(VMGet)?\w*Argument',
                     functions[callee][1]):
            bodies += reachable_bodies(functions, callee, seen)
    return bodies


def number(text):
    text = text.strip()
    return int(text, 0) if re.fullmatch(r'0x[0-9A-Fa-f]+|\d+', text) else None


def analyse(functions, name):
    """(advances, targets, operands, writes) as the source of a handler shows them."""
    text = '\n'.join(reachable_bodies(functions, name))
    ip = r'scriptInstructionPointer'
    advances = {number(v) for v in re.findall(ip + r'\s*\+=\s*([^;]+);', text)}
    if re.search(ip + r'\s*\+\+|\+\+\s*[\w>-]*' + ip, text):
        advances.add(1)
    targets = set()
    for value in re.findall(ip + r'\s*=\s*([^;=]+);', text):
        match = re.fullmatch(r'FieldScriptVMGetInstructionArgument\((\w+)\)', value.strip())
        if match and number(match.group(1)) is not None:
            targets.add(number(match.group(1)))
        else:
            targets.add(value.strip())

    operands = {}  # offset -> (kind, extra); the more specific reading wins

    def add(offset, kind, extra=None):
        rank = {'u8': 0, 'raw': 1, 's16': 2, 'arg': 3, 'flag': 4, 'actor': 5}
        if offset not in operands or rank[kind] > rank[operands[offset][0]]:
            operands[offset] = (kind, extra)

    for n, offset, mask in re.findall(r'FieldScriptArgument(\d)\(\s*(\w+),\s*SCRIPT_READ_U8_REL\((\w+)\)\s*\)', text):
        add(number(offset), 'flag', (number(mask), 0x80 >> (int(n) - 1)))
        add(number(mask), 'u8')
    for offset in re.findall(r'FieldScriptVMGetArgument\(\s*(\w+)\s*\)', text):
        if number(offset) is not None:
            add(number(offset), 'arg')
    for offset in re.findall(r'FieldScriptVMGetActorIndex(?:OrDefault)?\(\s*(\w+)\s*\)', text):
        if number(offset) is not None:
            add(number(offset), 'actor')
    for offset in re.findall(r'FieldScriptVMGetInstructionArgumentS16\(\s*(\w+)\s*\)', text):
        if number(offset) is not None:
            add(number(offset), 's16')
    for offset in re.findall(r'FieldScriptVMGetInstructionArgument\(\s*(\w+)\s*\)', text):
        if number(offset) is not None:
            add(number(offset), 'raw')
    for offset in re.findall(r'SCRIPT_READ_U8_REL\((\w+)\)', text):
        if number(offset) is not None:
            add(number(offset), 'u8')

    # Script variables written: FieldScriptMemoryWriteU16(destination, ...)
    locals_ = {var: number(k) for var, k in re.findall(r'\b(\w+)\s*=\s*FieldScriptVMGetInstructionArgument\((\w+)\)', text)
               if number(k) is not None}
    writes = []
    for body in reachable_bodies(functions, name):
        for dest in re.findall(r'FieldScriptMemoryWriteU16\(\s*([^,]+?)\s*,', body):
            match = re.fullmatch(r'(?:\(\w+\)\s*)?FieldScriptVMGetInstructionArgument\((\w+)\)(?:\s*&\s*0xFFFF)?', dest)
            dest = re.sub(r'\s*&\s*0xFFFF$', '', dest)
            if match and number(match.group(1)) is not None:
                write = ('operand', number(match.group(1)))
            elif dest in locals_:
                write = ('operand', locals_[dest])
            elif dest in CONSTANT_VARS:
                write = ('var', CONSTANT_VARS[dest])
            else:
                write = ('computed', 0)
            if write not in writes:
                writes.append(write)
    return advances, targets, operands, writes


def stall(why):
    return dict(length=1, flow='stall', why=why)


def stop(length, why):
    return dict(length=length, flow='end', why=why)


def plain(length, why, **extra):
    return dict(length=length, flow='next', why=why, **extra)


def branch(length, target, why, **extra):
    return dict(length=length, flow='branch', target=target, why=why, **extra)


# Handlers the analysis cannot decide, from their source. Lengths count from the
# opcode byte (for the FE set: from the byte after 0xFE). 'variant': the length
# depends on the byte at that offset (after the mask).
OVERRIDES = {
    'FieldScriptVMHandlerEndScript': stop(1, 'ends the routine, pointer stays'),
    'FieldScriptVMHandlerReturn': stop(1, 'pops the return address'),
    'FieldScriptVMHandlerStopAndRetargetQueuedScripts': stop(1, 'drops the running script'),
    'FieldScriptVMHandlerResetScriptSlots': stop(1, 'drops every script slot'),
    'FieldScriptVMHandlerPlayerControlLoop': stop(1, 'restores the pointer: the player update loops here'),
    'FieldResetCurrentActorMovement': stop(1, 'yields without advancing: the script rests here'),
    'FieldScriptVMHandlerNoOp': stall('empty: would spin'),
    'FieldScriptVMHandlerEmpty': stall('empty: would spin'),
    'FieldScriptNoOpHandler': stall('empty: would spin'),
    'FieldScriptNoOpHandler1': stall('empty: would spin'),
    'FieldScriptNoOpHandler2': stall('empty: would spin'),
    'FieldScriptNoOpHandler3': stall('empty: would spin'),
    'FieldScriptNoOpHandler5': stall('empty: would spin'),
    'FieldScriptNoOpHandler6': stall('empty: would spin'),
    'FieldScriptNoOpHandler7': stall('empty: would spin'),
    'FieldScriptNoOpHandler8': stall('empty: would spin'),
    'FieldScriptVM2Run': plain(1, 'prefix, decoded as one instruction with the byte that follows'),
    'FieldScriptVMHandlerJmp': dict(length=3, flow='jump', target=1, why='always jumps'),
    'FieldScriptVMHandlerCallScript': dict(length=5, flow='call', target=1, why='pushes pointer + 5'),
    'FieldScriptVMHandlerCallScriptShort': dict(length=3, flow='call', target=1, why='pushes pointer + 3'),
    'FieldScriptHandleTriggerZone2D': dict(length=4, flow='call', target=2, why='calls if inside the zone'),
    'FieldScriptHandleTriggerZone': dict(length=4, flow='call', target=2, why='calls if inside the zone'),
    'FieldScriptVMHandlerConditionalJmp': branch(8, 6, 'two values, an operand/condition byte, the target',
                                                 operands={1: ('cond_a', 5), 3: ('cond_b', 5),
                                                           5: ('cond', None)}),
    'FieldScriptJumpUnlessVariableBitSet': branch(5, 3, 'target goes through a local'),
    'FieldScriptVMHandlerSkipInstructions': dict(length=3, flow='switch', why='jumps over argument * 3 bytes of jumps'),
    'FieldScriptVMAdvanceIpReturn': plain(1, 'pointer + 1 through a local'),
    'FieldScriptVMAdvanceIpReturnAlt': plain(1, 'pointer + 1 through a local'),
    'FieldScriptClearLatchedButtons': plain(1, 'pointer + 1 through a local'),
    'FieldScriptStartStepStream': plain(19, 'pointer + 19 through a pointer'),
    'FieldScriptVMHandlerStartActorScript': plain(3, 'every path adds 3'),
    'FieldScriptVMHandlerJumpActor': plain(0xB, 'launch is 11; the STEP type (3) is 2: it rewinds 11 and adds 13',
                                           variant=(1, 3, {3: 2})),
    'FieldScriptVMHandlerMoveActorAtSpeedUnbounded': plain(2, 'byte 0 sets up (9); else the step form, -9 +11',
                                                           variant=(1, 0xFF, {0: 9})),
    'FieldScriptVMHandlerMoveActorAtSpeedWithFrameCount': plain(4, 'byte 0 sets up (9); else -9 +13',
                                                                variant=(1, 0xFF, {0: 9})),
    'FieldScriptVMHandlerChangeMapWithFade': plain(9, 'ChangeMap adds 5, then reads two fade arguments and adds 4',
                                                   operands={1: ('arg', None), 3: ('arg', None),
                                                             5: ('arg', None), 7: ('arg', None)}),
    'FieldScriptVMHandlerMapTransition': plain(6, 'FieldScriptWalkPlayerToExit adds 6 on arrival',
                                               operands={2: ('arg', None), 4: ('arg', None)}),
    'FieldScriptVMHandlerMapTransitionOffset': plain(6, 'as MapTransition',
                                                     operands={2: ('arg', None), 4: ('arg', None)}),
    'FieldScriptVMHandlerWalkPlayerToPosition': plain(6, 'walks only: no map change',
                                                      operands={1: ('flag', (5, 0x80)), 3: ('flag', (5, 0x40)),
                                                                5: ('u8', None)}),
    'FieldScriptVMHandlerSetUpPartyGearActor': plain(3, 'both paths total 3'),
    'FieldScriptConfigureDefaultParticleBank': plain(2, 'command 1 is 8', variant=(1, 0xFF, {1: 8})),
    'FieldScriptHandleDistortion': plain(2, 'command 0 is 4', variant=(1, 0xFF, {0: 4})),
    'FieldScriptHandleSpriteOperations': plain(2, 'commands 1 and 3 are 10', variant=(1, 0xFF, {1: 10, 3: 10})),
    'FieldScriptRunPaletteFade': plain(2, 'commands 0 and 1 are 6', variant=(1, 0xFF, {0: 6, 1: 6})),
    'FieldScriptScreenImageHandler': plain(2, 'command 1 is 11', variant=(1, 0xFF, {1: 11})),
    'FieldScriptVMHandlerUpdateActorModelSlot': plain(2, 'command 2 (create) is 4', variant=(1, 0xFF, {2: 4})),
    'FieldScriptLoadWdsSoundFile': plain(6, 'command 1 is 2', variant=(1, 0xFF, {1: 2})),
    'FieldScriptVMHandlerOpenTextBoxForActor': plain(5, 'pointer + 1, then FieldTextBoxOpen adds 4 (an absent '
                                                     'actor adds 6)', operands={1: ('actor', None),
                                                                              2: ('raw', None), 4: ('u8', None)}),
    'FieldScriptVMHandlerOpenTextBoxWithActorFace': plain(5, 'as OpenTextBoxForActor',
                                                          operands={1: ('actor', None), 2: ('raw', None),
                                                                    4: ('u8', None)}),
    'FieldScriptAddPartyMemberShort': dict(length=2, flow='skip', skip=2,
                                           why='a full party also skips the 2-byte load-finish that follows'),
    'FieldScriptAddPartyMember': dict(length=3, flow='skip', skip=2,
                                      why='a full party also skips the 2-byte load-finish that follows'),
}


# Handlers whose written variable is computed: the operand's high 12 bits
BIT_WRITERS = {'FieldScriptSetVariableBit': 1, 'FieldScriptClearVariableBit': 1}


def build(root=ROOT):
    """[(name, spec)] for both tables."""
    functions, tables = parse_sources(root)
    result = []
    problems = []
    for table in tables:
        entries = []
        for handler in table:
            advances, targets, operands, writes = analyse(functions, handler)
            override = OVERRIDES.get(handler)
            if override is None:
                positive = {a for a in advances if a is None or a > 0}
                if len(positive) != 1 or None in positive:
                    problems.append(f'{handler}: advances {sorted(map(str, advances))}')
                    continue
                length = positive.pop()
                if not targets:
                    override = plain(length, None)
                elif len(targets) == 1 and isinstance(next(iter(targets)), int):
                    override = branch(length, targets.pop(), None)
                else:
                    problems.append(f'{handler}: targets {sorted(map(str, targets))}')
                    continue
            spec = dict(override)
            spec.pop('why', None)
            size = max([spec['length'], *spec.get('variant', (0, 0, {}))[2].values()])
            if 'operands' not in spec:
                # offsets past the instruction are the handler peeking at the next one
                spec['operands'] = {k: v for k, v in operands.items()
                                    if 0 < k < size and k != spec.get('target')}
            spec['writes'] = [('bitvar', BIT_WRITERS[handler])] if handler in BIT_WRITERS else writes
            entries.append((handler, spec))
        result.append(entries)
    unused = set(OVERRIDES) - {h for t in tables for h in t}
    if unused:
        problems.append(f'overrides for no handler: {sorted(unused)}')
    if problems:
        raise SystemExit('gen_field_opcodes: undecided handlers:\n  ' + '\n  '.join(problems))
    return result


def render(tables):
    lines = ['"""The field script VM\'s instructions. Generated from src/field by',
             'tools/scripts/gen_field_opcodes.py; do not edit."""', '']
    for label, comment, entries in (('OPCODES', 'by opcode byte', tables[0]),
                                    ('OPCODES_FE', 'by the byte after 0xFE; lengths and offsets count from it',
                                     tables[1])):
        lines.append(f'# (handler, spec), {comment}')
        lines.append(f'{label} = (')
        for code, (handler, spec) in enumerate(entries):
            spec = dict(spec)
            spec['operands'] = dict(sorted(spec['operands'].items()))
            lines.append(f'    # 0x{code:02X} {handler}')
            lines.append(f'    ({handler!r},\n     {spec!r}),')
        lines.append(')')
        lines.append('')
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    text = render(build())
    if args.check:
        with open(OUTPUT) as fh:
            if fh.read() != text:
                sys.exit('tools/scripts/psx/field_opcodes.py is stale: run tools/scripts/gen_field_opcodes.py')
        return
    with open(OUTPUT, 'w') as fh:
        fh.write(text)


if __name__ == '__main__':
    main()
