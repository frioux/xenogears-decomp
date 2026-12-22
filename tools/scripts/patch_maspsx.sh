#!/bin/sh
# Apply tools/patches/*.patch to the maspsx submodule (idempotent). The submodule
# stays pinned to upstream; each patch is a fix upstream does not have yet and is
# deleted once it does. Run by `make build` and `make objdiff-config`.
set -e
cd "$(dirname "$0")/../maspsx"
for p in ../patches/maspsx-*.patch; do
    if patch -p1 -R -s -f --dry-run < "$p" > /dev/null 2>&1; then
        continue
    fi
    patch -p1 -s < "$p"
    echo "applied $(basename "$p")"
done
