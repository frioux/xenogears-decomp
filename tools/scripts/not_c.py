#!/usr/bin/env python3
"""List the functions of the retail binaries that are not C, in config/not_c.tsv.

    tools/scripts/not_c.py            # rewrite config/not_c.tsv from asm/
    tools/scripts/not_c.py --check    # fail if it is not current (part of `make check`)

The list depends only on the retail instructions and the splat configs, never on
what has been decompiled, so matching a function cannot change it. The planner
(tools/rounds/next_round.py) and the progress site (tools/progress/render.py)
both read it, and tools/scripts/lint_sources.py holds every ASM_SOURCE function
to it: assembly source is only for what this list can show is not C. Needs splat
output in asm/, i.e. any build.

Reasons:
  handwritten  an instruction, register choice or stack use no compiler here emits
  sdk          the same, in a Psy-Q library unit (<bin>/psyq/)
  padding      nothing but nops, under no name of its own
  data         a data table, or zeroed storage, that splat disassembled as a function

splat's "Handwritten function" comment is NOT evidence: it fires on any GTE
instruction, which C emits through the gte_* macros. When in doubt a function is
left off the list, so it stays in the decompilable denominator.
"""
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "config", "not_c.tsv")

INSN = re.compile(r"^\s+/\*\s*[0-9A-Fa-f]+\s+[0-9A-Fa-f]{8}\s+[0-9A-Fa-f]{8}\s*\*/\s*(\S+)[ \t]*(.*)")
COP2_COMMANDS = {"c2", "MVMVA", "RTPS", "RTPT", "NCLIP", "AVSZ3", "AVSZ4", "GPF", "GPL"}

# libgte routines that nothing in their instructions tells apart from C built out of the
# gte_* macros: what rules C out is that no macro of the original source emits the sequence.
LIBGTE = {
    "NormalClip": "mfc2 $24 with no nop, which no macro spells",
    "RotAverage4": "stack pointers preloaded into $t0-$t2 after RTPT",
    "RotAverageNclip4": "stack pointers preloaded into $t0-$t2 after RTPT",
    "RotTransPers3": "stack pointers preloaded into $t0-$t3 after RTPT",
    "RotTransPers4": "stack pointers preloaded into $t0-$t2 after RTPT",
    "ApplyMatrixLV": "sign-split of each component around two MVMVAs",
    "ApplyMatrixSV": "IR1-IR3 read back through $t0-$t2, empty jr delay slot",
    "ApplyRotMatrixLV": "sign-split of each component around two MVMVAs",
    "ApplyRotMatrix": "returns its third argument register, which it does not take",
    "ApplyMatrix": "empty jr delay slot after the return value move",
}


def signals(name, ops, lines=()):
    """The hand-written-assembly evidence in a function's list of (mnemonic, operands)."""
    out, bios, self_address = set(), False, False
    # cc1 never branches into a delay slot, so it never puts a label on one
    branch = False
    for line in lines:
        m = INSN.match(line)
        if m:
            branch = m.group(1)[:1] in ("b", "j") and m.group(1) != "break"
        elif branch and re.match(r"\s*\.L\w+:", line):
            out.add("delay-slot-label")
    # a switch scales its index before `jr`, or in a loop walks its table with a pointer
    scales = any(op == "sll" or op == "addiu" and "%lo(jtbl_" in args for op, args in ops)
    literal = set()  # registers holding a `li` constant, until written again or a branch
    for op, args in ops:
        args = re.sub(r"/\*.*?\*/", "", args).strip()
        regs = re.findall(r"\$(\w+)", args)
        if op in ("addi", "add", "sub"):  # cc1 only emits the non-trapping forms
            out.add(op)
        if op == "break" and re.match(r"0, (25[7-9]|26[0-3])$", args):  # dev-kit file server calls
            out.add("pcdrv-break")
        # cc1 shifts by an immediate, never through a register it just loaded a constant into
        if op in ("sllv", "srlv", "srav") and len(regs) == 3 and regs[2] in literal:
            out.add("constant-shift")
        if op[:1] in ("b", "j"):
            literal.clear()
        elif op == "addiu" and re.match(r"\$\w+, \$zero,", args):
            literal.add(regs[0])
        elif regs and op not in ("sb", "sh", "sw") and not op.endswith("c2"):
            literal.discard(regs[0])
        if op in ("mfc0", "mtc0", "rfe", "syscall"):  # cop0 and kernel traps
            out.add(op)
        if "k0" in regs or "k1" in regs:  # reserved for the kernel
            out.add("k0/k1")
        if "gp" in regs and "%gp_rel" not in args:  # $gp saved, set or read as a value
            out.add("gp")
        # $at belongs to the assembler; no macro expansion feeds it to these as a mask
        if op in ("and", "or") and len(regs) == 3 and regs[0] != "at" and "at" in regs[1:]:
            out.add("at-operand")
        if op in ("addu", "or") and len(regs) == 3 and regs[1:] == ["ra", "zero"]:
            out.add("move-from-ra")
        if op == "sw" and re.search(r",\s*-(0x)?[0-9A-Fa-f]+\(\$sp\)", args):  # below the stack pointer
            out.add("negative-sp")
        if re.match(r"\$t2, \$zero, 0x[ABC]0$", args):
            bios = True
        elif bios and op in ("jr", "jalr") and regs == ["t2"]:
            out.add("bios-call")
        # cc1 emits no tail calls: without a jump table only `jr $ra` comes from C
        elif op == "jr" and regs != ["ra"] and not scales:
            out.add("computed-jump")
        elif op == "j" and not args.startswith(".L"):
            out.add("tail-jump")
        # cc1 calls a function by name, even itself, never through its own address
        if "%%lo(%s)" % name in args:
            self_address = True
        elif self_address and op == "jalr":
            out.add("self-call")
    # cc1 multiplies signed operands with `mult`; `multu` with the high half never read is
    # libgte's hand-written 16-bit product
    mnemonics = {op for op, _ in ops}
    if "multu" in mnemonics and "mfhi" not in mnemonics:
        out.add("multu-lo-only")
    if saves_outside_frame(ops):
        out.add("save-outside-frame")
    if t0_scratch(ops):
        out.add("t0-scratch")
    if skips_registers(ops):
        out.add("register-order")
    out |= gte_t_registers(ops)
    if odd_ra_slot(ops):
        out.add("ra-slot")
    # cc1 ends every function in a jump
    if not any(op in ("jr", "j", "b") for op, _ in ops):
        out.add("no-return")
    return out


def skips_registers(ops):
    """A leaf that reaches the temporaries while two or more of $v0, $v1, $a1-$a3 are never
    used; cc1 takes those first. GTE functions are left out, as in t0_scratch."""
    regs = set()
    for op, args in ops:
        if op in ("jal", "jalr") or op.endswith("c2") or op in COP2_COMMANDS:
            return False
        regs.update(re.findall(r"\$(\w+)", re.sub(r"/\*.*?\*/", "", args)))
    return bool(regs & {"t%d" % i for i in range(8)}) and len({"v0", "v1", "a1", "a2", "a3"} - regs) >= 2


def gte_t_registers(ops):
    """What still tells in a GTE leaf, where a macro's assembly may name any register, so that
    t0_scratch and skips_registers leave them out: the compiler's own instructions working in
    $t registers it takes only after $v0 and $v1."""
    regs, gte = set(), False
    for op, args in ops:
        if op in ("jal", "jalr"):
            return set()
        gte = gte or op.endswith("c2") or op in COP2_COMMANDS
        regs.update(re.findall(r"\$(\w+)", re.sub(r"/\*.*?\*/", "", args)))
    if not gte:
        return set()
    out = set()
    # no GTE macro multiplies or divides, so these are a compiler's or a person's
    if (any(op in ("mult", "multu", "div", "divu") for op, _ in ops)
            and regs & {"t0", "t1", "t2"} and not regs & {"v0", "v1"}):
        out.add("t-register-arithmetic")
    # a `jr` delay slot takes only the compiler's own store, never one out of a macro, and the
    # compiler would have held that value in a register that is still free
    last = ops[-2:]
    if (len(last) == 2 and last[0][0] == "jr" and last[1][0] in ("sb", "sh", "sw")
            and re.match(r"\$t\d,", last[1][1]) and len({"v0", "v1", "a1", "a2", "a3"} - regs) >= 2):
        out.add("t-register-in-jr-slot")
    return out


def odd_ra_slot(ops):
    """$ra is the only register saved, at an offset that is not a multiple of 8: cc1 rounds
    both the outgoing arguments and the locals below it to 8."""
    saved = [m for op, args in ops if op == "sw"
             for m in [re.match(r"\$(s[0-7]|fp|ra), (0x[0-9A-Fa-f]+|\d+)\(\$sp\)", args)] if m]
    return len(saved) == 1 and saved[0].group(1) == "ra" and int(saved[0].group(2), 0) % 8 == 4


def saves_outside_frame(ops):
    """A callee-saved register saved at or above the frame size, i.e. in the caller's frame."""
    frame, written = None, set()
    for op, args in ops:
        regs = re.findall(r"\$(\w+)", args)
        m = re.match(r"\$sp, \$sp, -(0x[0-9A-Fa-f]+|\d+)", args)
        if op == "addiu" and m and frame is None:
            frame = int(m.group(1), 0)
        elif op == "sw":
            m = re.match(r"\$(s[0-7]|fp|ra), (0x[0-9A-Fa-f]+|\d+)\(\$sp\)", args)
            if m and frame is not None and m.group(1) not in written and int(m.group(2), 0) >= frame:
                return True
        elif regs:  # everywhere else the first register operand is the destination
            written.add(regs[0])
    return False


def t0_scratch(ops):
    """A leaf that uses $t0/$t1 but never $v0/$v1, which cc1 allocates first. GTE functions are
    left out: an inline asm macro may name any register."""
    regs = set()
    for op, args in ops:
        if op in ("jal", "jalr") or op.endswith("c2"):
            return False
        regs.update(re.findall(r"\$(\w+)", re.sub(r"/\*.*?\*/", "", args)))
    return bool(regs & {"t0", "t1"}) and not regs & {"v0", "v1"}


def blocks():
    """(unit, name, lines) for every function in the .s files splat wrote."""
    base = os.path.join(ROOT, "asm")
    for path in sorted(glob.glob(os.path.join(base, "**", "*.s"), recursive=True)):
        parts = os.path.relpath(path, base)[:-2].split(os.sep)
        if "data" in parts or parts[-1] == "header":
            continue
        for kind in ("matchings", "nonmatchings"):  # asm/<bin>/<kind>/<unit>/<Func>.s
            if kind in parts:
                parts.remove(kind)
                parts.pop()
                break
        unit = "/".join(parts)
        name = None
        for line in open(path, errors="replace"):
            label = line.split()
            # a D_ label after a function's .size is padding with no .size of its own
            if label[:1] == ["glabel"] and (name is None or name.startswith("D_")):
                if name:
                    yield unit, name, lines
                name, lines = label[1], [line]
            elif name:
                lines.append(line)
                if line.startswith(".size %s," % name):
                    yield unit, name, lines
                    name = None
        if name:
            yield unit, name, lines


def classify():
    funcs = {(unit, name): lines for unit, name, lines in blocks()}
    if not funcs:
        sys.exit("not_c: no splat output under asm/; build first")
    rows = []
    for (unit, name), lines in sorted(funcs.items()):
        ops = [(m.group(1), m.group(2)) for m in map(INSN.match, lines) if m]
        evidence = signals(name, ops, lines)
        if name in LIBGTE:
            evidence.add("no-macro")
        if ops and all(op == "nop" for op, _ in ops):
            # zero words under a name of their own are storage the code reads and writes
            named = not name.startswith(("D_", "func_"))
            reason, evidence = ("data", {"zero-words"}) if named else ("padding", {"nops"})
        elif ops and all(op == ".word" for op, _ in ops):  # splat found no instructions
            reason, evidence = "data", {"raw-words"}
        elif name.startswith(("g_", "D_")) and not os.path.exists(os.path.join(ROOT, "src", unit + ".c")):
            reason, evidence = "data", {"data-symbol"}
        elif evidence:
            reason = "sdk" if "/psyq/" in unit else "handwritten"
        else:
            continue
        rows.append((unit, name, reason, ",".join(sorted(evidence))))
    return rows


def load(path=OUT):
    """{(unit, func): reason} from the committed list."""
    with open(path) as fh:
        rows = [line.rstrip("\n").split("\t") for line in fh if not line.startswith("#")]
    return {(r[0], r[1]): r[2] for r in rows}


def main():
    text = "# unit\tfunction\treason\tevidence  (generated by tools/scripts/not_c.py; do not edit)\n"
    text += "".join("\t".join(r) + "\n" for r in classify())
    old = open(OUT).read() if os.path.exists(OUT) else ""
    if "--check" in sys.argv[1:]:
        if old != text:
            diff = set(old.splitlines()) ^ set(text.splitlines())
            sys.exit("not_c: config/not_c.tsv is stale (%d lines differ, e.g. %r); run tools/scripts/not_c.py"
                     % (len(diff), sorted(diff)[:2]))
        return
    with open(OUT, "w") as fh:
        fh.write(text)
    print("wrote %s: %d functions" % (os.path.relpath(OUT, ROOT), text.count("\n") - 1))


if __name__ == "__main__":
    main()
