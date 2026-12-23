#!/usr/bin/env python3
"""Test build_disc.py. Needs an original image and a matching build/out; writes only
under build/disc/test/ (a few images at a time, cloned where the filesystem can).

    python3 tools/scripts/test_build_disc.py <disc1.bin> [<disc2.bin>]
"""

import io
import os
import random
import shutil
import struct
import sys

import build_disc
from build_disc import DATA, EXE_NAME, Disc, DiscError, ROOT, sectors
from cdrom import ecc
from cdrom.cdxa import CdromXa
from psx import lzss
from psx.overlay import OverlayExtractor, parse_yaml

HERE = os.path.dirname(os.path.abspath(__file__))
OVERLAYS = os.path.join(HERE, 'overlays.yaml')
BUILT = os.path.join(ROOT, 'build', 'out')
WORK = os.path.join(ROOT, 'build', 'disc', 'test')


def quiet(*_):
    pass


def game_decompress(stream):
    """LZSSDecompress as the game runs it: whole groups, ending exactly on the size."""
    size = struct.unpack_from('<I', stream)[0]
    out = bytearray()
    pos = 4
    while len(out) != size:
        assert len(out) < size, 'the last group runs past the stated size'
        flags = stream[pos]
        pos += 1
        for bit in range(8):
            if flags >> bit & 1:
                offset = stream[pos] | (stream[pos + 1] & 0xF) << 8
                length = (stream[pos + 1] >> 4) + 3
                pos += 2
                assert 0 < offset <= len(out), 'back-reference outside the output'
                for _ in range(length):
                    out.append(out[-offset])
            else:
                out.append(stream[pos])
                pos += 1
    assert pos == len(stream), 'bytes left over'
    return bytes(out)


def round_trip(data, pad=False):
    stream = lzss.compress(data, pad=pad)
    out = io.BytesIO()
    lzss.decompress(io.BytesIO(stream), out)
    padding = len(out.getvalue()) - len(data)
    assert 0 <= padding < 8 and (pad or not padding)
    assert out.getvalue() == data + bytes(padding)
    assert game_decompress(stream) == out.getvalue()
    return stream, padding


def test_identity(originals):
    for original in originals:
        output = os.path.join(WORK, 'identity.bin')
        build_disc.build(original, output, BUILT, OVERLAYS, log=quiet)
        ours, theirs = build_disc.sha1(output), build_disc.sha1(original)
        assert ours == theirs
        print(f'a. disc {Disc(original).number}: matching build gives sha1 {ours}, the original')


def test_edc_ecc(original, wanted=4000):
    image = Disc(original).image
    checked = 0
    step = image.sector_count // wanted
    for lba in list(range(0, 200)) + list(range(200, image.sector_count, step)):
        sector = image.raw(lba)
        # Form 2 (streams) and the blank sectors after the last file carry no Form 1 code
        if sector[18] & ecc.SUBMODE_FORM2 or not any(sector[16:]):
            continue
        assert ecc.form1_sector(lba, sector[ecc.SUBHEADER], sector[ecc.DATA]) == sector, lba
        checked += 1
    print(f'b. EDC/ECC recomputed for {checked} original Form 1 sectors, all equal')


def test_compressor(original):
    disc = Disc(original)
    binaries = build_disc.find_binaries(disc, OVERLAYS)
    seen = set()
    for binary in binaries:
        if binary.compressed and binary.name not in seen:
            seen.add(binary.name)
            with open(os.path.join(BUILT, binary.name), 'rb') as fh:
                stream, padding = round_trip(fh.read())
            theirs = disc.entries[binary.index][1]
            print(f'c. {binary.name}: {len(stream)} bytes, original {theirs} '
                  f'({len(stream) - theirs:+}), capacity {disc.capacity(binary.index) * DATA}')

    rng = random.Random(1)
    noise = bytes(rng.getrandbits(8) for _ in range(100003))
    cases = {'empty': b'', 'zeros': bytes(100001), 'random 100003': noise,
             'random 4096': noise[:4096], 'repeating': b'ab' * 5000 + b'c',
             'far repeat': noise[:4095] * 3}
    cases.update({f'zeros {n}': bytes(n) for n in range(1, 40)})
    for name, data in cases.items():
        stream, padding = round_trip(data, pad=True)
        if not name.startswith('zeros ') or name == 'zeros':
            print(f'c. {name}: {len(data)} -> {len(stream)} bytes, {padding} padding')
    try:
        lzss.compress(noise[:13])
    except ValueError as err:
        print(f'c. 13 random bytes without pad: ValueError: {err}')
    else:
        raise AssertionError('no error')
    for n in range(1, 200):
        round_trip(bytes(rng.choice(b'abcdefgh') for _ in range(n)), pad=True)
    print('c. 1-39 zeros and 199 small-alphabet strings round-trip')


def modified(name, changes):
    """A copy of build/out with the named files passed through the given functions."""
    directory = os.path.join(WORK, name)
    shutil.rmtree(directory, ignore_errors=True)
    os.makedirs(directory)
    for entry in os.listdir(BUILT):
        if entry.endswith('.bin') or entry == EXE_NAME:
            shutil.copy(os.path.join(BUILT, entry), directory)
    for filename, change in changes.items():
        path = os.path.join(directory, filename)
        with open(path, 'rb') as fh:
            data = fh.read()
        with open(path, 'wb') as fh:
            fh.write(change(data))
    return directory


def patch(at, new):
    return lambda data: data[:at] + new + data[at + len(new):]


def build_and_verify(original, built, label, **options):
    output = os.path.join(WORK, 'changed.bin')
    print(f'd. {label}:')
    lines = []
    build_disc.build(original, output, built, OVERLAYS, log=lines.append, **options)
    build_disc.verify(original, output, built, OVERLAYS, log=lines.append)
    for line in lines:
        if not line.startswith('  battle_effect_0'):
            print('     ' + line.replace(ROOT + '/', ''))
    effects = sum(line.startswith('  battle_effect_0') for line in lines)
    if effects:
        print(f'     ... and {effects} battle_effect_0 entries')
    return output


def extracted(image, name):
    out = os.path.join(WORK, 'extracted')
    os.makedirs(out, exist_ok=True)
    with CdromXa(image) as cd:
        overlay = next(o for o in parse_yaml(OVERLAYS) if o.name == name)
        OverlayExtractor(cd).extract(overlay, out)
    with open(os.path.join(out, name), 'rb') as fh:
        return fh.read()


def test_changes(original):
    mark = b'BUILD_DISC TEST!'
    built = modified('same-size', {'lib_gear.bin': patch(0x100, mark),
                                   'field.bin': patch(0x100, mark),
                                   EXE_NAME: patch(0x20000, mark)})
    output = build_and_verify(original, built, 'bytes changed, sizes kept (lib_gear, field, exe)')
    for name in ('lib_gear.bin', 'field.bin'):
        assert extracted(output, name)[0x100:0x100 + len(mark)] == mark
    print('     extract_overlays code returns the changed bytes')

    # lib_gear's entry is 50,868 bytes in 25 sectors: 332 spare
    size = 50868
    built = modified('slack', {'lib_gear.bin': patch(size, b'\x11' * 300)})
    output = build_and_verify(original, built, 'lib_gear grown by 300 bytes, inside its sectors')
    assert extracted(output, 'lib_gear.bin')[size:size + 300] == b'\x11' * 300

    built = modified('grown', {'lib_gear.bin': lambda d: d + b'\x22' * 4096})
    output = build_and_verify(original, built, 'lib_gear grown by two sectors')
    assert extracted(output, 'lib_gear.bin')[-4096:] == b'\x22' * 4096
    try:
        build_disc.build(original, output, built, OVERLAYS, relocate=False, log=quiet)
    except DiscError as err:
        print('d. the same with relocate=False:')
        print('     ' + str(err).replace('\n', '\n     '))
    else:
        raise AssertionError('no error')

    rng = random.Random(2)
    noise = bytes(rng.getrandbits(8) for _ in range(4000))
    for extra, label in ((1500, 'inside its sectors'), (4000, 'out of its sectors')):
        built = modified('grown-compressed', {'movie.bin': lambda d: d + noise[:extra]})
        output = build_and_verify(original, built,
                                  f'movie (compressed) grown by {extra} random bytes, {label}')
        assert extracted(output, 'movie.bin')[-extra:] == noise[:extra]

    built = modified('grown-exe', {EXE_NAME: lambda d: d + b'\x33' * DATA})
    output = build_and_verify(original, built, 'executable grown by one sector')
    disc = Disc(output)
    assert disc.exe_size % DATA == 0 and disc.exe_lba >= Disc(original).data_end()


def test_disc2(original):
    built = modified('disc2', {'lib_gear.bin': lambda d: d + b'\x22' * 4096,
                               EXE_NAME: patch(0x20000, b'BUILD_DISC TEST!')})
    output = build_and_verify(original, built, 'disc 2, executable changed and lib_gear grown')

    # verify has to notice a damaged sector
    lba = Disc(output).entries[2143][0]
    with open(output, 'r+b') as fh:
        fh.seek(lba * ecc.SECTOR_SIZE + 2100)
        byte = fh.read(1)[0]
        fh.seek(-1, os.SEEK_CUR)
        fh.write(bytes([byte ^ 1]))
    try:
        build_disc.verify(original, output, built, OVERLAYS, log=quiet)
    except DiscError as err:
        print(f'd. --verify after flipping one parity bit: {err}')
    else:
        raise AssertionError('damage not noticed')


def main():
    originals = sys.argv[1:]
    if not originals:
        sys.exit(__doc__)
    os.makedirs(WORK, exist_ok=True)
    try:
        test_identity(originals)
        test_edc_ecc(originals[0])
        test_compressor(originals[0])
        test_changes(originals[0])
        for original in originals[1:]:
            test_disc2(original)
    finally:
        shutil.rmtree(WORK, ignore_errors=True)
    print('all tests passed')


if __name__ == '__main__':
    main()
