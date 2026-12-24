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
#   MATCH       identical once relocations are applied (asm_dump.py): the same registers,
#               immediates, addresses, branch targets and jump tables (exit 0)
#   RELOC-ONLY  identical but for a symbol whose address is unknown (a unit's own .rodata
#               or .bss): not verified, check_bin.sh decides (exit 1)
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
[ $# -eq 2 ] || { sed -n '2,23p' "$0" >&2; exit 2; }
unit=$1
func=$2
cd "$(dirname "$0")/../.."

target=expected/asm/$unit.s.o
[ -f "src/$unit.c" ] || { echo "no such unit: src/$unit.c" >&2; exit 1; }
[ -f "$target" ] || { echo "missing $target: run 'make objdiff-config' first" >&2; exit 1; }
base=build/src/$unit.c.o
# A parked function is only compiled under NON_MATCHING: diff that build of the unit.
if python3 -c 'import sys; sys.path.insert(0, "tools/scripts"); import park
sys.exit(park.find(open(sys.argv[1]).read(), sys.argv[2]) is None)' "src/$unit.c" "$func"; then
    base=build/parks/src/$unit.c.o
fi

# Inside the container (or on linux/x86_64): build the unit and emit the diff.
if [ "$(uname -s)-$(uname -m)" = "Linux-x86_64" ]; then
    grep -q -- '-DSKIP_ASM' build.ninja || { echo "build.ninja is not in report mode: run 'make objdiff-config' first" >&2; exit 1; }
    ninja_file=build.ninja
    if [ "$base" = "build/parks/src/$unit.c.o" ]; then
        python3 -c 'import sys; sys.path.insert(0, "tools/scripts"); import parks_report; parks_report.write_ninja()'
        ninja_file=build/parks/build.ninja
    fi
    # Always recompile the unit: ninja does not see an edit to an assembly source it includes.
    rm -f "$base" "${base%.o}.s" "${base%.o}.i"
    # ninja reports compile errors on stdout; show them instead of scoring a stale object.
    if ! log=$(ninja -f "$ninja_file" "$base" 2>&1); then
        echo "COMPILE FAILED: $base was not rebuilt, nothing below this line is a score" >&2
        printf '%s\n' "$log" | grep -v '^ninja: \|^\[' | head -40 >&2
        rm -f "$base"
        exit 1
    fi

    # asm_dump.py applies the relocations and writes the two listings; its status is the verdict.
    work=$(mktemp -d)
    trap 'rm -rf "$work"' EXIT
    for side in "target $target" "base $base"; do
        cmd=$(python3 -c 'import sys; sys.path.insert(0, "tools/scripts"); import asm_dump
print(asm_dump.dump_command(sys.argv[1]))' "${side#* }")
        eval "$cmd" > "$work/${side%% *}.dump"
    done
    verdict=0
    python3 tools/scripts/asm_dump.py "$work/target.dump" "$work/base.dump" "$unit" "$func" "$work/left" "$work/right" || verdict=$?
    case $verdict in
        5) echo "$func not found in $target" >&2; exit 1 ;;
        6) echo "$func is not defined in $base (still INCLUDE_ASM?)" >&2; cat "$work/left"; exit 1 ;;
        0) echo "MATCH: $func ($(grep -vc '^jump table' "$work/left") instructions)"; exit 0 ;;
        3 | 4) ;;
        *) exit 1 ;;
    esac
    # Short functions: the whole side-by-side. Long ones: only the differing hunks with
    # three lines of context, so the output is read whole instead of piped through tail.
    # DIFF_FULL=1 forces the side-by-side.
    if [ -n "${DIFF_FULL:-}" ] || [ "$(wc -l < "$work/left")" -le 80 ]; then
        diff --side-by-side --width="${COLUMNS:-160}" "$work/left" "$work/right" || true
    else
        diff -U3 --label original --label compiled "$work/left" "$work/right" | { if [ -n "$full" ]; then cat; else head -400; fi; } || true
    fi
    if [ $verdict = 3 ]; then
        echo "RELOC-ONLY: $func (equal but for symbols with no known address, spelled {name})"
        echo "The linked bytes decide: tools/scripts/check_bin.sh ${unit%%/*}"
        exit 1
    fi
    echo "MISMATCH: $func  (left/- = original, right/+ = compiled; $(grep -vc '^jump table' "$work/left") vs $(grep -vc '^jump table' "$work/right") instructions, $(diff "$work/left" "$work/right" | grep -c '^[<>]') differing lines)"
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
