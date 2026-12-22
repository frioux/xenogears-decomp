#!/usr/bin/env python3
"""Move one function between "parked" and "converted" inside a unit.

    tools/scripts/park.py unpark src/battle/main/misc28.c func_800B63F0
    tools/scripts/park.py repark src/battle/main/misc28.c func_800B63F0 \\
        --note "register swap in the loop guard under cdk."

`repark --note` replaces the park note above the function (also on a body that is still parked)
and `unpark` removes it, printing what it removed. The note is the run of `//` lines directly above
the park from the first one that opens like a note (PARKED, a percentage, `Best:`, `ROUND n`; see
NOTE_START); comment lines before that document the function and stay.

A *park* is a near-miss C body kept next to its stub as real code:

    // notes
    #ifndef NON_MATCHING
    INCLUDE_ASM("asm/...", func_800B63F0);
    #else
    <declarations only this body needs>
    <the body>
    #endif

The default build takes the INCLUDE_ASM. `make parks` defines NON_MATCHING,
compiles every body and records its score in reports/parks.tsv, so percentages
are never written by hand. A body that no longer compiles sits under
`// PARK_BROKEN: <error>` and `#if 0` inside the #else branch.

The other tools import this module to find parks (`parks`) and to look at a file
the way the default build sees it (`strip_parks`).
"""
import argparse
import collections
import re
import sys
import textwrap

OPEN = re.compile(r'^#ifndef NON_MATCHING\n(INCLUDE_ASM\("[^"]*",\s*(\w+)\);)\n#else\n', re.M)
DIRECTIVE = re.compile(r"^[ \t]*#[ \t]*(if|ifdef|ifndef|endif)\b.*(?:\n|$)", re.M)
BROKEN = re.compile(r"\A// PARK_BROKEN: (.*)\n#if 0\n((?s:.*\n))#endif\n\Z")
DEF = r"^[A-Za-z_][\w \t*]*?\b%s\s*\([^;{}]*\)\s*\{\n(?:.*?\n)*?\}[ \t]*(?=\n|$)"

# The line a park note opens with. Anything else above a park may be documentation, so it stays.
NOTE_START = re.compile(r"""//[ \t]*(?:\*[ \t]*)?(?:func_\w+:[ \t]*)?(?:
    PARKED\b | PARK(?::|\ +\d) | [Pp]arked(?:\ at\ +\d|:) | Parked\ \( | Parking\ note\b |
    Round-\d | Screened\ \d | [Rr]e-parked\b | REDO\b |
    (?:BEST(?:-SHAPE)?|[Bb]est(?:\ attempt|\ C\ match)?)[:,]?[ \t]+(?:objdiff[ \t]+)?\d |
    (?:objdiff[ \t]+)?\d+\.\d+(?:%|\ percent\b) |
    (?:ROUND|[Rr]ound)[ \t]+R?\d | R\d{3}\ re-?measured |
    Retail's\ (?:exact\ )?size\b)""", re.X)
WIDTH = 100

# start/end: the whole #ifndef...#endif block; body: the text of the #else branch
Park = collections.namedtuple("Park", "name start end asm_line body broken")


def parks(text):
    """Every park in one source file's text, in file order."""
    out = []
    for m in OPEN.finditer(text):
        depth = 1
        for d in DIRECTIVE.finditer(text, m.end()):
            depth += -1 if d.group(1) == "endif" else 1
            if depth == 0:
                body = text[m.end():d.start()]
                b = BROKEN.match(body)
                out.append(Park(m.group(2), m.start(), d.end(), m.group(1),
                                b.group(2) if b else body, b.group(1) if b else None))
                break
        else:
            sys.exit("park %s: no #endif closes its #ifndef NON_MATCHING" % m.group(2))
    return out


def find(text, name):
    return next((p for p in parks(text) if p.name == name), None)


def strip_parks(text):
    """The file as the default build sees it, keeping every line number."""
    for p in reversed(parks(text)):
        block = text[p.start:p.end]
        kept = p.asm_line + "\n"
        text = text[:p.start] + kept + "\n" * (block.count("\n") - 1) + text[p.end:]
    return text


def note(text, start):
    """The comment lines directly above the park that starts at `start`."""
    # blank out comments so that "only comments and blank lines" is a plain strip()
    blank = re.sub(r"/\*.*?\*/|//[^\n]*", lambda m: re.sub(r"[^\n]", " ", m.group(0)), text[:start], flags=re.S)
    return text[len(blank.rstrip()):start].strip()


def split_note(head):
    """`head`, the text above a function, cut into (what stays, its park note)."""
    lines = head.splitlines(True)
    i = len(lines)
    while i and lines[i - 1].startswith("//"):
        i -= 1
    j = next((j for j in range(i, len(lines)) if NOTE_START.match(lines[j])), len(lines))
    # an empty // line that separated the documentation from the note goes with the note
    while j < len(lines) and j > i and lines[j - 1].strip() == "//":
        j -= 1
    return "".join(lines[:j]), "".join(lines[j:])


def unpark(text, name):
    """The text with `name`'s body live in place of its park, or None."""
    p = find(text, name)
    if p is None:
        return None
    return split_note(text[:p.start])[0] + p.body + text[p.end:]


def existing_asm_line(text, name):
    """The INCLUDE_ASM line this file already holds for `name`."""
    m = re.search(r'INCLUDE_ASM\("[^"]*",\s*' + name + r"\s*\);", text)
    return m.group(0) if m else None


def asm_line_for(text, name, source):
    """The stub line to write. Any sibling stub in the file names the asm directory;
    without one it follows from the source path (src/<bin>/<rest>.c ->
    asm/<bin>/nonmatchings/<rest>)."""
    line = existing_asm_line(text, name)
    if line:
        return line
    m = re.search(r'INCLUDE_ASM\("([^"]*)",', text)
    if m:
        return 'INCLUDE_ASM("%s", %s);' % (m.group(1), name)
    binary, _, rest = re.sub(r"^(?:.*/)?src/|\.c$", "", source).partition("/")
    return 'INCLUDE_ASM("asm/%s/nonmatchings/%s", %s);' % (binary, rest, name)


def comment(note_text):
    """A note as wrapped `//` lines: free text must not land in the file as live C. It is made to
    open like a park note, so that the next unpark or repark finds it again."""
    if not note_text or note_text.lstrip().startswith("/*"):
        return "".join(l + "\n" for l in note_text.splitlines())
    lines = [re.sub(r"^\s*// ?", "", l).rstrip() for l in note_text.strip("\n").splitlines()]
    if not NOTE_START.match("// " + lines[0]):
        lines[0] = "PARKED: " + lines[0].lstrip()
    out = []
    for line in lines:
        indent = line[:len(line) - len(line.lstrip())]
        wrapped = textwrap.wrap(line.lstrip(), WIDTH - 3, initial_indent=indent, subsequent_indent=indent,
                                break_long_words=False, break_on_hyphens=False)
        out += ["// " + w for w in wrapped] or ["//"]
    return "".join(l + "\n" for l in out)


def repark(text, name, asm_line, note_text=""):
    """Wrap the live definition of `name` in a park, or None if there is none. A note replaces
    the old one; on a function that is already parked, that is all it does."""
    p = find(text, name)
    if p:
        if not note_text:
            return None
        return split_note(text[:p.start])[0] + comment(note_text) + text[p.start:]
    # A stale stub for the function would leave it both stubbed and defined.
    stale = existing_asm_line(text, name)
    if stale:
        text = text.replace(stale + "\n", "")
    m = re.search(DEF % re.escape(name), strip_parks(text), re.M)
    if not m:
        return None
    # strip_parks keeps line numbers, not offsets, so locate the lines in the real text
    lines = text.splitlines(True)
    first = strip_parks(text).count("\n", 0, m.start())
    last = first + m.group(0).count("\n")
    body = "".join(lines[first:last + 1]).rstrip("\n") + "\n"
    head = "".join(lines[:first])
    if note_text:
        head = split_note(head)[0]
    return head + "%s#ifndef NON_MATCHING\n%s\n#else\n%s#endif\n" % (
        comment(note_text), asm_line, body) + "".join(lines[last + 1:])


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("action", choices=["unpark", "repark"])
    ap.add_argument("source", help="src/<bin>/<unit>.c")
    ap.add_argument("function")
    ap.add_argument("--note", default="", help="the park note: replaces the old one, wrapped to %d columns" % WIDTH)
    a = ap.parse_args()

    text = open(a.source).read()
    if a.action == "unpark":
        p = find(text, a.function)
        out = unpark(text, a.function)
        removed = p and split_note(text[:p.start])[1]
        if removed:
            print("removed the park note:\n" + removed, end="", file=sys.stderr)
    else:
        out = repark(text, a.function, asm_line_for(text, a.function, a.source), a.note)
    if out is None:
        sys.exit("%s: nothing to %s for %s" % (a.source, a.action, a.function))
    open(a.source, "w").write(out)


if __name__ == "__main__":
    main()
