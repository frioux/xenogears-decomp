"""An interpreter for the MIPS I instructions the game's hand-written routines use.

GTE instructions go to the software GTE (the library built from portable/), which
gte_redux.py compares with PCSX-Redux's. The R3000's branch delay slot is modelled; its
load delay slot is not, and an instruction that would see one (it uses the register the
previous instruction is still loading) raises, so that no result depends on it silently.
"""


class Fault(Exception):
    pass


def s32(value):
    return value - 0x100000000 if value & 0x80000000 else value


def s16(value):
    return value - 0x10000 if value & 0x8000 else value


class Cpu:
    def __init__(self, ram, scratch, gte):
        self.ram = ram          # bytearray, 2 MB
        self.scratch = scratch  # bytearray, 1 KB
        self.gte = gte
        self.hooks = {}         # address -> function(cpu), run in place of a call
        self.executed = set()

    def _span(self, address, size):
        if address % size:
            raise Fault(f"unaligned {size}-byte access at {address:#010x}")
        if 0x1F800000 <= address < 0x1F800400:
            return self.scratch, address - 0x1F800000
        if address & 0x1FFFFFFF < 0x200000 and address >> 29 in (0, 4, 5):
            return self.ram, address & 0x1FFFFF
        raise Fault(f"access outside RAM at {address:#010x}")

    def load(self, address, size):
        memory, offset = self._span(address, size)
        return int.from_bytes(memory[offset:offset + size], "little")

    def store(self, address, size, value):
        memory, offset = self._span(address, size)
        memory[offset:offset + size] = (value & ((1 << size * 8) - 1)).to_bytes(size, "little")

    def call(self, entry, args, sp, limit=3_000_000):
        """Runs the function at entry with up to four register arguments, then stack ones."""
        sentinel = 0x0BADC0DC
        r = self.r = [0] * 32
        # distinct rubbish, so that a use of an unset register shows
        for i in range(1, 32):
            r[i] = 0x5A000000 + i * 0x10101
        for i, value in enumerate(args[:4]):
            r[4 + i] = value & 0xFFFFFFFF
        for i, value in enumerate(args[4:]):
            self.store(sp + 16 + i * 4, 4, value)
        r[29], r[31], r[28] = sp, sentinel, self.gp
        self.hi = self.lo = 0
        saved = r[16:24] + [r[28], r[29], r[30]]
        pc, npc = entry, entry + 4
        loading = 0
        while pc != sentinel:
            limit -= 1
            if limit < 0:
                raise Fault(f"no return after too many instructions, pc {pc:#010x}")
            if pc in self.hooks:
                self.hooks[pc](self)
                pc, npc, loading = r[31], r[31] + 4, 0
                continue
            self.executed.add(pc)
            offset = pc & 0x1FFFFF
            word = int.from_bytes(self.ram[offset:offset + 4], "little")
            next_pc = npc + 4
            target, loading = self.step(word, pc, loading)
            if target is not None:
                next_pc = target
            r[0] = 0
            pc, npc = npc, next_pc
        if r[16:24] + [r[28], r[29], r[30]] != saved:
            raise Fault("callee-saved register not restored")
        return r[2]

    def step(self, word, pc, loading):
        """Executes one instruction; returns (branch target or None, register being loaded)."""
        r = self.r
        op = word >> 26
        rs, rt, rd = word >> 21 & 31, word >> 16 & 31, word >> 11 & 31
        imm = word & 0xFFFF
        simm = s16(imm)
        branch = pc + 4 + simm * 4

        def use(*regs):
            if loading and loading in regs:
                raise Fault(f"load delay hazard on ${loading} at {pc:#010x}")

        if op == 0:
            fn = word & 0x3F
            sh = word >> 6 & 31
            if fn in (0, 2, 3):
                use(rt)
                r[rd] = (r[rt] << sh if fn == 0 else r[rt] >> sh if fn == 2 else s32(r[rt]) >> sh) & 0xFFFFFFFF
                return None, 0
            if fn == 8:
                use(rs)
                return r[rs], 0
            if fn == 9:
                use(rs)
                target = r[rs]
                r[rd] = pc + 8
                return target, 0
            if fn == 0x10:
                r[rd] = self.hi
                return None, 0
            if fn == 0x12:
                r[rd] = self.lo
                return None, 0
            use(rs, rt)
            a, b = r[rs], r[rt]
            if fn == 4:
                r[rd] = b << (a & 31) & 0xFFFFFFFF
            elif fn == 6:
                r[rd] = b >> (a & 31)
            elif fn == 7:
                r[rd] = s32(b) >> (a & 31) & 0xFFFFFFFF
            elif fn in (0x18, 0x19):
                product = (s32(a) * s32(b) if fn == 0x18 else a * b) & 0xFFFFFFFFFFFFFFFF
                self.hi, self.lo = product >> 32, product & 0xFFFFFFFF
            elif fn in (0x1A, 0x1B):
                x, y = (s32(a), s32(b)) if fn == 0x1A else (a, b)
                if y == 0:
                    raise Fault(f"division by zero at {pc:#010x}")
                q = abs(x) // abs(y) * (1 if (x < 0) == (y < 0) else -1)
                self.lo, self.hi = q & 0xFFFFFFFF, (x - q * y) & 0xFFFFFFFF
            elif fn in (0x20, 0x22):
                value = s32(a) + s32(b) if fn == 0x20 else s32(a) - s32(b)
                if not -0x80000000 <= value < 0x80000000:
                    raise Fault(f"arithmetic overflow trap at {pc:#010x}")
                r[rd] = value & 0xFFFFFFFF
            elif fn == 0x21:
                r[rd] = (a + b) & 0xFFFFFFFF
            elif fn == 0x23:
                r[rd] = (a - b) & 0xFFFFFFFF
            elif fn == 0x24:
                r[rd] = a & b
            elif fn == 0x25:
                r[rd] = a | b
            elif fn == 0x26:
                r[rd] = a ^ b
            elif fn == 0x27:
                r[rd] = ~(a | b) & 0xFFFFFFFF
            elif fn == 0x2A:
                r[rd] = int(s32(a) < s32(b))
            elif fn == 0x2B:
                r[rd] = int(a < b)
            else:
                raise Fault(f"unknown instruction {word:#010x} at {pc:#010x}")
            return None, 0
        if op == 1:
            use(rs)
            negative = bool(r[rs] & 0x80000000)
            if rt == 0:
                return (branch if negative else None), 0
            if rt == 1:
                return (None if negative else branch), 0
        elif op in (2, 3):
            if op == 3:
                r[31] = pc + 8
            return (pc & 0xF0000000) | (word & 0x3FFFFFF) << 2, 0
        elif op in (4, 5):
            use(rs, rt)
            return (branch if (r[rs] == r[rt]) == (op == 4) else None), 0
        elif op in (6, 7):
            use(rs)
            return (branch if (s32(r[rs]) <= 0) == (op == 6) else None), 0
        elif op < 16:
            use(rs)
            a = r[rs]
            if op in (8, 9):
                value = s32(a) + simm
                if op == 8 and not -0x80000000 <= value < 0x80000000:
                    raise Fault(f"arithmetic overflow trap at {pc:#010x}")
                r[rt] = value & 0xFFFFFFFF
            elif op == 10:
                r[rt] = int(s32(a) < simm)
            elif op == 11:
                r[rt] = int(a < (simm & 0xFFFFFFFF))
            elif op == 12:
                r[rt] = a & imm
            elif op == 13:
                r[rt] = a | imm
            elif op == 14:
                r[rt] = a ^ imm
            else:
                r[rt] = imm << 16
            return None, 0
        elif op == 18:
            if word & 0x02000000:
                self.gte.GteCommand(word & 0x1FFFFFF)
                return None, 0
            if rs == 0:
                r[rt] = self.gte.GteReadData(rd)
                return None, rt
            if rs == 2:
                r[rt] = self.gte.GteReadControl(rd)
                return None, rt
            use(rt)
            if rs == 4:
                self.gte.GteWriteData(rd, r[rt])
                return None, 0
            if rs == 6:
                self.gte.GteWriteControl(rd, r[rt])
                return None, 0
        else:
            use(rs)
            address = (r[rs] + simm) & 0xFFFFFFFF
            if op in (32, 33, 35, 36, 37):
                size = {32: 1, 33: 2, 35: 4, 36: 1, 37: 2}[op]
                value = self.load(address, size)
                if op in (32, 33) and value >> (size * 8 - 1):
                    value |= 0xFFFFFFFF << size * 8 & 0xFFFFFFFF
                r[rt] = value
                return None, rt
            if op in (40, 41, 43):
                use(rt)
                self.store(address, {40: 1, 41: 2, 43: 4}[op], r[rt])
                return None, 0
            if op == 50:
                self.gte.GteWriteData(rt, self.load(address, 4))
                return None, 0
            if op == 58:
                self.store(address, 4, self.gte.GteReadData(rt))
                return None, 0
        raise Fault(f"unknown instruction {word:#010x} at {pc:#010x}")
