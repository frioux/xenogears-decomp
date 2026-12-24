"""Tests of the portrait extractor. The overlay and pictures here are made up; the disc
self-check runs only where disc images are present.

    make voice-script-test
"""

import os
import struct
import tempfile
import unittest

import voice_portraits
import voice_script
from psx import field, lzss


def tim(pixel, width=64, height=64):
    """An 8 bit TIM whose pixel (x, y) is the colour pixel(x, y); colour 0 is 0x0000."""
    colours = [0, 0x001F, 0x03E0, 0x7C00, 0x8000] + list(range(5, 256))
    clut = struct.pack('<IHHHH', 12 + 512, 0, 0, 256, 1) + struct.pack('<256H', *colours)
    pixels = bytes(pixel(x, y) for y in range(height) for x in range(width))
    return (struct.pack('<II', 0x10, 9) + clut
            + struct.pack('<IHHHH', 12 + len(pixels), 0, 0, width // 2, height) + pixels)


class FakeDisc:
    """A field overlay with a portrait table, and the files the table names."""

    def __init__(self):
        table = bytearray(2 * voice_portraits.FACE_COUNT)
        table[2:4] = 1, 2  # face 1 has its own mirrored picture
        start = voice_portraits.ARCHIVE_ENTRIES - voice_portraits.FIELD_BASE
        self.overlay = lzss.compress(bytes(start) + table, pad=True)
        self.files = {0x46 + i: tim(lambda x, y, i=i: (x + y + i) % 32) for i in range(3)}

    def read(self, directory, index):
        if (directory, index) == (voice_portraits.DIR_OVERLAYS, voice_portraits.FIELD_OVERLAY_FILE):
            return self.overlay
        assert directory == field.DIR_FIELD
        return self.files[index]


class Portraits(unittest.TestCase):
    def test_colours_and_transparency(self):
        width, height, rgba = voice_portraits.decode_tim(tim(lambda x, y: x % 5, 8, 2))
        self.assertEqual((width, height), (8, 2))
        self.assertEqual([tuple(rgba[4 * x:4 * x + 4]) for x in range(5)],
                         [(0, 0, 0, 0), (255, 0, 0, 255), (0, 255, 0, 255), (0, 0, 255, 255), (0, 0, 0, 255)])

    def test_other_formats_are_refused(self):
        with self.assertRaises(ValueError):
            voice_portraits.decode_tim(struct.pack('<II', 0x10, 8) + bytes(600))
        with self.assertRaises(ValueError):
            voice_portraits.decode_tim(tim(lambda x, y: 0)[:-1])

    def test_upscale(self):
        self.assertEqual(voice_portraits.upscale(2, 1, b'aaaabbbb', 2), (4, 2, b'aaaaaaaabbbbbbbb' * 2))

    def test_extract_and_check(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual(voice_portraits.extract(FakeDisc(), directory),
                             (voice_portraits.FACE_COUNT, voice_portraits.FACE_COUNT + 1))
            own = os.path.join(directory, 'face_001.png')
            mirrored = os.path.join(directory, 'face_001_mirrored.png')
            self.assertNotEqual(voice_portraits.read_png(own), voice_portraits.read_png(mirrored))
            self.assertFalse(os.path.exists(os.path.join(directory, 'face_000_mirrored.png')))
            large = voice_portraits.read_png(os.path.join(directory, 'x3', 'face_001.png'))
            self.assertEqual(large, voice_portraits.upscale(*voice_portraits.read_png(own), 3))

            self.assertEqual(voice_portraits.check(directory, {0, 1}), [])
            voice_portraits.write_png(own, *voice_portraits.decode_tim(tim(lambda x, y: 1)))
            voice_portraits.write_png(mirrored.replace('001_mirrored', '002'),
                                      *voice_portraits.decode_tim(tim(lambda x, y: x, 32, 32)))
            self.assertEqual(voice_portraits.check(directory, {1, 2, 500}),
                             ['face 1: 1 colours', 'face 2: 32 by 32', 'face 500: no picture'])


class Discs(unittest.TestCase):
    @unittest.skipUnless(voice_script.disc_images(), 'no disc image')
    def test_every_face_has_a_picture(self):
        for path in voice_script.disc_images():
            disc = field.Disc(path)
            self.addCleanup(disc.close)
            with tempfile.TemporaryDirectory() as directory:
                faces, _ = voice_portraits.extract(disc, directory)
                # the table's last face is a blank one, which no line names
                self.assertEqual(voice_portraits.check(directory, range(faces)), ['face 89: 1 colours'])


if __name__ == '__main__':
    unittest.main()
