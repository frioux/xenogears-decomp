#!/usr/bin/env bash
set -euo pipefail
unit=$1; func=$2
cd "$(dirname "$0")"
dump() {
    mips-linux-gnu-objdump -d -r --no-show-raw-insn "$1" \
        | awk -v f="<$2>:" '$0 ~ f {p=1; next} p && /^[0-9a-f]+ <[^.>][^>]*>:$/ {exit} p' \
        | sed -E 's/^ *[0-9a-f]+:\t//; s/^\t+//; s/^[0-9a-f]+: (R_MIPS)/\1/; s/\b0 <[^>]+>$//; s/[[:space:]][0-9a-f]+ <([^>]+)>/ <\1>/g; s/,[0-9a-f]+ </,</g' || true
}
mkdir -p dlg
dump "expected/asm/$unit.s.o" "$func" > dlg/o.txt
dump "build/src/$unit.c.o" "$func" > dlg/c.txt
