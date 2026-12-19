#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
set -euo pipefail
: "${NVVFX_INCLUDE:?Set NVVFX_INCLUDE to the Linux VFX SDK headers}"
: "${NVVFX_LIB:?Set NVVFX_LIB to the Linux VFX SDK libraries}"
src=$(cd "$(dirname "$0")" && pwd)
dst="$HOME/.local/lib/vlccraft/nvidia-videosr"
if [[ ${1:-} == --stage ]]; then dst=${2:?missing stage directory}; fi
mkdir -p "$dst"
tmp=$(mktemp "$dst/.nvidia.XXXXXXXX")
trap 'rm -f "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -fPIC -shared -fvisibility=hidden -Wl,-z,defs \
  -isystem "$NVVFX_INCLUDE" -L"$NVVFX_LIB" "$src/nvidia_videosr.cpp" \
  -lNVVideoEffects -lNVCVImage -o "$tmp"
if [[ ${1:-} != --stage ]]; then
    timeout 30 python3 -I "$src/verify_amd_videosr.py" "$tmp"
fi
chmod 755 "$tmp"
mv -fT "$tmp" "$dst/libvlccraft_nvidia.so"
