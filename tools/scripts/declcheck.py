#!/usr/bin/env python3
"""Do the sources agree on what every global and function is?

    tools/scripts/declcheck.py                 # summary, worklist in build/declcheck.tsv
    tools/scripts/declcheck.py -o FILE         # worklist elsewhere
    tools/scripts/declcheck.py --only CLASS    # also print that class's rows

The period compiler sees one unit at a time, so two units can give one object different types
and still link to a matching binary. A modern compiler on another target needs one program.
Every src/**/*.c is parsed with libclang (no Docker, no build) with the include paths of the
build and SKIP_ASM, and the declarations are joined per link: an overlay's own symbols are its
own program's, the main exe's (and those of an overlay it loads) are shared. Classes:

  global-type      one global, incompatible types (size of an [] array ignored)
  global-view      one global, same layout under different struct names
  func-proto       one function, incompatible prototypes (declarations or definition)
  func-noproto     a function declared `f()` somewhere while its definition takes parameters
  undeclared       a call with no declaration in scope (name per unit)
  extern-in-c      a global declared `extern` in a .c file; "only" in the detail if no header does
  error            an error a current compiler (clang, gnu17) raises, by diagnostic
  warning          incompatible pointer types and the like, which newer compilers reject

Columns: class, binary, name, detail, places. libclang is found through xcrun or the usual
LLVM directories; LIBCLANG overrides.
"""
import argparse
import collections
import concurrent.futures
import ctypes
import glob
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "scripts"))
from rename_sym import MAIN, Tree  # noqa: E402

ARGS = ["-target", "mipsel-linux-gnu", "-nostdinc", "-Iinclude", "-Iinclude/psyq",
        "-D_LANGUAGE_C", "-DSKIP_ASM", "-funsigned-char", "-ferror-limit=0"]
#: warnings that are about declarations or that newer compilers make errors
WARNINGS = {"-Wincompatible-pointer-types", "-Wincompatible-function-pointer-types",
            "-Wint-conversion", "-Wdeprecated-non-prototype", "-Wimplicit-int",
            "-Wreturn-type", "-Wpointer-sign", "-Wincompatible-library-redeclaration"}
ASM_DEF = re.compile(r"(?:INCLUDE_ASM|ASM_SOURCE)\([^)]*,\s*(\w+)\s*\)")

# libclang ----------------------------------------------------------------------------------


class CXString(ctypes.Structure):
    _fields_ = [("data", ctypes.c_void_p), ("flags", ctypes.c_uint)]


class Cursor(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_int), ("xdata", ctypes.c_int), ("data", ctypes.c_void_p * 3)]


class Type(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_int), ("data", ctypes.c_void_p * 2)]


class Loc(ctypes.Structure):
    _fields_ = [("ptr", ctypes.c_void_p * 2), ("int", ctypes.c_uint)]


VISITOR = ctypes.CFUNCTYPE(ctypes.c_int, Cursor, Cursor, ctypes.c_void_p)
STRUCT, UNION, ENUM, FIELD, FUNCTION, VAR, PARM = 2, 3, 5, 6, 8, 9, 10
COMPOUND = 202
POINTER, RECORD, ENUMT, NOPROTO, PROTO, ARRAY, VECTOR, INCOMPLETE, VARIABLE = (
    101, 105, 106, 110, 111, 112, 113, 114, 115)


def find_libclang():
    found = [os.environ.get("LIBCLANG")]
    try:
        clang = subprocess.run(["xcrun", "--find", "clang"], capture_output=True, text=True).stdout.strip()
        found.append(str(Path(clang).parents[1] / "lib" / "libclang.dylib"))
    except OSError:
        pass
    found += sorted(glob.glob("/usr/lib/llvm-*/lib/libclang*.so*"), reverse=True)
    found += sorted(glob.glob("/usr/lib/*/libclang-*.so*"), reverse=True)
    for path in found:
        if path and Path(path).is_file():
            return path
    sys.exit("declcheck: libclang not found; set LIBCLANG to it")


def load():
    lib = ctypes.CDLL(find_libclang())

    def f(name, result, *args):
        fn = getattr(lib, "clang_" + name)
        fn.restype, fn.argtypes = result, list(args)

    P, I, U, S = ctypes.c_void_p, ctypes.c_int, ctypes.c_uint, CXString
    f("getCString", ctypes.c_char_p, S)
    f("disposeString", None, S)
    f("createIndex", P, I, I)
    f("parseTranslationUnit", P, P, ctypes.c_char_p, ctypes.POINTER(ctypes.c_char_p), I, P, U, U)
    f("disposeTranslationUnit", None, P)
    f("getTranslationUnitCursor", Cursor, P)
    f("visitChildren", U, Cursor, VISITOR, P)
    f("getCursorSpelling", S, Cursor)
    f("getCursorType", Type, Cursor)
    f("getCanonicalType", Type, Type)
    f("getPointeeType", Type, Type)
    f("getArrayElementType", Type, Type)
    f("getArraySize", ctypes.c_longlong, Type)
    f("getResultType", Type, Type)
    f("getNumArgTypes", I, Type)
    f("getArgType", Type, Type, U)
    f("isFunctionTypeVariadic", U, Type)
    f("getTypeDeclaration", Cursor, Type)
    f("getCursorDefinition", Cursor, Cursor)
    f("isCursorDefinition", U, Cursor)
    f("Cursor_isNull", I, Cursor)
    f("Cursor_getStorageClass", I, Cursor)
    f("getCursorLinkage", I, Cursor)
    f("getTypeSpelling", S, Type)
    f("isConstQualifiedType", U, Type)
    f("isVolatileQualifiedType", U, Type)
    f("getFieldDeclBitWidth", I, Cursor)
    f("Type_getSizeOf", ctypes.c_longlong, Type)
    f("getCursorLocation", Loc, Cursor)
    f("getPresumedLocation", None, Loc, ctypes.POINTER(S), ctypes.POINTER(U), ctypes.POINTER(U))
    f("getNumDiagnostics", U, P)
    f("getDiagnostic", P, P, U)
    f("disposeDiagnostic", None, P)
    f("getDiagnosticSeverity", I, P)
    f("getDiagnosticSpelling", S, P)
    f("getDiagnosticOption", S, P, ctypes.POINTER(S))
    f("getDiagnosticLocation", Loc, P)
    return lib


LIB = None


def text(s):
    out = (LIB.clang_getCString(s) or b"").decode(errors="replace")
    LIB.clang_disposeString(s)
    return out


def children(cursor):
    found = []

    def visit(child, parent, data):
        # the Cursor handed to a callback is only a view; copy it
        found.append(Cursor.from_buffer_copy(child))
        return 1

    LIB.clang_visitChildren(cursor, VISITOR(visit), None)
    return found


def place(loc):
    name, line, col = CXString(), ctypes.c_uint(), ctypes.c_uint()
    LIB.clang_getPresumedLocation(loc, ctypes.byref(name), ctypes.byref(line), ctypes.byref(col))
    return os.path.normpath(text(name)), line.value


class Types:
    """A canonical type as a tree of tuples:
    ("b", name) ("p", sub) ("a", length or None, sub) ("r", tag, fields or None)
    ("f", result, parameters or None, variadic), each with a trailing qualifier string."""

    def __init__(self):
        self.records, self.active = {}, []

    def tree(self, t):
        t = LIB.clang_getCanonicalType(t)
        quals = ("c" if LIB.clang_isConstQualifiedType(t) else "") + \
                ("v" if LIB.clang_isVolatileQualifiedType(t) else "")
        k = t.kind
        if k == POINTER:
            return ("p", self.tree(LIB.clang_getPointeeType(t)), quals)
        if k in (ARRAY, INCOMPLETE, VARIABLE, VECTOR):
            n = LIB.clang_getArraySize(t) if k in (ARRAY, VECTOR) else None
            return ("a", n, self.tree(LIB.clang_getArrayElementType(t)), quals)
        if k in (PROTO, NOPROTO):
            params = None
            if k == PROTO:
                params = tuple(self.tree(LIB.clang_getArgType(t, i))[:-1] + ("",)
                               for i in range(LIB.clang_getNumArgTypes(t)))
            return ("f", self.tree(LIB.clang_getResultType(t)), params,
                    bool(params is not None and LIB.clang_isFunctionTypeVariadic(t)), quals)
        if k == RECORD:
            return self.record(t) + (quals,)
        if k == ENUMT:
            return ("b", "int", quals)
        spelling = text(LIB.clang_getTypeSpelling(t))
        spelling = re.sub(r"\b(const|volatile) ", "", spelling)
        return ("b", spelling, quals)

    def record(self, t):
        name = re.sub(r"\b(const|volatile) ", "", text(LIB.clang_getTypeSpelling(t)))
        name = re.sub(r" at [^)]*\)", ")", name)
        decl = LIB.clang_getCursorDefinition(LIB.clang_getTypeDeclaration(t))
        if LIB.clang_Cursor_isNull(decl) or name in self.active:
            return ("r", name, None)
        key = bytes(decl)
        if key not in self.records:
            self.active.append(name)
            fields = tuple(
                (LIB.clang_getFieldDeclBitWidth(c), self.tree(LIB.clang_getCursorType(c)))
                for c in children(decl) if c.kind == FIELD)
            self.active.pop()
            self.records[key] = ("r", name, (LIB.clang_getCursorType(decl).kind and fields))
        return self.records[key]


def parse(unit):
    """(declarations, diagnostics) of one unit. A declaration is
    (name, is function, type tree, spelling, file, line, defines, extern, static, size)."""
    global LIB
    LIB = LIB or load()
    argv = (ctypes.c_char_p * len(ARGS))(*[a.encode() for a in ARGS])
    index = LIB.clang_createIndex(0, 0)
    tu = LIB.clang_parseTranslationUnit(index, unit.encode(), argv, len(ARGS), None, 0, 0)
    if not tu:
        sys.exit("declcheck: could not parse %s" % unit)
    diagnostics = []
    for i in range(LIB.clang_getNumDiagnostics(tu)):
        d = LIB.clang_getDiagnostic(tu, i)
        severity = LIB.clang_getDiagnosticSeverity(d)
        option = text(LIB.clang_getDiagnosticOption(d, None))
        if severity >= 3 or (severity == 2 and option in WARNINGS):
            where, line = place(LIB.clang_getDiagnosticLocation(d))
            diagnostics.append(("error" if severity >= 3 else "warning", option,
                                text(LIB.clang_getDiagnosticSpelling(d)), where, line))
        LIB.clang_disposeDiagnostic(d)

    types, found = Types(), []

    def visit(cursor, parent, data):
        kind = cursor.kind
        if kind in (STRUCT, UNION, ENUM, PARM):
            return 1
        if kind not in (FUNCTION, VAR):
            return 2
        cursor = Cursor.from_buffer_copy(cursor)
        linkage = LIB.clang_getCursorLinkage(cursor)
        if linkage in (2, 4):
            t = LIB.clang_getCursorType(cursor)
            storage = LIB.clang_Cursor_getStorageClass(cursor)  # 2 extern, 3 static
            where, line = place(LIB.clang_getCursorLocation(cursor))
            defines = bool(LIB.clang_isCursorDefinition(cursor)) or (kind == VAR and storage != 2)
            found.append((text(LIB.clang_getCursorSpelling(cursor)), kind == FUNCTION, types.tree(t),
                          text(LIB.clang_getTypeSpelling(t)), where, line, defines, storage == 2,
                          linkage == 2, LIB.clang_Type_getSizeOf(t)))
        return 2

    LIB.clang_visitChildren(LIB.clang_getTranslationUnitCursor(tu), VISITOR(visit), None)
    LIB.clang_disposeTranslationUnit(tu)
    return found, diagnostics


# comparison --------------------------------------------------------------------------------


def promoted(t):
    return not (t[0] == "b" and t[1] in ("char", "signed char", "unsigned char", "short",
                                          "unsigned short", "float"))


def compatible(a, b, names=True):
    """Whether two type trees can declare one object. names=False ignores struct names."""
    if a[0] != b[0] or a[-1] != b[-1]:
        return False
    if a[0] == "b":
        return a[1] == b[1]
    if a[0] == "p":
        return compatible(a[1], b[1], names)
    if a[0] == "a":
        return (a[1] is None or b[1] is None or a[1] == b[1]) and compatible(a[2], b[2], names)
    if a[0] == "r":
        if names and a[1] != b[1] and "(" not in a[1] + b[1]:
            return False
        if a[2] is None or b[2] is None:
            return a[1] == b[1]
        return len(a[2]) == len(b[2]) and all(
            x[0] == y[0] and compatible(x[1], y[1], names) for x, y in zip(a[2], b[2]))
    if not compatible(a[1], b[1], names):
        return False
    if a[2] is None or b[2] is None:
        other = a[2] if b[2] is None else b[2]
        return other is None or (not a[3] and not b[3] and all(promoted(p) for p in other))
    return a[3] == b[3] and len(a[2]) == len(b[2]) and all(
        compatible(x, y, names) for x, y in zip(a[2], b[2]))


def disagreement(trees, names=True):
    return any(not compatible(a, b, names) for i, a in enumerate(trees) for b in trees[i + 1:])


def variants(decls):
    """"spelling (place, place +n)" for each distinct spelling."""
    by = collections.defaultdict(set)
    for d in decls:
        by[d[3] + ("" if d[1] or d[9] < 0 else " {%d}" % d[9])].add("%s:%d" % (d[4], d[5]))
    out = []
    for spelling, places in sorted(by.items(), key=lambda kv: -len(kv[1])):
        places = sorted(places)
        out.append((spelling, places[:3], len(places)))
    return (" | ".join(v[0] for v in out),
            " ".join("%s%s" % (",".join(v[1]), "+%d" % (v[2] - 3) if v[2] > 3 else "") for v in out))


def check():
    """[(class, binary, name, detail, places)]"""
    os.chdir(ROOT)
    tree = Tree()
    units = [(b, os.path.relpath(p, ROOT)) for b in tree.bins for p in tree.src[b] if p.suffix == ".c"]
    with concurrent.futures.ProcessPoolExecutor() as pool:
        parsed = list(pool.map(parse, [u for _, u in units], chunksize=2))

    defined = collections.defaultdict(set)
    for (b, unit), (decls, _) in zip(units, parsed):
        for d in decls:
            if d[6] and not d[8]:
                defined[d[0]].add(b)
        for name in ASM_DEF.findall(Path(unit).read_text(errors="replace")):
            defined[name].add(b)

    def owner(name, b):
        if name in tree.tables[MAIN] or MAIN in defined.get(name, ()):
            return MAIN
        at = defined.get(name, ())
        if b in at:
            return b
        hosts = [x for x in tree.loads[b] - {MAIN, b} if x in at or name in tree.tables[x]]
        if len(hosts) == 1:
            return hosts[0]
        if len(at) == 1 and (name in tree.entries[b] or not re.match(r"(func|D)_", name)):
            return next(iter(at))
        return b

    symbols = collections.defaultdict(set)  # (owner, name, is function) -> declarations
    externs = collections.defaultdict(set)  # (owner, name) -> .c externs
    headered = set()
    rows, diagnostics, undeclared = [], set(), set()
    for (b, unit), (decls, found) in zip(units, parsed):
        for d in decls:
            name, function = d[0], d[1]
            own = unit if d[8] else owner(name, b)
            symbols[own, name, function].add(d)
            if not function:
                if d[4].endswith(".h"):
                    headered.add((own, name))
                elif d[7]:
                    externs[own, name].add((d[4], d[5]))
        for severity, option, message, where, line in found:
            m = re.match(r"call to undeclared (?:library )?function '?(\w+)", message)
            if m:
                undeclared.add((b, m[1], where, line))
            diagnostics.add((severity, option or "-", message, where, line))

    for (own, name, function), decls in sorted(symbols.items()):
        if len(decls) < 2:
            continue
        trees = list({d[2] for d in decls})
        definitions = [d[2] for d in decls if d[6] and function]
        if function:
            prototyped = [t for t in trees if t[2] is not None]
            unprototyped = [t for t in trees if t[2] is None]
            # results are compared over all, parameters over the prototyped ones
            if disagreement([t[1] for t in trees]) or disagreement(prototyped):
                rows.append(("func-proto", own, name) + variants(decls))
            elif unprototyped and any(t[2] for t in prototyped):
                rows.append(("func-noproto", own, name) + variants(decls))
        elif disagreement(trees, names=False):
            rows.append(("global-type", own, name) + variants(decls))
        elif disagreement(trees):
            rows.append(("global-view", own, name) + variants(decls))
    for (own, name), places in sorted(externs.items()):
        rows.append(("extern-in-c", own, name, "header too" if (own, name) in headered else "only",
                     " ".join("%s:%d" % p for p in sorted(places))))
    once = collections.defaultdict(list)
    for b, name, where, line in sorted(undeclared):
        once[b, name, where].append(line)
    for (b, name, where), lines in sorted(once.items()):
        rows.append(("undeclared", b, name, "", "%s:%d" % (where, lines[0])))
    for severity, option, message, where, line in sorted(diagnostics):
        if "call to undeclared" not in message:
            parts = Path(where).parts
            b = parts[1] if parts[0] == "src" else "include"
            rows.append((severity, b, option, message, "%s:%d" % (where, line)))
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("-o", default=str(ROOT / "build" / "declcheck.tsv"), help="worklist")
    parser.add_argument("--only", help="print the rows of one class")
    args = parser.parse_args()
    out = Path(args.o).resolve()
    rows = check()
    out.parent.mkdir(exist_ok=True)
    out.write_text("".join("\t".join(r) + "\n" for r in [("class", "binary", "name", "detail", "places")] + rows))

    classes = ["global-type", "global-view", "func-proto", "func-noproto", "undeclared",
               "extern-in-c", "error", "warning"]
    total = collections.Counter(r[0] for r in rows)
    binaries = collections.defaultdict(collections.Counter)
    for r in rows:
        binaries[r[1]][r[0]] += 1
    short = ["gtype", "gview", "proto", "noproto", "undecl", "extern", "error", "warn"]
    print("%-20s" % "binary" + "".join("%8s" % s for s in short))
    for b in sorted(binaries):
        print("%-20s" % b + "".join("%8d" % binaries[b][c] for c in classes))
    print("%-20s" % "total" + "".join("%8d" % total[c] for c in classes))
    only = sum(1 for r in rows if r[0] == "extern-in-c" and r[3] == "only")
    print("globals extern'd only in .c files: %d" % only)
    options = collections.Counter((r[0], r[2]) for r in rows if r[0] in ("error", "warning"))
    for (severity, option), n in options.most_common():
        print("  %-8s %5d %s" % (severity, n, option))
    print("worklist: %s" % os.path.relpath(out, ROOT))
    if args.only:
        for r in rows:
            if r[0] == args.only:
                print("\t".join(r))


if __name__ == "__main__":
    main()
