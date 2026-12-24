"""The main exe's memory, decompression, palette and ordering table routines."""
import ctypes
import random
import struct

from harness import ARENA, Case

from . import test


def words(rng, count):
    return rng.randbytes(count * 4)


def clear_memory(runner, image, rng):
    case = Case(image)
    block = case.alloc(words(rng, 80))
    start = block + 4 * rng.randint(0, 8)
    end = start + 4 * rng.choice([0, 1, rng.randint(2, 64)])
    runner.run(case, "ClearMemory", "ClearMemory", [start, end])


test("ClearMemory", lambda image: [("", clear_memory)])


def lzss_stream(rng):
    """A well-formed compressed stream and the size it expands to."""
    body = bytearray()
    size = 0
    # a few long streams, so that the farthest offsets are reached
    for _ in range(rng.choice([0, 1] + [rng.randint(2, 40)] * 17 + [500])):
        flags = 0
        items = bytearray()
        for bit in range(8):
            if size and rng.random() < 0.5:
                flags |= 1 << bit
                offset = rng.choice([0, 1, rng.randint(1, min(size, 0xFFF)), min(size, 0xFFF)])
                offset = min(offset, size)
                length = rng.randint(3, 18)
                items += bytes([offset & 0xFF, (offset >> 8) | (length - 3) << 4])
                size += length
            else:
                items.append(rng.randrange(256))
                size += 1
        body += bytes([flags]) + items
    return struct.pack("<I", size) + bytes(body), size


def lzss(heap):
    def run_case(runner, image, rng):
        case = Case(image)
        stream, size = lzss_stream(rng)
        # a byte past the stream is read
        source = case.alloc(stream + rng.randbytes(4))
        out = case.alloc(rng.randbytes(size + 32)) + 16
        if not heap:
            runner.run(case, "LZSSDecompress", "LZSSDecompress", [source, out])
            return
        block = out if rng.random() < 0.85 else 0
        ctypes.c_void_p.in_dll(runner.lib, "g_TestHeapResult").value = runner.host(block) if block else None
        calls = []

        def heap_alloc(cpu):
            calls.append((cpu.r[4], cpu.r[5]))
            # as after a real call, the argument and temporary registers are gone
            for reg in range(1, 16):
                cpu.r[reg] = 0x6B000000 + reg
            cpu.r[2] = block

        flags = rng.randrange(4)
        runner.run(case, "LZSSHeapDecompress", "LZSSHeapDecompress", [source, flags], result="ptr",
                   hooks={image.symbols["HeapAlloc"]: heap_alloc})
        if calls != [(size, flags)]:
            raise AssertionError(f"HeapAlloc calls {calls}")
    return run_case


test("LZSSDecompress", lambda image: [("", lzss(False))])
test("LZSSHeapDecompress", lambda image: [("", lzss(True))])


def main_task_index(runner, image, rng):
    case = Case(image)
    case.globals = {"g_BattlingMainTaskIndex": ("s32", rng.getrandbits(32))}
    runner.run(case, "BattlingSetMainTaskIndex", "BattlingSetMainTaskIndex", [rng.getrandbits(31)])


test("BattlingSetMainTaskIndex", lambda image: [("", main_task_index)])


def colors(rng, count):
    special = (0, 1, 0x20, 0x400, 0x8000, 0x8001, 0x7FFF, 0xFFFF, 0x1F, 0x3E0, 0x7C00)
    return b"".join(struct.pack("<H", rng.choice(special) if rng.random() < 0.4 else rng.getrandbits(16))
                    for _ in range(count))


def palette(name, sources):
    def run_case(runner, image, rng):
        case = Case(image)
        count = rng.choice([0, 1, rng.randint(2, 64)])
        level = rng.choice([0, 32, rng.randint(0, 32), rng.randint(-32, 200)])
        blocks = [case.alloc(colors(rng, count + 2)) for _ in range(sources)]
        destination = case.alloc(colors(rng, count + 2))
        if rng.random() < 0.2:
            destination = rng.choice(blocks)
        args = [count, level, destination, *blocks]
        runner.run(case, name, name, args)
    return run_case


test("GfxFadePalette", lambda image: [("", palette("GfxFadePalette", 1))])
test("GfxBlendPalette", lambda image: [("", palette("GfxBlendPalette", 2))])

ADD_PRIMS = ["AddPrim" + n for n in (
    "PolyF3", "PolyFT3", "PolyG3", "PolyGT3", "PolyF4", "PolyFT4", "PolyG4", "PolyGT4", "LineF2", "LineG2",
    "LineF3", "LineG3", "LineF4", "LineG4", "Sprt", "Sprt8", "Sprt16", "Tile", "Tile1", "Tile8", "Tile16")]


def add_prim(name):
    def run_case(runner, image, rng):
        case = Case(image)
        entry = case.alloc(struct.pack("<I", rng.getrandbits(24)))
        prim = case.alloc(rng.randbytes(64))
        runner.run(case, name, name, [entry, prim])
    return run_case


test("AddPrim", lambda image: [(name, add_prim(name)) for name in ADD_PRIMS], ADD_PRIMS)
