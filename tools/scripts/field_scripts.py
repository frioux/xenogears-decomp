#!/usr/bin/env python3
"""Disassemble and analyse the field maps' event scripts, straight from disc images.

    python3 tools/scripts/field_scripts.py DISC.bin list
    python3 tools/scripts/field_scripts.py DISC.bin dis MAP [--actor N] [--routine N]
    python3 tools/scripts/field_scripts.py DISC1.bin [DISC2.bin] check
    python3 tools/scripts/field_scripts.py DISC1.bin [DISC2.bin] report [-o DIR]
    python3 tools/scripts/field_scripts.py DISC1.bin [DISC2.bin] hints [-o DIR]

A disc image is the raw MODE2/2352 .bin. `list` prints each map number with its actor
and instruction counts; `dis` prints one map's scripts, per actor and routine
(0 init, 1 update, 2 talk, 3 touch, 4-31 started by other scripts): address, opcode,
the handler's name without its prefix, operands (var[n] is the script variable at
byte address n) and jump target. `check` disassembles every routine of every map
and fails if one leaves the bytecode, meets an unknown opcode or an instruction
that never advances, or lands inside another instruction (but for the one known
case, field.KNOWN_PROBLEMS). `report` writes tables of
scenario flag writes, map exits and their guards, the map graph and dialogue to
build/field_scripts/ and prints their totals. `hints` writes, per disc, where each
step of the story is triggered and the exit to take from every map to get there
(psx/field_hints.py says how), as tables and as hints_discN.bin, checks that every
route arrives, and prints counts only.

Instruction lengths and operands come from tools/scripts/psx/field_opcodes.py, which
tools/scripts/gen_field_opcodes.py derives from the handlers' C source. The unit
tests (tools/scripts/test_field_scripts.py, part of `make test`) also run `check` over
the images named in XENOGEARS_DISCS (colon separated) or found under disc/. All output
here is game data: never commit it.
"""

import argparse
import os
import sys

from psx import field, field_analysis, field_hints

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def list_maps(disc):
    for map_num in disc.maps():
        scripts = field.Scripts(field.section(disc.scene(map_num), 'scripts'))
        print(f'{map_num}\t{scripts.actors} actors\t{len(field.disassemble(scripts)[1])} instructions')


def disassemble(disc, map_num, actor, routine):
    data = disc.scene(map_num)
    if data is None:
        sys.exit(f'map {map_num} has no scene file')
    scripts = field.Scripts(field.section(data, 'scripts'))
    routines, insns, problems = field.disassemble(scripts)
    for (a, r), pcs in routines.items():
        if actor not in (None, a) or routine not in (None, r):
            continue
        # unused routine slots repeat the init routine's address
        if routine is None and r >= len(field.ROUTINE_NAMES) and \
                scripts.routines[a][r] in scripts.routines[a][:r]:
            continue
        print(f'actor {a} routine {field_analysis.routine_label(r)} at {scripts.routines[a][r]:04X}')
        for pc in pcs:
            if pc in insns:
                print('    ' + field.format_insn(insns[pc]))
    for problem in problems:
        print(f'problem: {problem}')


def check(discs):
    _, counts = field_analysis.load(discs)
    for number, count in enumerate(counts, 1):
        print(f'disc {number}: {count["maps"]} maps, {count["actors"]} actors, {count["routines"]} routines, '
              f'{count["instructions"]} instructions, {count["covered_bytes"]}/{count["bytecode_bytes"]} bytes '
              f'reached, {count["problems"]} problems ({count["unexplained"]} unexplained) in '
              f'{count["maps_with_problems"]} maps')
    return not any(count['unexplained'] for count in counts)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('disc', nargs='+', help='raw disc image(s), disc 1 first')
    commands = ('list', 'dis', 'check', 'report', 'hints')
    # the command separates the images from its own arguments
    argv = sys.argv[1:]
    at = next((i for i, a in enumerate(argv) if a in commands), None)
    if at is None:
        parser.parse_args(argv)
        parser.error(f'expected one of {", ".join(commands)}')
    command = argv[at]
    rest = argparse.ArgumentParser(prog=f'{parser.prog} DISC.bin {command}')
    if command == 'dis':
        rest.add_argument('map', type=int)
        rest.add_argument('--actor', type=int)
        rest.add_argument('--routine', type=int)
    elif command in ('report', 'hints'):
        rest.add_argument('-o', '--output', default=os.path.join(ROOT, 'build', 'field_scripts'))
    options = rest.parse_args(argv[at + 1:])
    discs = [field.Disc(path) for path in parser.parse_args(argv[:at]).disc]

    if command == 'list':
        list_maps(discs[0])
    elif command == 'dis':
        disassemble(discs[0], options.map, options.actor, options.routine)
    elif command == 'check':
        sys.exit(0 if check(discs) else 1)
    elif command == 'hints':
        os.makedirs(options.output, exist_ok=True)
        text, problems = field_hints.run(discs, options.output)
        print(text, end='')
        print(f'tables written to {options.output}')
        sys.exit('\n'.join(problems[:20]) if problems else 0)
    else:
        os.makedirs(options.output, exist_ok=True)
        print(field_analysis.run(discs, options.output), end='')
        print(f'tables written to {options.output}')


if __name__ == '__main__':
    main()
