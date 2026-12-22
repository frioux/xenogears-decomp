#!/usr/bin/env python3
"""List the live functions that hold a compiler-steering probe, in reports/probes.tsv.

    tools/scripts/probes.py            # rewrite reports/probes.tsv from src/ and include/
    tools/scripts/probes.py --check    # fail if it is not current

Only live code counts: comments and parked bodies (`#ifndef NON_MATCHING` ...
`#else`) are skipped. Macros defined in a .c file are expanded where they are
used; macros from include/ are not looked at, and include/ is read only for its volatile
declarations. The planner
(tools/rounds/next_round.py) offers the listed functions as its `probe` class.

Kinds (AGENTS.md section 6); only what can be told mechanically, so a dead store
or a dead conditional assignment is not found:
  empty-do-while        do { } while (0); with nothing, or only comments, inside
  nested-do-while       a do-while(0) whose whole body is another one (one per chain)
  single-stmt-do-while  do { one statement; } while (0) with no break or continue, written
                        outside a macro
  bare-do-while-block   do { two or more statements } while (0) written outside a macro: a
                        scheduling barrier unless it is shown to be a macro of the original
  param-copy            a local of a pointer parameter's own type, initialised from it (where
                        declared, or by the first statement), the parameter not used otherwise
  identical-arms        if (c) S; else S; also without the else when S leaves and follows again
  volatile-cast         *(volatile T*)x or *(T *volatile *)x, except a hardware register address
  double-negate         -(-x), - -x, and subtraction of a negation such as p - (-(i * 4))
  volatile-decl-read    a variable declared volatile, read as a statement: x; or (void)x;
  volatile-decl         a volatile RAM symbol declared in a .c file (not a pointer to volatile);
                        outside a function the row's function is "-", which the planner skips.
                        Also one declared in a header, unless a comment on the same or previous
                        line names the interrupt or callback that shares it: then volatile is
                        the variable's true type
  reconstructed-register  register T x __asm__("$N"); a marked reconstruction (section 6;
                        lint_sources.py requires the `// RECONSTRUCTED:` comment): the count
                        is of declarations
"""
import argparse
import collections
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "scripts"))
import park  # noqa: E402

OUT = os.path.join(ROOT, "reports", "probes.tsv")

LEXEME = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", re.S)
DEFINE = re.compile(r"^[ \t]*#[ \t]*define[ \t]+(\w+)(\([^)]*\))?(.*)$", re.M)
DIRECTIVE = re.compile(r"^[ \t]*#.*$", re.M)
TOKEN = re.compile(r"[A-Za-z_]\w*|0[xX][0-9A-Fa-f]+\w*|\d[\w.]*|\"\w*\"|<<=|>>=|->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\|"
                   r"|[-+*/%&|^]=|\S")
OPEN, CLOSE = {"(", "[", "{"}, {")", "]", "}"}
FROM_MACRO = "\x01"  # suffixed to the `do` of an expanded macro
# what a comment says when it explains who else writes a volatile variable
SHARER = re.compile(r"interrupt|callback|handler|\bIRQ|vblank", re.I)


def clean(text):
    """The default build's code with comments and backslash-newlines gone."""
    text = park.strip_parks(text).replace("\\\n", " ")
    # a literal becomes one word-like token, still distinct from other literals
    return LEXEME.sub(lambda m: " " if m.group(0)[0] == "/" else '"%s"' % m.group(0).encode().hex(), text)


def match(toks, i):
    """Index of the bracket that closes toks[i]."""
    depth = 0
    for j in range(i, len(toks)):
        depth += (toks[j] in OPEN) - (toks[j] in CLOSE)
        if depth == 0:
            return j
    return len(toks) - 1


def end_of_statement(toks, i):
    """Index just past the statement that starts at toks[i]."""
    if i >= len(toks):
        return i
    head = toks[i].rstrip(FROM_MACRO)
    if head == "{":
        return match(toks, i) + 1
    if head in ("if", "for", "while", "switch"):
        j = end_of_statement(toks, match(toks, i + 1) + 1)
        if head == "if" and toks[j:j + 1] == ["else"]:
            return end_of_statement(toks, j + 1)
        return j
    if head == "do":
        j = end_of_statement(toks, i + 1)  # at `while`
        return match(toks, j + 1) + 2
    depth = 0
    while i < len(toks):
        depth += (toks[i] in OPEN) - (toks[i] in CLOSE)
        if depth <= 0 and toks[i] == ";":
            break
        i += 1
    return i + 1


def unbraced(toks):
    while toks[:1] == ["{"] and match(toks, 0) == len(toks) - 1:
        toks = toks[1:-1]
    return toks


def do_while_zero(toks, i):
    """(body tokens, index past `while (0)`) if a do-while(0) block starts at toks[i]."""
    if toks[i].rstrip(FROM_MACRO) != "do" or toks[i + 1:i + 2] != ["{"]:
        return None
    j = match(toks, i + 1)
    if toks[j + 1:j + 5] != ["while", "(", "0", ")"]:
        return None
    return toks[i + 2:j], j + 5


def only_do_while(body):
    """The inner body if `body` is nothing but one do-while(0), else None."""
    while body and body[0] == "{" and match(body, 0) == len(body) - 1:
        body = body[1:-1]
    if not body:
        return None
    inner = do_while_zero(body, 0)
    if inner and all(t == ";" for t in body[inner[1]:]):
        return inner[0]
    return None


def is_single_statement(body):
    words = {t.rstrip(FROM_MACRO) for t in body}
    return end_of_statement(body, 0) == len(body) and not words & {"break", "continue"}


def statements(toks):
    """A statement list cut into its statements."""
    out, i = [], 0
    while i < len(toks):
        end = end_of_statement(toks, i)
        out.append(toks[i:end])
        i = end
    return out


def split_commas(toks):
    """`toks` cut at the commas that no bracket encloses."""
    out, depth = [[]], 0
    for t in toks:
        depth += (t in OPEN) - (t in CLOSE)
        if t == "," and depth == 0:
            out.append([])
        else:
            out[-1].append(t)
    return out


def declarators(statement):
    """[(name, type, initialiser)] if `statement` declares plain variables or pointers,
    `T *a = x, b;`, else []."""
    parts = split_commas(statement[:-1])
    base, out = None, []
    for part in parts:
        eq = part.index("=") if "=" in part else len(part)
        left = part[:eq]
        if not left or not all(t == "*" or re.match(r"[A-Za-z_]\w*$", t) for t in left):
            return []
        if base is None:
            if len(left) < 2 or left[0] in ("return", "goto", "else"):
                return []
            stars = left.index("*") if "*" in left else len(left) - 1
            base, left = left[:stars], left[stars:]
        out.append((left[-1], base + left[:-1], part[eq + 1:]))
    return out


def param_copies(params, body):
    """How many pointer parameters only serve to initialise a local of their own type."""
    pointers = {}
    for part in split_commas(params):
        if "*" in part and re.match(r"[A-Za-z_]\w*$", part[-1]) and "(" not in part:
            pointers[part[-1]] = part[:-1]
    if not pointers:
        return 0
    used = collections.Counter(t for i, t in enumerate(body) if i == 0 or body[i - 1] not in (".", "->"))
    declared, copies = {}, []
    for statement in statements(body):
        found = declarators(statement) if statement[-1:] == [";"] else []
        if found:
            for name, kind, value in found:
                declared[name] = kind
                copies.append((kind, value))
            continue
        if statement[1:2] == ["="] and statement[3:] == [";"] and statement[0] in declared:
            copies.append((declared[statement[0]], statement[2:3]))
        break
    return sum(len(value) == 1 and pointers.get(value[0]) == kind and used[value[0]] == 1 for kind, value in copies)


def leaves(arm):
    """Whether the statement list `arm` ends in a jump."""
    i = last = 0
    while i < len(arm):
        last, i = i, end_of_statement(arm, i)
    return arm[last:last + 1] in (["return"], ["break"], ["continue"], ["goto"])


def double_negation(toks, i):
    """toks[i] is a minus applied to a negation: `- -x`, or `-(-x)` with x one operand (a name
    with members and subscripts, or a bracketed expression)."""
    if toks[i + 1:i + 2] == ["-"]:
        return True
    if toks[i + 1:i + 3] != ["(", "-"]:
        return False
    end = match(toks, i + 1)
    j = i + 3
    if j < end and toks[j] == "(":
        return match(toks, j) == end - 1
    return operand_end(toks, j) == end


def operand_end(toks, j):
    """Index just past the name at toks[j] and its members and subscripts."""
    j += 1
    while j < len(toks):
        if toks[j] in (".", "->"):
            j += 2
        elif toks[j] == "[":
            j = match(toks, j) + 1
        else:
            break
    return j


def volatile_decls(toks, top):
    """[(name, is a RAM symbol)] of the variables `toks` declares volatile. `top` says the
    tokens are file scope; in a function only extern and static declarations are symbols."""
    out, braces, start, parens = [], [], 0, 0
    for i, t in enumerate(toks):
        parens += (t == "(") - (t == ")")
        if t == "{":
            braces.append(bool({"struct", "union"} & set(toks[max(i - 2, 0):i])))
        elif t == "}" and braces:
            braces.pop()
        if t in ("{", "}", ";"):
            start = i + 1
        if t != "volatile" or parens or any(braces) or "typedef" in toks[start:i]:
            continue
        j = i + 1
        while j < len(toks) and toks[j] not in ("[", "(", "=", ";", ",", "__asm__"):
            j += 1
        if "*" in toks[i + 1:j] or toks[j:j + 1] == ["("]:  # pointer to volatile, or a function
            continue
        out.append((toks[j - 1], top or bool({"extern", "static"} & set(toks[start:i]))))
    return out


def discarded_reads(toks, names):
    """How many statements of `toks` do nothing but read one of `names`."""
    count = 0
    for i, t in enumerate(toks):
        if t not in names:
            continue
        start = i - 3 if toks[max(i - 3, 0):i] == ["(", "void", ")"] else i
        if starts_statement(toks, start) and toks[operand_end(toks, i):][:1] == [";"]:
            count += 1
    return count


def starts_statement(toks, i):
    """Whether toks[i] begins a statement. After a `)` it does only if that closes the condition
    of an `if` or a loop; otherwise it is the operand of a cast."""
    if i == 0 or toks[i - 1] in (";", "{", "}", "else", "do"):
        return True
    if toks[i - 1] != ")":
        return False
    depth = 0
    for j in range(i - 1, 0, -1):
        depth += (toks[j] == ")") - (toks[j] == "(")
        if depth == 0:
            return toks[j - 1] in ("if", "while", "for")
    return False


def pinned_registers(toks):
    """How many statements of `toks` declare a variable in a named register."""
    count = 0
    for i, t in enumerate(toks):
        if t != "register":
            continue
        decl = toks[i:end_of_statement(toks, i)]
        count += any(a in ("asm", "__asm__") and b == "(" and c.startswith('"%s' % b'"$'.hex())
                     for a, b, c in zip(decl, decl[1:], decl[2:]))
    return count


def volatile_cast(toks, i):
    """toks[i:] is a cast to a pointer type with `volatile` anywhere in it, `(volatile T*)` or
    `(T *volatile *)`, and its operand is not a hardware register."""
    j = match(toks, i)
    cast = toks[i + 1:j]
    if "volatile" not in cast or not all(re.match(r"[A-Za-z_]\w*$|\*$", t) for t in cast):
        return False
    if toks[j - 1] not in ("*", "volatile") or "*" not in cast or j + 1 >= len(toks) or not re.match(r"[\w(&*]", toks[j + 1]):
        return False
    operand = toks[j + 1:j + 3]
    return not any(re.match(r"0[xX][1Bb][Ff]80[1-9A-Fa-f][0-9A-Fa-f]{3}$", t) for t in operand)


def probes(toks):
    """[kind] for every probe site in one function body."""
    found, inner_of_chain = [], set()
    for i, t in enumerate(toks):
        if t.rstrip(FROM_MACRO) == "do":
            loop = do_while_zero(toks, i)
            if not loop or i in inner_of_chain:
                continue
            body = loop[0]
            if only_do_while(body) is not None:
                found.append("nested-do-while")
                j = i + 2
                while j < loop[1]:  # the rest of the chain is this one site
                    if toks[j].rstrip(FROM_MACRO) == "do":
                        inner_of_chain.add(j)
                    j += 1
            elif all(x in (";", "{", "}") for x in body):
                found.append("empty-do-while")
            elif not t.endswith(FROM_MACRO):
                if is_single_statement(body):
                    found.append("single-stmt-do-while")
                elif len([s for s in statements(body) if s != [";"]]) > 1:
                    found.append("bare-do-while-block")
        elif t == "if" and toks[i + 1:i + 2] == ["("]:
            a = match(toks, i + 1) + 1
            b = end_of_statement(toks, a)
            arm = unbraced(toks[a:b])
            if toks[b:b + 1] == ["else"]:
                if arm not in ([], [";"]) and arm == unbraced(toks[b + 1:end_of_statement(toks, b + 1)]):
                    found.append("identical-arms")
            elif leaves(arm) and toks[b:b + len(arm)] == arm:
                found.append("identical-arms")
        elif t == "(" and volatile_cast(toks, i):
            found.append("volatile-cast")
        elif t in ("-", "-=") and double_negation(toks, i):
            found.append("double-negate")
    return found


def expand(toks, macros, active=()):
    """`toks` with the file's own macros replaced by their bodies."""
    out, i = [], 0
    while i < len(toks):
        name = toks[i]
        macro = macros.get(name)
        if not macro or name in active:
            out.append(name)
            i += 1
            continue
        params, body = macro
        end, args = i + 1, []
        if params is not None:
            if toks[end:end + 1] != ["("]:
                out.append(name)
                i += 1
                continue
            end = match(toks, i + 1) + 1
            arg, depth = [], 0
            for t in toks[i + 2:end - 1]:
                depth += (t in OPEN) - (t in CLOSE)
                if t == "," and depth == 0:
                    args.append(arg)
                    arg = []
                else:
                    arg.append(t)
            args.append(arg)
        sub = dict(zip(params or [], args))
        replaced = []
        for t in body:
            replaced += sub.get(t, [t + FROM_MACRO if t == "do" else t])
        out += expand(replaced, macros, active + (name,))
        i = end
    return out


def functions(text):
    """[(name, parameter tokens, body tokens)] of the live function definitions in one file's text, and the
    tokens outside them."""
    text = clean(text)
    macros = {}
    for name, params, body in DEFINE.findall(text):
        if params:
            params = re.findall(r"\w+", params)
        macros[name] = (params or None, TOKEN.findall(body))
    toks = TOKEN.findall(DIRECTIVE.sub("", text))
    out, top, i = [], [], 0
    while i < len(toks):
        if toks[i] != "{":
            top.append(toks[i])
            i += 1
            continue
        end = match(toks, i)
        if i and toks[i - 1] == ")":
            depth, j = 0, i - 1
            while j > 0:
                depth += (toks[j] == ")") - (toks[j] == "(")
                if depth == 0:
                    break
                j -= 1
            out.append((toks[j - 1], toks[j + 1:i - 1], expand(toks[i + 1:end], macros)))
            top.append(";")
        else:  # an initialiser or a type's members
            top += toks[i:end + 1]
        i = end + 1
    return out, top


def unexplained_volatiles(text):
    """How many volatile RAM symbols a header declares without a comment, on the same or the
    previous line, naming the interrupt or callback that shares them."""
    explained = set()  # the lines a comment naming one covers, and the line after
    for m in LEXEME.finditer(text):
        if m.group(0)[0] == "/" and SHARER.search(m.group(0)):
            first = text.count("\n", 0, m.start())
            explained.update(range(first, first + m.group(0).count("\n") + 2))
    count = 0
    code = DIRECTIVE.sub("", clean(text))
    lines = text.split("\n")
    for name, symbol in volatile_decls(TOKEN.findall(code), True):
        declared = re.compile(r"\bvolatile\b[^;]*\b%s\b" % re.escape(name))
        at = next((i for i, line in enumerate(lines) if declared.search(line)), None)
        count += symbol and at not in explained
    return count


def scan():
    """[(unit, function, {kind: count})], sorted."""
    rows = []
    base = os.path.join(ROOT, "src")
    for path in glob.glob(os.path.join(base, "**", "*.c"), recursive=True):
        unit = os.path.relpath(path, base)[:-2]
        bodies, top = functions(open(path, errors="replace").read())
        file_decls = volatile_decls(top, True)
        names = {name for name, _ in file_decls}
        symbols = sum(symbol for _, symbol in file_decls)
        if symbols:
            rows.append((unit, "-", collections.Counter({"volatile-decl": symbols})))
        for name, params, body in bodies:
            decls = volatile_decls(body, False)
            found = probes(body)
            found += ["param-copy"] * param_copies(params, body)
            found += ["volatile-decl"] * sum(symbol for _, symbol in decls)
            found += ["volatile-decl-read"] * discarded_reads(body, names | {n for n, _ in decls})
            found += ["reconstructed-register"] * pinned_registers(body)
            if found:
                rows.append((unit, name, collections.Counter(found)))
    for path in glob.glob(os.path.join(ROOT, "include", "**", "*.h"), recursive=True):
        count = unexplained_volatiles(open(path, errors="replace").read())
        if count:
            rows.append((os.path.relpath(path, ROOT)[:-2], "-", collections.Counter({"volatile-decl": count})))
    return sorted(rows, key=lambda r: r[:2])


def load(path=OUT):
    """{(unit, func): kinds} from the committed list."""
    if not os.path.isfile(path):
        return {}
    with open(path) as fh:
        rows = [line.rstrip("\n").split("\t") for line in fh if not line.startswith("#")]
    return {(r[0], r[1]): r[2] for r in rows}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="fail if reports/probes.tsv is not current")
    args = ap.parse_args()
    rows = scan()
    text = "# unit\tfunction\tkinds\tcount  (generated by tools/scripts/probes.py; do not edit)\n"
    text += "".join("%s\t%s\t%s\t%d\n" % (unit, name, ",".join(sorted(kinds)), sum(kinds.values()))
                    for unit, name, kinds in rows)
    total = sum((kinds for _, _, kinds in rows), collections.Counter())
    summary = "probes: %d functions, %d sites (%s)" % (
        sum(name != "-" for _, name, _ in rows), sum(total.values()), ", ".join("%s %d" % kv for kv in sorted(total.items())) or "none")
    if args.check:
        if not os.path.exists(OUT) or open(OUT).read() != text:
            sys.exit("probes: reports/probes.tsv is stale; run tools/scripts/probes.py")
    else:
        os.makedirs(os.path.dirname(OUT), exist_ok=True)
        with open(OUT, "w") as fh:
            fh.write(text)
    print(summary)


if __name__ == "__main__":
    main()
