#!/usr/bin/env python3
"""Write the dialog portraits as PNGs, from the user's own disc images.

    python3 tools/scripts/voice_portraits.py extract [DISC1.bin] [--dir build/voice]

The voice manifest (voice_script.py) says which portrait a line shows by a face id.
`extract` writes DIR/portraits/face_NNN.png for every face of the game's table, and a
copy enlarged three times in DIR/portraits/x3/. DIR is --dir, else XENOGEARS_VOICE_DIR,
else build/voice. Where DIR/manifest.jsonl exists, every face it uses is then checked to
have a picture. The pictures are game data: keep them out of the repository.

The format (FieldTextBoxLoadPortrait, src/field/dialogue/text_box.c):
g_FieldPortraitArchiveEntries, in the field overlay, holds two bytes a face, each the
file of the field directory counted from 0x46: the face as drawn, and the one shown
when the box is mirrored, usually the same file. A file is an uncompressed TIM, 64 by
64 pixels of 8 bits with a 256 colour CLUT, in which colour 0x0000 is transparent. A
face whose mirrored file differs also gets face_NNN_mirrored.png. The last face, 89, is
blank. The battle events
have their own copy of the table (g_BattleEventPortraitFiles), with the same bytes.
"""

import argparse
import json
import os
import struct
import sys
import zlib

from psx import field

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

DIR_OVERLAYS, FIELD_OVERLAY_FILE = 1, 0x0E  # field.bin in overlays.yaml
FIELD_BASE = 0x8006FAF0  # config/field.yaml
ARCHIVE_ENTRIES = 0x800AE1E0  # g_FieldPortraitArchiveEntries
FACE_COUNT = 90  # the table's pairs
FIRST_FILE = 0x46  # FIELD_PORTRAIT_FIRST_FILE
SIZE = 64  # FIELD_PORTRAIT_SIZE
SCALE = 3
MIN_COLOURS = 8  # fewer is not a drawing

TIM_MAGIC, TIM_8BIT_CLUT = 0x10, 9
CLUT_COLOURS = 256


def decode_tim(data):
    """(width, height, RGBA bytes) of an 8 bit TIM with a CLUT."""
    magic, flags = struct.unpack_from('<II', data)
    if (magic, flags) != (TIM_MAGIC, TIM_8BIT_CLUT):
        raise ValueError(f'not an 8 bit TIM with a CLUT: magic {magic:#x}, flags {flags:#x}')
    # each block: its length, the VRAM rectangle (in halfwords) and the data
    clut_length, _, _, colours, rows = struct.unpack_from('<IHHHH', data, 8)
    if colours * rows < CLUT_COLOURS:
        raise ValueError(f'a CLUT of {colours * rows} colours')
    palette = []
    for value in struct.unpack_from(f'<{CLUT_COLOURS}H', data, 20):
        channels = [value >> shift & 31 for shift in (0, 5, 10)]
        palette.append(bytes([c << 3 | c >> 2 for c in channels] + [255 if value else 0]))
    at = 8 + clut_length
    _, _, _, halfwords, height = struct.unpack_from('<IHHHH', data, at)
    width = halfwords * 2
    pixels = data[at + 12:at + 12 + width * height]
    if len(pixels) != width * height:
        raise ValueError('the TIM ends inside its pixels')
    return width, height, b''.join(palette[p] for p in pixels)


def upscale(width, height, rgba, factor):
    """Nearest neighbour: (width, height, RGBA) `factor` times the size."""
    rows = []
    for y in range(height):
        row = rgba[4 * width * y:4 * width * (y + 1)]
        rows.append(b''.join(row[x:x + 4] * factor for x in range(0, 4 * width, 4)) * factor)
    return width * factor, height * factor, b''.join(rows)


PNG_SIGNATURE = b'\x89PNG\r\n\x1a\n'


def _chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))


def write_png(path, width, height, rgba):
    rows = b''.join(b'\0' + rgba[4 * width * y:4 * width * (y + 1)] for y in range(height))
    with open(path, 'wb') as fh:
        fh.write(PNG_SIGNATURE + _chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0))
                 + _chunk(b'IDAT', zlib.compress(rows, 9)) + _chunk(b'IEND', b''))


def read_png(path):
    """(width, height, RGBA) of a PNG that write_png wrote."""
    with open(path, 'rb') as fh:
        data = fh.read()
    if not data.startswith(PNG_SIGNATURE):
        raise ValueError(f'{path} is not a PNG')
    at, chunks = len(PNG_SIGNATURE), {}
    while at < len(data):
        length = struct.unpack_from('>I', data, at)[0]
        chunks[data[at + 4:at + 8]] = data[at + 8:at + 8 + length]
        at += 12 + length
    width, height = struct.unpack_from('>II', chunks[b'IHDR'])
    rows = zlib.decompress(chunks[b'IDAT'])
    stride = 4 * width + 1
    return width, height, b''.join(rows[stride * y + 1:stride * (y + 1)] for y in range(height))


def face_files(disc):
    """[(file, mirrored file)] of each face id, as files of the field directory."""
    overlay = field.decompress(disc.read(DIR_OVERLAYS, FIELD_OVERLAY_FILE))
    start = ARCHIVE_ENTRIES - FIELD_BASE
    table = overlay[start:start + 2 * FACE_COUNT]
    if len(table) != 2 * FACE_COUNT:
        raise ValueError('the field overlay ends before the portrait table')
    return [(FIRST_FILE + table[i], FIRST_FILE + table[i + 1]) for i in range(0, len(table), 2)]


def picture_name(face, mirrored=False):
    return f'face_{face:03}{"_mirrored" if mirrored else ""}.png'


def extract(disc, directory):
    """Write every face's pictures under `directory`; returns (faces, pictures)."""
    large = os.path.join(directory, f'x{SCALE}')
    os.makedirs(large, exist_ok=True)
    faces = face_files(disc)
    pictures = 0
    for face, (file, mirrored) in enumerate(faces):
        for name, number in [(picture_name(face), file), (picture_name(face, True), mirrored)][:1 + (file != mirrored)]:
            image = decode_tim(disc.read(field.DIR_FIELD, number))
            write_png(os.path.join(directory, name), *image)
            write_png(os.path.join(large, name), *upscale(*image, SCALE))
            pictures += 1
    return len(faces), pictures


def check(directory, faces):
    """[failure] of the pictures of these face ids."""
    failures = []
    for face in sorted(faces):
        path = os.path.join(directory, picture_name(face))
        if not os.path.exists(path):
            failures.append(f'face {face}: no picture')
            continue
        width, height, rgba = read_png(path)
        colours = len({rgba[i:i + 4] for i in range(0, len(rgba), 4)})
        if (width, height) != (SIZE, SIZE):
            failures.append(f'face {face}: {width} by {height}')
        elif colours < MIN_COLOURS:
            failures.append(f'face {face}: {colours} colours')
    return failures


def manifest_faces(path):
    with open(path, encoding='utf-8') as fh:
        return {face for line in fh for face in json.loads(line)['faces']}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=['extract'])
    parser.add_argument('disc', nargs='?', help='a raw disc image; either disc holds the portraits')
    parser.add_argument('--dir', default=os.environ.get('XENOGEARS_VOICE_DIR') or os.path.join(ROOT, 'build', 'voice'))
    options = parser.parse_args()

    from voice_script import disc_images
    path = options.disc or next(iter(disc_images()), None)
    if not path:
        parser.error('no disc image')
    directory = os.path.join(options.dir, 'portraits')
    disc = field.Disc(path)
    try:
        faces, pictures = extract(disc, directory)
    finally:
        disc.close()
    print(f'{faces} faces, {pictures} pictures written to {directory}')

    manifest = os.path.join(options.dir, 'manifest.jsonl')
    if os.path.exists(manifest):
        used = manifest_faces(manifest)
        failures = check(directory, used)
        if failures:
            sys.exit('\n'.join(failures))
        print(f'all {len(used)} faces of the manifest have a picture')


if __name__ == '__main__':
    main()
