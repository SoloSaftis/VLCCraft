#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Build the Debian package in a fresh debian:trixie container.
#
#   build-in-docker.sh WORK [STEP...]
#
# WORK is an empty folder for the build; the package ends up in WORK/dist.
# Steps default to "all" (see build-deb.sh). The source tree is mounted read
# only. The build runs as a regular user with your user and group ids.
# Set VLCCRAFT_REVISION when the source tree is not a git checkout.
set -euo pipefail
work=$(realpath -m "${1:?usage: build-in-docker.sh WORK [STEP...]}"); shift
src=$(cd "$(dirname "$(readlink -f "$0")")/../../.." && pwd)
mkdir -p "$work"
rev=${VLCCRAFT_REVISION:-$(git -C "$src" rev-parse --short=11 HEAD 2>/dev/null || echo unknown)}
name=${VLCCRAFT_CONTAINER:-vlccraft-debian-build}
if ! docker container inspect "$name" >/dev/null 2>&1; then
    docker run -d --name "$name" --cpus="${CPUS:-8}" --memory="${MEMORY:-7g}" \
        -v "$src:/src:ro" -v "$work:/work" debian:trixie sleep infinity >/dev/null
    docker exec "$name" bash /src/extras/package/debian/build-deb.sh deps
    docker exec "$name" useradd -m -u "$(id -u)" -U builder 2>/dev/null ||
        docker exec "$name" useradd -m -u "$(id -u)" builder
fi
docker exec -u builder -e HOME=/work/home -e VLCCRAFT_REVISION="$rev" -e JOBS="${JOBS:-6}" \
    -e CARGO_BUILD_JOBS="${CARGO_BUILD_JOBS:-4}" "$name" \
    bash /src/extras/package/debian/build-deb.sh "${@:-all}"
