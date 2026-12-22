#!/usr/bin/env bash
# Run decomp-permuter on one function (a parked body or a live near-miss).
#
#   tools/scripts/permute.sh <unit> <Func> [--minutes N] [-j N] [--keep N] [permuter args...]
#   tools/scripts/permute.sh battle/main/misc8 func_8007CDD0 --minutes 10
#
# Prints `RESULT PERMUTER_ZERO|PERMUTER_BETTER|PERMUTER_NONE ... base=<score> best=<score>`
# and the diff of the best candidate. Work files land in permuter/<Func>/ (gitignored).
# Needs report mode (`make objdiff-config`). See tools/scripts/permute.py for the details.
#
# On an arm64 host it runs in a native container (tools/permuter-native/, built on first use,
# a few minutes) about 10x faster than under Rosetta. PERMUTE_X86=1 forces the x86 one.
#
# The permuter itself is fetched once into tools/decomp-permuter (gitignored) at a pinned
# commit; clones made with tools/rounds/clone.sh inherit it.
set -euo pipefail
[ $# -ge 2 ] || { sed -n '2,15p' "$0" >&2; exit 2; }
cd "$(dirname "$0")/../.."

PIN=860b6d9
tool=tools/decomp-permuter
if [ ! -d "$tool/src" ]; then
    git clone -q https://github.com/simonlindholm/decomp-permuter "$tool"
    git -C "$tool" checkout -q "$PIN" 2>/dev/null || echo "permute: pinned commit $PIN not found, using HEAD" >&2
fi

if [ -f /.dockerenv ] || [ "$(uname -s)-$(uname -m)" = "Linux-x86_64" ]; then
    . /.venv/bin/activate 2>/dev/null || true
    python3 -c 'import toml' 2>/dev/null || [ -d "$tool/.deps/toml" ] \
        || python3 -m pip install -q --target "$tool/.deps" toml
    exec python3 tools/scripts/permute.py "$@"
fi

image=ethos:latest
platform=linux/amd64
case $(uname -m) in
arm64 | aarch64)
    [ -n "${PERMUTE_X86:-}" ] || image=$(tools/permuter-native/image.sh) platform=linux/arm64
    ;;
esac
exec docker run --rm -i --platform=$platform --init -e PERMUTE_DUMP -v"$PWD":/xenogears-decomp "$image" \
    /bin/bash -c "tools/scripts/permute.sh $(printf '%q ' "$@")" </dev/null
