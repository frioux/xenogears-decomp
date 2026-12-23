#!/usr/bin/env python3
"""Count the placeholder names still owed a real one, in reports/placeholders.tsv.

    tools/scripts/placeholders.py            # rewrite reports/placeholders.tsv from src/ and include/
    tools/scripts/placeholders.py --check    # fail if it is not current

Every count is of unique names (locals: of functions). Only live code counts, as in probes.py:
comments and parked bodies are skipped.

Kinds, per binary:
  func_matched  func_<addr> functions defined in its C
  func_stub     func_<addr> names that are only an INCLUDE_ASM stub or a park
  func_ref      func_<addr> names the live code only declares or calls, defined nowhere in the
                binary's C or assembly source (per binary, and per include/ directory for those a
                header declares); the detail column lists them
  data          D_<addr> globals its sources name, above the main exe (its own code, data, bss or
                heap; an address in a library overlay it loads counts under the library), that some
                code reads: a name is owed
  data_written  such globals that are only ever written, by pure stores
  data_unused   such globals that no C refers to beyond declaring them
  main_data     the same three for D_<addr> globals in the main exe's range, each counted once
  main_data_written, main_data_unused
                under slus_006.64 and classed by the accesses of all binaries; the detail column
                says how many of them each binary names
  locals        matched functions with a decompiler-default name among their parameters and
                locals: temp_v0, var_s0, phi_x, new_var, sp10, arg0, a0-a3, v0, v1 (but v<n> beside
                u<n> is a texture coordinate, not a register)
and per directory of declarations (include/<dir>, and src/<bin> for types private to a .c):
  unk_fields    struct and union members called unk<offset> or field_<offset> that some code
                reads: a name is owed
  unk_written   such members that are accessed, but only ever by pure stores: nothing shows
                what they are for
  unk_unused    such members that nothing accesses: unexplored bytes, not names that can be
                given from the C as it stands
  unk_types     types with Unk and a number in their name

Which declaration a member access reaches is decided by clang (required, on PATH; only its syntax
checker runs): every src/**/*.c is parsed with -DNON_MATCHING, so parked bodies count as
access, and a member is accessed when its own declaration is marked referenced in clang's
AST, a D_ global when an expression names it. A pure store is the member or global, or an element or submember of it, as the left operand of a
plain `=`; any other use (compound assignment, ++, &, a decayed array passed on, `*p->unk0 = x`)
is a read, as is a member access clang marks without a member expression. Offsets are not compared, so a member counts as unaccessed although the same bytes are
reached through another view of the object, pointer arithmetic, a whole-struct copy, an
initialiser or asm still behind INCLUDE_ASM. A statement clang rejects can lose its accesses.
"""
import argparse
import collections
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "scripts"))
import park  # noqa: E402
import probes  # noqa: E402
from rename_sym import MAIN, Tree  # noqa: E402

OUT = ROOT / "reports" / "placeholders.tsv"
KINDS = ["func_matched", "func_stub", "func_ref", "data", "data_written", "data_unused",
         "main_data", "main_data_written", "main_data_unused",
         "locals", "unk_fields", "unk_written", "unk_unused", "unk_types"]

FUNCTION = re.compile(r"(?m)^(?:[A-Za-z_][\w \t*]*?)?\b(func_[0-9A-F]{8})" + park.PARAMS)
SOURCE = re.compile(r"ASM_SOURCE\([^)]*,\s*(func_[0-9A-F]{8})\s*\)")
REFERENCE = re.compile(r"\bfunc_[0-9A-F]{8}\b")
STUB = re.compile(r"INCLUDE_ASM\([^)]*,\s*(func_[0-9A-F]{8})\s*\)")
DATA = re.compile(r"\bD_([0-9A-F]{8})\b")
LOCAL = re.compile(r"(?:temp|var|phi)_\w+|new_var\d*|(?:unk)?sp[0-9A-F]{2,}|arg\d+|a[0-3]|v[01]")
FIELD = re.compile(r"(?:unk|field_)(?:0x)?[0-9A-Fa-f]+(?:_\w+)?")
# the parameter declarations of a K&R definition, which probes.functions does not step over
KNR = re.compile(r"\)(?:\s*[A-Za-z_][^;{}=()]*;)+\s*\{")
UNK_TYPE = re.compile(r"(?:\}\s*|\b(?:struct|union|enum)\s+|\btypedef\s[^;{}]*?)\b(\w*Unk\w*\d\w*)\b")


def fields(toks):
    """The placeholder names among the members declared in the structs and unions of `toks`."""
    found, braces = [], []
    for i, t in enumerate(toks):
        if t == "{":
            # `struct {` or `struct Name {`, or a brace nested in one of those
            braces.append(bool({"struct", "union"} & set(toks[max(i - 2, 0):i])))
        elif t == "}" and braces:
            braces.pop()
        elif any(braces) and FIELD.fullmatch(t) and toks[i - 1] not in (".", "->") \
                and toks[i + 1:i + 2] and toks[i + 1] in ("[", ";", ",", ":", ")"):
            found.append((i, t))
    return found


# a location in clang's AST dump: a file or "line" only when it differs from the last one printed
LOCATION = re.compile(r"(?<=[<, ])(line|col|[^\s<>,:]+\.[ch]):(\d+)")
FIELD_DECL = re.compile(r"-FieldDecl (0x\w+) .*?> \S+ (?:implicit )?referenced (\w+) ")
# a member access, ending in the address of the FieldDecl it names
MEMBER = re.compile(r"-MemberExpr .* (?:\.|->)\w+ (0x\w+)$")


# a use of a D_ global
GLOBAL = re.compile(r"-DeclRefExpr .* Var 0x\w+ '(D_[0-9A-F]{8})' ")


def pure_store(rows):
    """Whether the last of `rows`, its ancestors before it, is only the target of a plain `=`."""
    for child, parent in zip(rows[:0:-1], rows[-2::-1]):
        first = "|-" in child[:child.find("-") + 1]  # of two or more children
        node = parent.lstrip("|`- ")
        if node.startswith(("MemberExpr ", "ParenExpr ")) or node.endswith("<ArrayToPointerDecay>"):
            continue
        if node.startswith("ArraySubscriptExpr ") and first:
            continue
        return node.startswith("BinaryOperator ") and node.endswith(" '='") and first
    return False


def unit_accesses(path):
    """For the translation unit `path`: the (file, line, name) sets of the members it accesses,
    reads and stores to, then the names of the D_ globals it reads and stores to."""
    dump = subprocess.run(
        ["clang", "-target", "mipsel-linux-gnu", "-fsyntax-only", "-w", "-nostdinc", "-ferror-limit=0",
         "-fno-color-diagnostics", "-Iinclude", "-Iinclude/psyq", "-D_LANGUAGE_C", "-DNON_MATCHING",
         "-Xclang", "-ast-dump", os.path.relpath(path, ROOT)],
        cwd=ROOT, capture_output=True, text=True, errors="replace").stdout
    if "TranslationUnitDecl" not in dump:
        sys.exit("placeholders: clang could not parse %s" % path)
    referenced, read, stored = set(), set(), set()
    data_read, data_stored = set(), set()
    declared, stack, where, line = {}, [], "", 0
    for row in dump.splitlines():
        for at, number in LOCATION.findall(row.split("'", 1)[0]):
            if at == "line":
                line = int(number)
            elif at != "col":
                where, line = os.path.normpath(at), int(number)
        # the dump is a tree, indented two columns a level
        del stack[(len(row) - len(row.lstrip("|`- "))) // 2:]
        stack.append(row)
        m = FIELD_DECL.search(row)
        if m:
            key = declared[m.group(1)] = (where, line, m.group(2))
            referenced.add(key)
        m = MEMBER.search(row)
        if m and m.group(1) in declared:
            (stored if pure_store(stack) else read).add(declared[m.group(1)])
        m = GLOBAL.search(row)
        if m:
            (data_stored if pure_store(stack) else data_read).add(m.group(1)[2:])
    return referenced, read, stored, data_read, data_stored


def accesses(paths):
    """(members that are read, members that are only written), each {(file, line, name)}, and
    {path: (D_ addresses it reads, D_ addresses it stores to)}."""
    if not shutil.which("clang"):
        sys.exit("placeholders: clang is needed to tell which members and globals are accessed")
    referenced, read, stored, data = set(), set(), set(), {}
    with concurrent.futures.ProcessPoolExecutor() as pool:
        for path, unit in zip(paths, pool.map(unit_accesses, paths)):
            referenced |= unit[0]
            read |= unit[1]
            stored |= unit[2]
            data[path] = unit[3:]
    written = stored - read
    return referenced - written, written, data


def declared_fields(raw):
    """[(line, name)] of the placeholder members declared in the live code of a file."""
    # blank what probes.clean drops, keeping every newline so that lines still match clang's
    blank = lambda m: re.sub(r"[^\n]", " ", m.group(0))
    text = probes.LEXEME.sub(blank, raw)
    text = re.sub(r"(?ms)^[ \t]*#[ \t]*ifndef NON_MATCHING\b.*?^[ \t]*#[ \t]*endif\b", blank, text)
    text = re.sub(r"(?m)^[ \t]*#(?:.*\\\n)*.*$", blank, text)
    matches = list(probes.TOKEN.finditer(text))
    return [(text.count("\n", 0, matches[i].start()) + 1, name)
            for i, name in fields([m.group(0) for m in matches])]


def has_default_local(params, body):
    toks = params + [";"] + body
    names = {t for i, t in enumerate(toks) if toks[i - 1] not in (".", "->")}
    # v0 beside u0 is half of a (u, v) pair, not the register
    return any(LOCAL.fullmatch(t) and not (t[0] == "v" and "u" + t[1:] in names) for t in names)


def scan():
    """[(binary or directory, kind, count, detail)], sorted."""
    tree = Tree()
    counts, data, main_data = {}, collections.defaultdict(set), collections.defaultdict(set)
    unk_fields, unk_written, unk_unused = collections.Counter(), collections.Counter(), collections.Counter()
    unk_types = collections.defaultdict(set)
    read, written, accessed = accesses(sorted({p for b in tree.bins for p in tree.src[b] if p.suffix == ".c"}))
    # keyed like the names: an address above the main exe means something else in each overlay
    data_read, data_stored = set(), set()
    owner = lambda b, address: MAIN if int(address, 16) < tree.base else tree.library(b, int(address, 16)) or b
    for b in tree.bins:
        for path in tree.src[b]:
            reads, stores = accessed.get(path, ((), ()))
            data_read.update((owner(b, a), a) for a in reads)
            data_stored.update((owner(b, a), a) for a in stores)

    def data_class(key):
        return "" if key in data_read else "_written" if key in data_stored else "_unused"

    references = {}
    for b in tree.bins:
        matched, stubs, named = set(), set(), set()
        counts[b, "locals"] = 0
        for path in tree.src[b]:
            raw = path.read_text(errors="replace")
            text = probes.clean(raw)
            matched |= set(FUNCTION.findall(text))
            matched |= set(SOURCE.findall(text))
            stubs |= set(STUB.findall(raw))
            named |= set(REFERENCE.findall(text))
            for address in DATA.findall(text):
                where = owner(b, address)
                (main_data[b] if where == MAIN else data[where]).add(address)
            if path.suffix == ".c":
                counts[b, "locals"] += sum(has_default_local(params, body)
                                           for _, params, body in probes.functions(KNR.sub(") {", raw))[0])
        counts[b, "func_matched"] = len(matched)
        counts[b, "func_stub"] = len(stubs - matched)
        references[b] = named - matched - stubs

    declarations = [(os.path.relpath(p.parent, ROOT), p) for p in tree.headers]
    declarations += [("src/" + b, p) for b in tree.bins for p in tree.src[b]]
    for where, path in declarations:
        raw = path.read_text(errors="replace")
        rel = os.path.relpath(path, ROOT)
        for line, name in declared_fields(raw):
            key = (rel, line, name)
            (unk_fields if key in read else unk_written if key in written else unk_unused)[where] += 1
        text = probes.clean(raw)
        unk_types[where] |= set(UNK_TYPE.findall(text))
        if path.suffix == ".h":
            references.setdefault(where, set()).update(REFERENCE.findall(text))

    for b in tree.bins:
        for address in data[b]:
            kind = "data" + data_class((b, address))
            counts[b, kind] = counts.get((b, kind), 0) + 1
    rows = [(where, kind, n, "") for (where, kind), n in counts.items()]
    rows += [(where, "func_ref", len(names), " ".join(sorted(names))) for where, names in references.items()]
    for suffix in ("", "_written", "_unused"):
        used = {b: {a for a in main_data[b] if data_class((MAIN, a)) == suffix} for b in sorted(main_data)}
        rows.append((MAIN, "main_data" + suffix, len(set().union(*used.values())),
                     ", ".join("%s %d" % (b, len(used[b])) for b in used if used[b])))
    rows += [(where, "unk_fields", n, "") for where, n in unk_fields.items()]
    rows += [(where, "unk_written", n, "") for where, n in unk_written.items()]
    rows += [(where, "unk_unused", n, "") for where, n in unk_unused.items()]
    rows += [(where, "unk_types", len(names), " ".join(sorted(names))) for where, names in unk_types.items()]
    return sorted((r for r in rows if r[2]), key=lambda r: (r[0], KINDS.index(r[1])))


def summary(rows):
    total = collections.Counter()
    for _, kind, n, _ in rows:
        total[kind] += int(n)
    return ("names: func_ %d matched + %d stub + %d referenced, D_ %d read (+%d only written, +%d never referenced), %d unk fields read (+%d only written, +%d never accessed), "
            "%d Unk types, "
            "%d functions with default locals" % (
                total["func_matched"], total["func_stub"], total["func_ref"],
                total["data"] + total["main_data"], total["data_written"] + total["main_data_written"],
                total["data_unused"] + total["main_data_unused"],
                total["unk_fields"], total["unk_written"], total["unk_unused"], total["unk_types"], total["locals"]))


def load():
    """The committed rows."""
    if not OUT.is_file():
        return []
    return [line.split("\t") for line in OUT.read_text().splitlines() if not line.startswith("#")]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="fail if reports/placeholders.tsv is not current")
    args = ap.parse_args()
    rows = scan()
    text = "# where\tkind\tcount\tdetail  (generated by tools/scripts/placeholders.py; do not edit)\n"
    text += "".join("%s\t%s\t%d\t%s\n" % row for row in rows)
    if args.check:
        if not OUT.exists() or OUT.read_text() != text:
            sys.exit("placeholders: reports/placeholders.tsv is stale; run tools/scripts/placeholders.py")
    else:
        OUT.parent.mkdir(exist_ok=True)
        OUT.write_text(text)
    print(summary(rows))


if __name__ == "__main__":
    main()
