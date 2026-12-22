#!/usr/bin/env bash
# Print the tag of the permuter's native image, building it if this machine lacks it.
# The tag is a hash of the files that go into it, so an edit rebuilds and clones on
# different revisions do not overwrite each other's image.
set -euo pipefail
cd "$(dirname "$0")"
tag=xeno-permute:$(cat Dockerfile build-cc1.sh | shasum -a 256 | cut -c1-12)
if ! docker image inspect "$tag" >/dev/null 2>&1; then
    echo "permute: building $tag (first use, a few minutes)" >&2
    docker build --platform=linux/arm64 -t "$tag" . >&2
fi
echo "$tag"
