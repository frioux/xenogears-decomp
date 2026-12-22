#!/usr/bin/env bash
# Diff one function: original disassembly (expected/asm/<unit>.s.o) vs what the
# compiler produces from our C (build/src/<unit>.c.o).
#
#   tools/scripts/diff_func.sh [--full] <unit> <function>
#   tools/scripts/diff_func.sh field/main/misc3 FieldSetupFadeTimer
#
# Prerequisite: `make objdiff-config` has been run once since the last `make build`
# or `make clean`. It builds everything in "report" mode and leaves the original
# objects in expected/asm/. This script then rebuilds just the one unit with ninja
# and shows the diff. Verdicts:
#   MATCH       the disassembly is identical (exit 0)
#   RELOC-ONLY  instructions, registers, immediates and branch targets agree and only
#               relocation symbols differ: not verified, check_bin.sh decides (exit 1)
#   MISMATCH    anything else (exit 1)
# A long function's diff is cut at 400 lines unless --full is given.
# A parked function is diffed as parked (the NON_MATCHING build of the unit, under
# build/parks/); there is no need to un-park it first.
#
# If tools/objdiff/objdiff-cli (a native build of https://github.com/encounter/objdiff)
# is present, its fuzzy match percentage for the function is printed as well.
#
# Off linux/x86_64 the build and objdump steps run inside the build container.
set -euo pipefail

full=
if [ "${1:-}" = --full ]; then full=1; shift; elif [ "${3:-}" = --full ]; then full=1; set -- "$1" "$2"; fi
[ $# -eq 2 ] || { sed -n '2,22p' "$0" >&2; exit 2; }
unit=$1
func=$2
cd "$(dirname "$0")/../.."

target=expected/asm/$unit.s.o
base=build/src/$unit.c.o
# A parked function is only compiled under NON_MATCHING: diff that build of the unit.
if python3 -c 'import sys; sys.path.insert(0, "tools/scripts"); import park
sys.exit(park.find(open(sys.argv[1]).read(), sys.argv[2]) is None)' "src/$unit.c" "$func"; then
    base=build/parks/src/$unit.c.o
fi

# Print one function's instructions, stripped of absolute offsets so that the two
# objects compare even though the function sits at different addresses in each.
dump() {
    mips-linux-gnu-objdump -d -r --no-show-raw-insn "$1" \
        | awk -v f="<$2>:" '$0 ~ f {p=1; next} p && /^[0-9a-f]+ <[^.>][^>]*>:$/ {exit} p' \
        | sed -E 's/^ *[0-9a-f]+:\t//; s/^\t+//; s/^[0-9a-f]+: (R_MIPS)/\1/; s/\b0 <[^>]+>$//; s/[[:space:]][0-9a-f]+ <([^>]+)>/ <\1>/g; s/,[0-9a-f]+ </,</g' \
        | python3 -c "$fold_addends" || true
}

# A reference to D_<addr> is the same bytes after linking however the C spells it:
# 'D_800D3420' and 'D_800D3400[i].unk20' (reloc D_800D3400, addend 0x20 in the
# instruction) differ only in the object file. Fold each addend into the symbol so
# that typed struct/array accesses compare equal to the splat-named address.
fold_addends='
import re, sys
hi = {}
out = []
imm = re.compile(r"(-?(?:0x[0-9a-f]+|\d+))(\(\w+\))?$")
for line in sys.stdin.read().splitlines():
    m = re.match(r"R_MIPS_(HI16|LO16)\s+D_([0-9A-F]{8})$", line)
    n = imm.search(out[-1]) if m and out and not out[-1].startswith("R_MIPS") else None
    if n:
        v = int(n.group(1), 0)
        zero = "0x0" if m.group(1) == "HI16" else "0"
        out[-1] = out[-1][:n.start()] + zero + (n.group(2) or "")
        if m.group(1) == "HI16":
            hi[m.group(2)] = v << 16
            line = "R_MIPS_HI16\tD_*"
        else:
            v = (v & 0xFFFF) - ((v & 0x8000) << 1)
            line = "R_MIPS_LO16\tD_%08X" % ((int(m.group(2), 16) + hi.get(m.group(2), 0) + v) & 0xFFFFFFFF)
    out.append(line)
print("\n".join(out))
'

# Inside the container (or on linux/x86_64): build the unit and emit the diff.
if [ "$(uname -s)-$(uname -m)" = "Linux-x86_64" ]; then
    [ -f "$target" ] || { echo "missing $target: run 'make objdiff-config' first" >&2; exit 1; }
    grep -q -- '-DSKIP_ASM' build.ninja || { echo "build.ninja is not in report mode: run 'make objdiff-config' first" >&2; exit 1; }
    ninja_file=build.ninja
    if [ "$base" = "build/parks/src/$unit.c.o" ]; then
        python3 -c 'import sys; sys.path.insert(0, "tools/scripts"); import parks_report; parks_report.write_ninja()'
        ninja_file=build/parks/build.ninja
    fi
    # ninja reports compile errors on stdout; show them instead of scoring a stale object.
    if ! log=$(ninja -f "$ninja_file" "$base" 2>&1); then
        echo "COMPILE FAILED: $base was not rebuilt, nothing below this line is a score" >&2
        printf '%s\n' "$log" | grep -v '^ninja: \|^\[' | head -40 >&2
        rm -f "$base"
        exit 1
    fi

    left=$(dump "$target" "$func")
    right=$(dump "$base" "$func")
    [ -n "$left" ] || { echo "$func not found in $target" >&2; exit 1; }
    if [ -z "$right" ]; then
        echo "$func is not defined in $base (still INCLUDE_ASM?)" >&2
        printf '%s\n' "$left"
        exit 1
    fi
    if [ "$left" = "$right" ]; then
        echo "MATCH: $func ($(printf '%s\n' "$left" | grep -vc R_MIPS) instructions)"
        exit 0
    fi
    # Short functions: the whole side-by-side. Long ones: only the differing hunks with
    # three lines of context, so the output is read whole instead of piped through tail.
    # DIFF_FULL=1 forces the side-by-side.
    if [ -n "${DIFF_FULL:-}" ] || [ "$(printf '%s\n' "$left" | wc -l)" -le 80 ]; then
        diff --side-by-side --width="${COLUMNS:-160}" <(printf '%s\n' "$left") <(printf '%s\n' "$right") || true
    else
        diff -U3 --label original --label compiled <(printf '%s\n' "$left") <(printf '%s\n' "$right") | { if [ -n "$full" ]; then cat; else head -400; fi; } || true
    fi
    if python3 tools/scripts/reloc_only.py "$target" "$base" "$unit" "$func"; then
        echo "RELOC-ONLY: $func (only relocation symbols differ)"
        echo "The linked bytes decide: tools/scripts/check_bin.sh ${unit%%/*}"
        exit 1
    fi
    echo "MISMATCH: $func  (left/- = original, right/+ = compiled; $(printf '%s\n' "$left" | grep -vc R_MIPS) vs $(printf '%s\n' "$right" | grep -vc R_MIPS) instructions, $(diff <(printf '%s\n' "$left") <(printf '%s\n' "$right") | grep -c '^[<>]') differing lines)"
    exit 1
fi

# On the host: run the above in the container, then add objdiff's score if we have it.
status=0
docker run --rm -i --platform=linux/amd64 -v"$PWD":/xenogears-decomp -e COLUMNS="${COLUMNS:-160}" -e DIFF_FULL="${DIFF_FULL:-}" ethos:latest \
    /bin/bash -c ". /.venv/bin/activate && tools/scripts/diff_func.sh ${full:+--full} $(printf '%q ' "$@")" || status=$?

objdiff=tools/objdiff/objdiff-cli
if [ -x "$objdiff" ] && [ -f "$base" ]; then
    "$objdiff" diff -1 "$target" -2 "$base" -o - --format json "$func" 2>/dev/null \
        | python3 -c '
import json, sys
func = sys.argv[1]
d = json.load(sys.stdin)
for s in d.get("right", {}).get("symbols", []):
    if s.get("name") == func:
        print("objdiff: %s %.2f%% (%s bytes)" % (func, s.get("match_percent", 0.0), s.get("size", "?")))
        break
else:
    print("objdiff: %s not present in compiled object" % func)
' "$func" || true
fi
exit $status
