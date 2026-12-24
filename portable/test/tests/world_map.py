"""The world map overlay's drawing loops (portable/world_map)."""
import struct

from harness import Case

from . import test
from .model import pack16, random_gte, word16

OVERLAY = "world_map"


def view_matrix(rng, near=True):
    """A PlayStation MATRIX: nine s16, padding, three s32."""
    m = [0x1000 if i % 4 == 0 else rng.randint(-0x200, 0x200) for i in range(9)]
    t = [rng.randint(-600, 600), rng.randint(-400, 400), rng.randint(200, 4000)]
    if not near:
        t = [rng.randint(-0x8000, 0x8000) for _ in range(3)]
    return pack16(*m, rng.getrandbits(16)) + struct.pack("<3i", *t)


def screen_gte(case, rng):
    random_gte(case, rng)
    control = case.gte_control
    control[24], control[25] = 160 << 16, 108 << 16
    control[26] = rng.randint(200, 600)


def grid_sprites(runner, image, rng):
    case = Case(image)
    screen_gte(case, rng)
    columns, rows = rng.randint(1, 20), rng.randint(1, 20)
    camera = [rng.randint(0, columns << 23), rng.getrandbits(20), rng.randint(0, rows << 23), 0]
    count = rng.randint(1, 24)
    records = bytearray()
    for _ in range(count):
        offset = [rng.randint(-1500, 1500) if rng.random() < 0.85 else rng.randint(-0x8000, 0x7FFF) for _ in range(2)]
        shift = [rng.choice([0, 0, columns << 11, -(columns << 11)]), rng.choice([0, 0, rows << 11, -(rows << 11)])]
        records += pack16((camera[0] >> 12) + offset[0] + shift[0], rng.randint(-200, 200),
                          (camera[2] >> 12) + offset[1] + shift[1], rng.getrandbits(16))
    records = case.alloc(records)
    size = rng.choice([30, 30, 200])
    corners = b"".join(pack16(x * size + rng.randint(-9, 9), y * size + rng.randint(-9, 9), rng.randint(-5, 5), 0)
                       for y in (-1, 1) for x in (-1, 1))
    scratch = corners + rng.randbytes(8) + view_matrix(rng, rng.random() < 0.9) + view_matrix(rng) \
        + rng.randbytes(32)
    if rng.random() < 0.15:
        # no rotation and flat corners: the depth is the translation plus the record's z,
        # which puts sprites on either side of the depth limit
        identity = pack16(0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, 0)
        corners = b"".join(pack16(x * 30, y * 30, 0, 0) for y in (-1, 1) for x in (-1, 1))
        scratch = corners + bytes(8) + identity + struct.pack("<3i", 0, 0, 0xE00) \
            + identity + bytes(12) + rng.randbytes(32)
        records = case.alloc(b"".join(pack16((camera[0] >> 12) + rng.randint(-50, 50), 0,
                                             (camera[2] >> 12) + rng.randint(-1, 1), 0) for _ in range(count)))
    case.scratch[:len(scratch)] = scratch
    ot = case.alloc(b"".join(struct.pack("<I", rng.getrandbits(24)) for _ in range(0x1000)))
    packets = case.alloc(rng.randbytes(0x28 * (count + 1)))
    case.globals = {
        "g_WorldMapSpritePrimWriteIndex": ("s16", rng.choice([0, 0, rng.randint(0, 0x1F0), 0x1FE, 0x200])),
        "g_WorldMapCameraTarget": ("vector", camera),
        "g_WorldMapTileColumns": ("s32", columns),
        "g_WorldMapTileRows": ("s32", rows),
    }
    runner.run(case, "WorldMapEmitGridSprites", "WorldMapEmitGridSprites", [records, count, ot, packets],
               compare_gte=[("control", reg) for reg in range(8)])


test("WorldMapEmitGridSprites", lambda image: [("", grid_sprites)], overlay=OVERLAY)


def terrain_block(runner, image, rng):
    case = Case(image)
    screen_gte(case, rng)
    control = case.gte_control
    control[0:5] = [0x1000, 0, 0x1000, 0, 0x1000]
    control[5] = rng.randint(-400, 100) & 0xFFFFFFFF
    control[6] = rng.randint(-400, 100) & 0xFFFFFFFF
    control[7] = rng.choice([rng.randint(300, 1500), rng.randint(2000, 5000), 100])
    step = rng.choice([30, 60, 90])
    vertices = bytearray()
    wild = rng.random() < 0.5
    for row in range(9):
        for column in range(9):
            x, y, z = column * step, row * step, rng.randint(-60, 60)
            if wild and rng.random() < 0.06:
                z = rng.randint(-0x8000, 0x7FFF)
            vertices += pack16(x, y, z, rng.getrandbits(16))
    if rng.random() < 0.15:
        # a flat block facing the camera around the depth limit
        control[5] = control[6] = -4 * step & 0xFFFFFFFF
        control[7] = rng.choice([0xEFF, 0xF00, 0xF01])
        vertices = b"".join(pack16(column * step, row * step, 0, 0) for row in range(9) for column in range(9))
    case.scratch[:len(vertices)] = vertices
    case.scratch[0x288:0x318] = rng.randbytes(0x90)
    cells = case.alloc(rng.randbytes(4 * 9 * 9))
    ot = case.alloc(b"".join(struct.pack("<I", rng.getrandbits(24)) for _ in range(0x1000)))
    packets = case.alloc(rng.randbytes(0x20 * 130))
    case.globals = {"g_WorldMapTerrainPrimCount": ("s32", rng.choice([0, 0, rng.randint(0, 0x700), 0x7F0, 0x7FD,
                                                                        0x7FE, 0x800]))}
    runner.run(case, "WorldMapEmitTerrainBlockPrims", "WorldMapEmitTerrainBlockPrims", [cells, ot, packets])


test("WorldMapEmitTerrainBlockPrims", lambda image: [("", terrain_block)], overlay=OVERLAY)
