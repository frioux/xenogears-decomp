"""The model drawing routines (portable/slus_006.64/system/model)."""
import ctypes
import struct

from harness import GP, STACK, Case
from mips import Cpu

from . import test

VERTICES = 64
TRIANGLES = {"GT3": 0x28, "G3": 0x1C, "F3": 0x14, "FT3": 0x20}
QUADS = {"GT4": 0x34, "G4": 0x24, "F4": 0x18, "FT4": 0x28}
ENTRY_STRIDE = 0x14  # five instructions per entry stub
QUAD_ENTRIES = 0x21C  # from ModelDrawPolysAverageZ to its quad entry stubs


def pack16(*values):
    return struct.pack(f"<{len(values)}H", *(v & 0xFFFF for v in values))


def word16(low, high):
    return (low & 0xFFFF) | (high & 0xFFFF) << 16


def mostly(rng, typical, wild=(-0x8000, 0x7FFF), chance=0.06):
    return rng.randint(*wild) if rng.random() < chance else rng.randint(*typical)


def matrix(rng, typical):
    """Nine 4.12 elements as the five control registers that hold them."""
    m = [mostly(rng, typical) for _ in range(9)]
    return [word16(m[0], m[1]), word16(m[2], m[3]), word16(m[4], m[5]), word16(m[6], m[7]), m[8] & 0xFFFF]


def random_gte(case, rng):
    data, control = case.gte_data, case.gte_control
    for reg in range(32):
        data[reg] = rng.getrandbits(32)
    for reg in range(32):
        control[reg] = 0
    # a rotation near the identity, most of the time
    diagonal = rng.choice([(0x1000, 0x1000, 0x1000), (-0x1000, 0x1000, 0x1000), (0x800, 0x2000, 0x1000)])
    m = [diagonal[i // 3] if i % 4 == 0 else rng.randint(-0x300, 0x300) for i in range(9)]
    control[0:5] = [word16(m[0], m[1]), word16(m[2], m[3]), word16(m[4], m[5]), word16(m[6], m[7]), m[8] & 0xFFFF]
    if rng.random() < 0.1:
        control[0:5] = matrix(rng, (-0x2000, 0x2000))
    control[5] = mostly(rng, (-300, 300), (-0x7FFFFFFF, 0x7FFFFFFF), 0.03) & 0xFFFFFFFF
    control[6] = mostly(rng, (-250, 250), (-0x7FFFFFFF, 0x7FFFFFFF), 0.03) & 0xFFFFFFFF
    control[7] = rng.choice([rng.randint(300, 3000)] * 6 + [rng.randint(-600, 600), rng.randint(0x8000, 0x20000), 0])\
        & 0xFFFFFFFF
    control[8:13] = matrix(rng, (-0x1000, 0x1000))
    control[13:16] = [mostly(rng, (0, 0x800), (-0x100000, 0x100000)) & 0xFFFFFFFF for _ in range(3)]
    control[16:21] = matrix(rng, (-0x1000, 0x1000))
    control[21:24] = [mostly(rng, (0, 0x1000), (-0x100000, 0x100000)) & 0xFFFFFFFF for _ in range(3)]
    control[24] = (160 << 16) if rng.random() < 0.9 else rng.getrandbits(32)
    control[25] = (120 << 16) if rng.random() < 0.9 else rng.getrandbits(32)
    control[26] = mostly(rng, (200, 600), (0, 0xFFFF))
    control[27] = rng.randint(-0x8000, 0x7FFF) & 0xFFFFFFFF
    control[28] = rng.randint(-0x2000000, 0x2000000) & 0xFFFFFFFF
    control[29] = rng.choice([0x155, 0x155, 0x155, 1, rng.randint(-0x8000, 0x7FFF)]) & 0xFFFFFFFF
    control[30] = rng.choice([0x100, 0x100, 0x100, 1, rng.randint(-0x8000, 0x7FFF)]) & 0xFFFFFFFF


def exact_screen(case, rng):
    """A transform that maps vx, vy with vz = 0 to the screen exactly (identity rotation,
    depth equal to the projection distance), so that vertices land on the screen edges."""
    control = case.gte_control
    control[0:5] = [0x1000, 0, 0x1000, 0, 0x1000]
    control[26] = distance = rng.randint(200, 600)
    control[5], control[6], control[7] = 0, 0, distance
    control[24], control[25] = 160 << 16, 120 << 16


def edge_vectors(rng, count):
    xs = (-161, -160, -159, -1, 0, 1, 159, 160, 161)
    ys = (-121, -120, -119, -1, 0, 1, 118, 119, 120)
    return b"".join(pack16(rng.choice(xs), rng.choice(ys), rng.choice((0, 0, 0, -600, 1)), 0) for _ in range(count))


def vectors(rng, count, typical):
    return b"".join(pack16(mostly(rng, typical), mostly(rng, typical), mostly(rng, typical), rng.getrandbits(16))
                    for _ in range(count))


class Run:
    """A case for a ModelPacketRenderFn: vertices, records, packets and an ordering table."""

    def __init__(self, image, rng, packet_size, light_stride=0):
        self.case = case = Case(image)
        random_gte(case, rng)
        self.count = rng.choice([0, 1, 2] + [rng.randint(1, 12)] * 5)
        spread = rng.choice([80, 250, 250, 900])
        edges = rng.random() < 0.15
        if edges:
            exact_screen(case, rng)
        vertices = case.alloc(edge_vectors(rng, VERTICES) if edges else vectors(rng, VERTICES, (-spread, spread)))
        normals = case.alloc(vectors(rng, VERTICES, (-0x1000, 0x1000)))
        # one record past the run is read
        records = bytearray()
        for _ in range(self.count + 1):
            first = rng.randrange(VERTICES)
            near = [(first + rng.randrange(-3, 4)) % VERTICES for _ in range(3)]
            records += pack16(first, *near)
        self.records = case.alloc(records)
        packets = case.alloc(rng.randbytes(packet_size * (self.count + 2)))
        ot = case.alloc(b"".join(struct.pack("<I", rng.getrandbits(24)) for _ in range(0x10000)))
        light = 0
        if light_stride:
            light = case.alloc(rng.randbytes(light_stride * (self.count + 2)))
        width, height = (320, 240) if edges or rng.random() < 0.8 else (rng.randint(0, 800), rng.randint(1, 600))
        case.globals = {
            "g_pCurModelVertices": ("ptr", vertices),
            "g_pCurModelNormals": ("ptr", normals),
            "g_pCurModelOt": ("ptr", ot),
            "g_pCurModelPacket": ("ptr", packets),
            "g_ModelEmittedPacketCount": ("s32", rng.randint(0, 1000)),
            "g_GfxOTDepthShift": ("s32", rng.choice([0, 1, 2, 4, 5, 8])),
            "g_ModelClipBottom": ("u32", ((height - 1) << 16) & 0xFFFFFFFF),
            "g_ModelClipRight": ("u32", width),
            "g_NearColor": ("u8", rng.getrandbits(8)),
            "g_NearColorG": ("u8", rng.getrandbits(8)),
            "g_NearColorB": ("u8", rng.getrandbits(8)),
        }
        if light_stride:
            case.globals["g_pCurModelLightData"] = ("ptr", light)
        self.light = light
        self.light_stride = light_stride

    def normals_after(self, rng):
        """Light data made of normals rather than random words."""
        case = self.case
        offset = self.light & 0x1FFFFF
        for i in range(self.count + 2):
            data = vectors(rng, 1, (-0x1000, 0x1000))
            at = offset + i * self.light_stride + self.light_stride - 8
            case.ram[at:at + 8] = data

    def __call__(self, runner, entry, c_name):
        return runner.run(self.case, entry, c_name, [self.records, self.count])


def draw(entry_of, c_name, packet_size, light_stride=0, scratch=False):
    def run_case(runner, image, rng):
        run = Run(image, rng, packet_size, light_stride)
        if light_stride:
            run.normals_after(rng)
        if scratch:
            run.case.ignore_scratch = [(0, 12)]
        run(runner, entry_of(image), c_name)
    return run_case


def at(symbol, offset=0):
    return lambda image: image.symbols[symbol] + offset


def family(routine, layouts, base=0):
    return [(kind, draw(at(routine, base + i * ENTRY_STRIDE), routine + kind, layouts[kind]))
            for i, kind in enumerate(layouts)]


test("ModelDrawPolysAverageZ",
     lambda image: family("ModelDrawPolysAverageZ", TRIANGLES)
     + family("ModelDrawPolysAverageZ", QUADS, QUAD_ENTRIES))
for routine, layouts in (("ModelDrawTrianglesNearZ", TRIANGLES), ("ModelDrawTrianglesFarZ", TRIANGLES),
                         ("ModelDrawQuadsNearZ", QUADS), ("ModelDrawQuadsFarZ", QUADS)):
    test(routine, lambda image, routine=routine, layouts=layouts: family(routine, layouts))


def single(name, packet_size, light_stride=0, scratch=False):
    test(name, lambda image: [("", draw(at(name), name, packet_size, light_stride, scratch))])


single("ModelDrawLitPolyF3", 0x14, 12)
single("ModelDrawLitPolyF4", 0x18, 12)
single("ModelDrawLitPolyFT3", 0x20, 8)
single("ModelDrawLitPolyFT4", 0x28, 8)
single("ModelDrawLitPolyG3", 0x1C, 4, scratch=True)
single("ModelDrawLitPolyGT3", 0x28, scratch=True)
single("ModelDrawDepthCuedPolyFT3FarZ", 0x20)
single("ModelDrawDepthCuedPolyFT4AverageZ", 0x28)
single("ModelDrawDepthCuedPolyFT4FarZ", 0x28)

test("ModelDrawDepthCuedTrianglesAverageZ", lambda image: [
    (kind, draw(at("ModelDrawDepthCuedTrianglesAverageZ", offset),
                "ModelDrawDepthCuedTrianglesAverageZ" + kind, size))
    for kind, offset, size in (("F3", 0, 0x14), ("FT3", ENTRY_STRIDE, 0x20))])


def env_map(patch):
    def run_case(runner, image, rng):
        run = Run(image, rng, 0x20)
        values = [6, 6, 0x40, 0x40]
        if patch:
            values = [rng.choice([0, 6, 7, rng.randint(0, 31)]), rng.choice([0, 6, 7, rng.randint(0, 31)]),
                      rng.randint(-0x8000, 0x7FFF), rng.randint(-0x8000, 0x7FFF)]
            # the retail setter patches this case's copy of the code
            cpu = Cpu(run.case.ram, run.case.scratch, runner.lib)
            cpu.gp = GP
            cpu.executed = runner.executed
            cpu.call(image.symbols["ModelSetEnvMapUvTransform"], values, STACK)
        runner.lib.ModelSetEnvMapUvTransform(ctypes.c_int16(values[0]), ctypes.c_int16(values[1]),
                                             ctypes.c_int32(values[2]), ctypes.c_int32(values[3]))
        run(runner, "ModelDrawEnvMapPolyFT3", "ModelDrawEnvMapPolyFT3")
    return run_case


test("ModelDrawEnvMapPolyFT3", lambda image: [("patched", env_map(True)), ("defaults", env_map(False))],
     ["ModelDrawEnvMapPolyFT3", "ModelSetEnvMapUvTransform"])
