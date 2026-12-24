#!/usr/bin/env bash
# Byte-check ONE output against config/checksum.sha.
#
#   tools/scripts/check_bin.sh field
#
# Why: objdiff compares object files, so it cannot report 100% for a function
# whose only difference is a relocation the linker resolves identically -- in
# this repo that is a `switch` compiled to a section-relative .rodata jump table
# where the original names a `jtbl_` symbol. Those functions cap at ~99.7%
# forever. The linked bytes are the real gate (that is what `make check` uses),
# so this rebuilds in matching mode and compares the one output you care about.
#
# Cost: a clean build of every output through the compile cache (CACHE=1,
# fastbuild.py): ~30 s when little has changed, over a minute on an empty cache.
#
# A failed build prints the last lines of its output.
#
# It leaves the tree in MATCHING mode, so `diff_func.sh` stops working until you
# run `make objdiff-config` again. Prints "OK" or the first differing byte.
set -euo pipefail
[ $# -eq 1 ] || { sed -n '2,20p' "$0" >&2; exit 2; }
name=$1
cd "$(dirname "$0")/../.."

out=build/out/$name
[ "$name" = slus_006.64 ] || out=$out.bin
if ! grep -q "  $out\$" config/checksum.sha; then
    echo "unknown output '$name' (want one of: $(sed 's|.*/||; s|\.bin$||' config/checksum.sha | xargs))" >&2
    exit 2
fi

log=$(mktemp)
trap 'rm -f "$log"' EXIT
if ! make build CACHE=1 >"$log" 2>&1; then
    tail -n 30 "$log" >&2
    echo "$out: BUILD FAILED" >&2
    exit 1
fi
want=$(awk -v o="$out" '$2 == o {print $1}' config/checksum.sha)
got=$({ sha256sum "$out" 2>/dev/null || shasum -a 256 "$out"; } | cut -d' ' -f1)
if [ "$want" = "$got" ]; then
    echo "$out: OK"
else
    echo "$out: MISMATCH"
    echo "  want $want"
    echo "  got  $got"
    exit 1
fi
