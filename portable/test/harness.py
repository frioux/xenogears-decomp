"""Runs a retail routine (under mips.py) and its equivalent from portable/ (compiled for
this machine) on the same memory and GTE state, and compares what they leave behind.

Both sides see a 2 MB image of PlayStation RAM holding the built binaries and the case's
data. The C works on a copy of it in host memory, its pointer globals pointing into the
copy; afterwards the two images, the scratchpads and the globals must agree byte for byte.
The binaries are read from build/out at run time.
"""
import ctypes
import os
import subprocess
import sys
from pathlib import Path

from mips import Cpu

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "scripts"))
from elfmini import Elf  # noqa: E402

PORTABLE = ROOT / "portable"
BUILD = ROOT / "build" / "portable"
RAM_SIZE = 0x200000
SCRATCH_SIZE = 0x400
ARENA = 0x80100000     # free for the cases' data
STACK = 0x801FF000
STACK_DEPTH = 0x100    # below STACK, not compared
GP = 0x80059170


def build_library():
    BUILD.mkdir(parents=True, exist_ok=True)
    library = BUILD / "portable.so"
    sources = sorted(p for p in PORTABLE.rglob("*.c"))
    command = [os.environ.get("CC", "cc"), "-shared", "-fPIC", "-O1", "-std=gnu11", "-funsigned-char",
               "-fno-strict-aliasing", "-Wall", "-Werror", "-Wno-unknown-pragmas", "-fno-builtin",
               # include/types.h finds its neighbour first, so the replacement goes in ahead
               "-include", str(PORTABLE / "include" / "psyq" / "sys" / "types.h"),
               "-I", str(PORTABLE / "include"), "-I", str(ROOT / "include"), "-DSKIP_ASM", "-DM2CTX",
               "-o", str(library), *map(str, sources)]
    if subprocess.run(command).returncode:
        sys.exit("portable/ does not compile")
    lib = ctypes.CDLL(str(library))
    for name in ("GteReadData", "GteReadControl"):
        getattr(lib, name).restype = ctypes.c_uint32
        getattr(lib, name).argtypes = [ctypes.c_int]
    for name in ("GteWriteData", "GteWriteControl"):
        getattr(lib, name).argtypes = [ctypes.c_int, ctypes.c_uint32]
    lib.GteCommand.argtypes = [ctypes.c_uint32]
    return lib


class Image:
    """The built binaries: their bytes at their load addresses, and their symbols."""

    def __init__(self, overlay=None):
        self.ram = bytearray(RAM_SIZE)
        self.symbols = {}
        for name in ["SLUS_006.64"] + ([overlay] if overlay else []):
            elf = Elf(ROOT / "build" / "out" / f"{name}.elf")
            for section in elf.sections:
                if section["flags"] & 2 and section["size"] and section["type"] != 8:
                    offset = section["addr"] & 0x1FFFFF
                    self.ram[offset:offset + section["size"]] = elf.contents(section)
            self.symbols.update(elf.values())

    @staticmethod
    def present():
        return (ROOT / "build" / "out" / "SLUS_006.64.elf").exists()


def is_address(value):
    return 0x80000000 <= value < 0x80000000 + RAM_SIZE or 0x1F800000 <= value < 0x1F800000 + SCRATCH_SIZE


class Mismatch(Exception):
    pass


# A global of a case: (kind, value). Its bytes in PlayStation memory are compared with the
# C variable, which lives outside the RAM image.
SIZES = {"u8": 1, "s16": 2, "s32": 4, "u32": 4, "ptr": 4, "ptr2": 8, "vector": 16}
_CTYPES = {"u8": ctypes.c_uint8, "s16": ctypes.c_int16, "s32": ctypes.c_int32, "u32": ctypes.c_uint32,
           "ptr": ctypes.c_void_p, "ptr2": ctypes.c_void_p * 2, "vector": ctypes.c_long * 4}


def _values(kind, value):
    """The words (or halfword, byte) of a global as PlayStation memory holds them."""
    return list(value) if kind in ("ptr2", "vector") else [value]


def _guest_bytes(kind, value):
    size = SIZES[kind] // len(_values(kind, value))
    return b"".join((v & ((1 << size * 8) - 1)).to_bytes(size, "little") for v in _values(kind, value))


class Case:
    """One input: memory, globals and GTE registers."""

    def __init__(self, image):
        self.image = image
        self.ram = bytearray(image.ram)
        self.scratch = bytearray(SCRATCH_SIZE)
        self.globals = {}  # name -> (kind, value); a "ptr" value is a guest address
        self.gte_data = [0] * 32
        self.gte_control = [0] * 32
        self.brk = ARENA
        self.ignore_scratch = []  # (start, end): temporaries of the assembly

    def alloc(self, data, align=4):
        self.brk = (self.brk + align - 1) & ~(align - 1)
        address = self.brk
        offset = address & 0x1FFFFF
        self.ram[offset:offset + len(data)] = data
        self.brk += len(data)
        if self.brk > STACK - STACK_DEPTH:
            raise ValueError("case data does not fit")
        return address


class Harness:
    def __init__(self):
        self.lib = build_library()
        self.host_ram = (ctypes.c_uint8 * RAM_SIZE)()
        self.host_scratch = (ctypes.c_uint8 * SCRATCH_SIZE)()
        self.ram_base = ctypes.addressof(self.host_ram)
        self.scratch_base = ctypes.addressof(self.host_scratch)
        ctypes.c_void_p.in_dll(self.lib, "g_TestRam").value = self.ram_base
        ctypes.c_void_p.in_dll(self.lib, "g_PortScratchpad").value = self.scratch_base
        self.executed = set()

    def host(self, guest):
        """The host address of a guest one; anything in the scratchpad's range is taken for it."""
        if 0x1F800000 <= guest < 0x1F800000 + SCRATCH_SIZE:
            return self.scratch_base + guest - 0x1F800000
        return self.ram_base + (guest & 0x1FFFFF)

    def _set_gte(self, case):
        for reg in range(32):
            if reg not in (15, 28, 29, 31):  # FIFO push, derived and read-only registers
                self.lib.GteWriteData(reg, case.gte_data[reg])
        for reg in range(32):
            self.lib.GteWriteControl(reg, case.gte_control[reg])

    def run(self, case, entry, c_name, args, c_args=None, result=None, hooks=None, compare_gte=()):
        """Runs both and raises Mismatch if they differ.

        entry: guest address or symbol. args: the routine's arguments, guest values.
        c_args: ctypes arguments for the C function (default: built from args, those that
        are addresses in the guest's RAM or scratchpad becoming host pointers). result: None, "ptr" or a
        mask for the returned value. compare_gte: ("data"|"control", register) pairs the
        routine leaves behind as results.
        """
        symbols = case.image.symbols
        entry = symbols[entry] if isinstance(entry, str) else entry
        for name, (kind, value) in case.globals.items():
            address = symbols[name] & 0x1FFFFF
            case.ram[address:address + SIZES[kind]] = _guest_bytes(kind, value)
            holder = _CTYPES[kind].in_dll(self.lib, name)
            if kind == "ptr":
                holder.value = self.host(value)
            elif kind == "ptr2":
                holder[:] = [self.host(v) for v in value]
            elif kind == "vector":
                holder[:] = value
            else:
                holder.value = value

        ctypes.memmove(self.host_ram, bytes(case.ram), RAM_SIZE)
        ctypes.memmove(self.host_scratch, bytes(case.scratch), SCRATCH_SIZE)

        self._set_gte(case)
        cpu = Cpu(bytearray(case.ram), bytearray(case.scratch), self.lib)
        cpu.gp = GP
        cpu.hooks = hooks or {}
        cpu.executed = self.executed
        mips_result = cpu.call(entry, args, STACK)
        mips_gte = [self._read_gte(which, reg) for which, reg in compare_gte]

        self._set_gte(case)
        function = getattr(self.lib, c_name)
        function.restype = ctypes.c_void_p if result == "ptr" else ctypes.c_uint32
        if c_args is None:
            c_args = [ctypes.c_void_p(self.host(a)) if is_address(a) else ctypes.c_int32(a) for a in args]
        c_result = function(*c_args)

        if result == "ptr":
            expected = self.host(mips_result) if mips_result else None
            if c_result != expected:
                raise Mismatch(f"result: retail {mips_result:#x}, C {c_result}")
        elif result is not None and (c_result ^ mips_result) & result:
            raise Mismatch(f"result: retail {mips_result:#x}, C {c_result:#x}")
        for (which, reg), expected in zip(compare_gte, mips_gte):
            if self._read_gte(which, reg) != expected:
                raise Mismatch(f"GTE {which} register {reg}: retail {expected:#x}, C {self._read_gte(which, reg):#x}")

        self._compare_globals(case, cpu)
        self._compare_memory(case, cpu)
        return cpu

    def _read_gte(self, which, reg):
        return self.lib.GteReadData(reg) if which == "data" else self.lib.GteReadControl(reg)

    def _compare_globals(self, case, cpu):
        for name, (kind, _) in case.globals.items():
            address = case.image.symbols[name]
            holder = _CTYPES[kind].in_dll(self.lib, name)
            values = list(holder) if kind in ("ptr2", "vector") else [holder.value]
            size = SIZES[kind] // len(values)
            for i, value in enumerate(values):
                retail = cpu.load(address + i * size, size)
                if kind in ("ptr", "ptr2"):
                    # the assembly may leave a pointer in KUSEG
                    retail = self.host(retail)
                else:
                    value &= (1 << size * 8) - 1
                if retail != (value or 0):
                    raise Mismatch(f"{name}: retail {retail:#x}, C {value or 0:#x}")

    def _compare_memory(self, case, cpu):
        c_ram = bytearray(self.host_ram)
        retail = cpu.ram
        # globals live outside RAM on the C side, and the retail stack is its own
        for name, (kind, _) in case.globals.items():
            offset = case.image.symbols[name] & 0x1FFFFF
            c_ram[offset:offset + SIZES[kind]] = retail[offset:offset + SIZES[kind]]
        low, high = (STACK - STACK_DEPTH) & 0x1FFFFF, (STACK + 0x40) & 0x1FFFFF
        c_ram[low:high] = retail[low:high]
        if c_ram != retail:
            first = next(i for i in range(RAM_SIZE) if c_ram[i] != retail[i])
            count = sum(a != b for a, b in zip(c_ram, retail))
            raise Mismatch(f"RAM differs in {count} bytes, first at {0x80000000 + first:#010x}: "
                           f"retail {retail[first:first + 8].hex()}, C {c_ram[first:first + 8].hex()}")
        c_scratch = bytearray(self.host_scratch)
        for start, end in case.ignore_scratch:
            c_scratch[start:end] = cpu.scratch[start:end]
        if c_scratch != cpu.scratch:
            first = next(i for i in range(SCRATCH_SIZE) if c_scratch[i] != cpu.scratch[i])
            raise Mismatch(f"scratchpad differs at {first:#x}")
