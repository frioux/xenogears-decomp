"""The battling overlay's routines (portable/battling)."""
import struct

from harness import Case

from . import test
from .model import VERTICES, exact_screen, edge_vectors, pack16, random_gte, vectors

OVERLAY = "battling"


def battle_test(name, run_case, functions=None):
    test(name, lambda image: [("", run_case)], functions, OVERLAY)


def copy_words(runner, image, rng):
    case = Case(image)
    count = 4 * rng.randint(1, 64)
    source = case.alloc(rng.randbytes(count))
    destination = case.alloc(rng.randbytes(count + 16))
    runner.run(case, "BattleCopyWords", "BattleCopyWords", [destination, source, count])


battle_test("BattleCopyWords", copy_words)


def blur(runner, image, rng):
    case = Case(image)
    count = rng.choice([2, 3, 321, rng.randint(2, 700)])
    pixels = case.alloc(rng.randbytes(2 * (count + 320 + 4)))
    runner.run(case, "BattleBlurImage", "BattleBlurImage", [pixels, pixels + 2 * count])


battle_test("BattleBlurImage", blur)


def scale_matrix(runner, image, rng):
    case = Case(image)
    random_gte(case, rng)
    typical = rng.choice([0x1000, 0x7FFF])
    elements = [rng.randint(-typical, typical) for _ in range(10)]
    matrix = case.alloc(pack16(*elements) + rng.randbytes(12), 8)
    scale = case.alloc(pack16(*[rng.choice([0x1000, rng.randint(-0x8000, 0x7FFF)]) for _ in range(4)]))
    runner.run(case, "BattleScaleMatrixColumns", "BattleScaleMatrixColumns", [matrix, scale],
               compare_gte=[("control", reg) for reg in range(5)])


battle_test("BattleScaleMatrixColumns", scale_matrix)


def grid_spans(runner, image, rng):
    case = Case(image)
    random_gte(case, rng)
    control = case.gte_control
    camera_x, camera_z = rng.randint(0, 0x7F00), rng.randint(0, 0x7F00)
    grid = bytearray()
    for _ in range(128 * 128):
        grid += pack16(0, 0)
    spans_end = bytearray(0x80)
    spans_start = bytearray([0xFF] * 0x80)
    rows = rng.sample(range(127), 5) + [0, 126]
    home_column, home_row = camera_x >> 8, camera_z >> 8
    rows += [min(126, home_row + i) for i in range(4)]
    for row in rows:
        start = max(0, min(126, home_column + rng.randint(-4, 2)))
        end = max(0, min(127, start + rng.choice([-1, 0, 1, 2, 5])))
        spans_start[row] = 0xFF if rng.random() < 0.08 else start
        spans_end[row] = 0 if rng.random() < 0.08 else end
        for column in range(start, min(127, start + 7)):
            for r in (row, row + 1):
                offset = (r * 128 + column) * 4
                grid[offset:offset + 4] = pack16(rng.randint(-200, 200), rng.getrandbits(16))
    cells = case.alloc(grid + bytes(1024))
    case.scratch[0x00:0x80] = spans_end
    case.scratch[0x80:0x100] = spans_start
    case.scratch[0x100:0x120] = rng.randbytes(32)
    case.scratch[0x120:0x150] = rng.randbytes(48)
    ot = case.alloc(b"".join(struct.pack("<I", rng.getrandbits(24)) for _ in range(0x1000)))
    pools = [case.alloc(rng.randbytes(0x20 * 160)) for _ in range(2)]
    if rng.random() < 0.8:
        # the floor in front of the camera
        control[5], control[6] = rng.randint(-300, 300) & 0xFFFFFFFF, rng.randint(0, 300) & 0xFFFFFFFF
        control[7] = rng.randint(300, 2000)
    case.gte_data[6] = 0x24000000 | rng.getrandbits(24)
    case.globals = {
        "g_BattleDrawBufferIndex": ("u8", rng.randrange(2)),
        "g_BattleSpanPrimPools": ("ptr2", pools),
        "g_BattleGridCells": ("ptr", cells),
        "g_ModelPolyCount": ("s32", rng.randint(0, 1000)),
        "g_ModelEmittedPacketCount": ("s32", rng.randint(0, 1000)),
    }
    runner.run(case, "BattleDrawGridSpans", "BattleDrawGridSpans", [ot, camera_x, camera_z])


battle_test("BattleDrawGridSpans", grid_spans)


def task_globals(name):
    def run_case(runner, image, rng):
        case = Case(image)
        buffer = case.alloc(rng.randbytes(8))
        case.globals = {"g_BattleMainStackPointer": ("u32", rng.getrandbits(32)),
                        "g_BattleCurrentTask": ("u32", rng.getrandbits(32))}
        runner.run(case, name, name, [buffer])
    return run_case


battle_test("BattleSaveTaskGlobals", task_globals("BattleSaveTaskGlobals"))
battle_test("BattleLoadTaskGlobals", task_globals("BattleLoadTaskGlobals"))


def project_to_ground(runner, image, rng):
    case = Case(image)
    random_gte(case, rng)
    count = rng.randint(1, 20)
    light = [rng.randint(-0x10000, 0x10000), rng.choice([-0x10000, rng.randint(-0x10000, 0x10000)]),
             rng.randint(-0x10000, 0x10000), rng.getrandbits(32)]
    if rng.random() < 0.2:
        # a light level with some of the vertices: identity transform, vy from a few values
        case.gte_control[0:8] = [0x1000, 0, 0x1000, 0, 0x1000, 0, 0, 0]
        light[1] = rng.choice([-5, -4, 0, 7, 8])
        source = b"".join(pack16(rng.randint(-99, 99), rng.choice([-5, -4, 0, 1, 7, 8, 40]), rng.randint(-99, 99), 0)
                          for _ in range(count + 1))
    else:
        source = vectors(rng, count + 1, (-600, 600))
    source = case.alloc(source)
    destination = case.alloc(rng.randbytes(8 * count + 8))
    case.globals = {"g_BattleShadowPlaneNormal": ("vector", light)}
    runner.run(case, "BattleProjectVertsToGround", "BattleProjectVertsToGround", [source, destination, count])


battle_test("BattleProjectVertsToGround", project_to_ground)


def shadows(name, packet_size):
    def run_case(runner, image, rng):
        case = Case(image)
        random_gte(case, rng)
        count = rng.choice([0, 1, rng.randint(2, 12), rng.randint(2, 12)])
        edges = rng.random() < 0.2
        if edges:
            exact_screen(case, rng)
        if edges and rng.random() < 0.5:
            # every vertex along the bottom edge, some exactly at its left end
            data = b"".join(pack16(rng.choice((-161, -160, 159, 160)), rng.choice((118, 119, 120)), 0, 0)
                            for _ in range(VERTICES))
        else:
            data = edge_vectors(rng, VERTICES) if edges else vectors(rng, VERTICES, (-200, 200))
        vertices = case.alloc(data)
        polygons = bytearray()
        for _ in range(count + 1):
            polygons += pack16(*[rng.randrange(VERTICES) for _ in range(4)])
        polygons = case.alloc(polygons)
        packets = case.alloc(rng.randbytes(packet_size * (count + 2)))
        ot = case.alloc(struct.pack("<I", rng.getrandbits(24)))
        width, height = (320, 240) if edges or rng.random() < 0.8 else (rng.randint(0, 800), rng.randint(1, 600))
        case.globals = {
            "g_pCurModelVertices": ("ptr", vertices),
            "g_pCurModelPacket": ("ptr", packets),
            "g_pCurModelOt": ("ptr", ot),
            "g_ModelEmittedPacketCount": ("s32", rng.randint(0, 1000)),
            "g_ModelClipBottom": ("u32", ((height - 1) << 16) & 0xFFFFFFFF),
            "g_ModelClipRight": ("u32", width),
        }
        runner.run(case, name, name, [polygons, count])
    return run_case


battle_test("BattleAddShadowTriangles", shadows("BattleAddShadowTriangles", 0x14))
battle_test("BattleAddShadowQuads", shadows("BattleAddShadowQuads", 0x18))


def rotate_by_depth(runner, image, rng):
    case = Case(image)
    random_gte(case, rng)
    vector = case.alloc(vectors(rng, 1, (-0x1000, 0x1000)))
    out = case.alloc(rng.randbytes(8))
    scale = rng.choice([0x1000, rng.randint(-0x8000, 0x7FFF), rng.getrandbits(31)])
    runner.run(case, "BattleEffectRotateVectorByDepth", "BattleEffectRotateVectorByDepth", [vector, out, scale],
               compare_gte=[("data", reg) for reg in (8, 9, 10, 11, 20, 21, 22, 25, 26, 27)])


battle_test("BattleEffectRotateVectorByDepth", rotate_by_depth)
