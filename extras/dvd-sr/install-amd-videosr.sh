#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# User-local only. Supply licensed AMF files separately.
set -euo pipefail
umask 077
: "${AMF_INCLUDE:?Set AMF_INCLUDE to the directory containing AMF/core}"
: "${AMF_LIB:?Set AMF_LIB to the directory containing libamfrt64.so.1}"
src=$(cd "$(dirname "$0")" && pwd)
base="$HOME/.local/lib/vlccraft"
mkdir -p "$base"
stage=$(mktemp -d "$base/.vsr.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
install -m 600 "$AMF_LIB/libamfrt64.so.1" "$stage/libamfrt64.so.1"
"${CXX:-c++}" -O2 -std=c++17 -isystem "$AMF_INCLUDE" -fPIC -shared \
    -fvisibility=hidden -Wl,-rpath,'$ORIGIN' "$src/amd_videosr.cpp" \
    -ldl -o "$stage/libvlccraft_videosr.so"
timeout 30 python3 "$src/verify_amd_videosr.py" "$stage/libvlccraft_videosr.so"
touch "$stage/verified-1.0"
if [[ -e "$base/videosr" ]]; then
    [[ -f "$base/videosr/verified-1.0" && ! -L "$base/videosr" ]] || exit 1
    mv -T --exchange "$stage" "$base/videosr"
else
    mv -T "$stage" "$base/videosr"
fi
