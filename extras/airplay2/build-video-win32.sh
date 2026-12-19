#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Cross-build of the AirPlay video sender for Windows x64, with the part of
# the GStreamer runtime that it loads. No installer and no system service.
#
#   build-video-win32.sh DEST GSTREAMER_RUNTIME GSTREAMER_DEVEL
#
# DEST is the unpacked VLCCraft folder (the one holding vlccraft.exe). The two
# GStreamer folders are the mingw_x86_64 roots of the official GStreamer 1.24
# MinGW runtime and development packages, unpacked on the build machine.
set -euo pipefail
base=$(cd "$(dirname "$0")" && pwd)
dest=${1:?Pass the unpacked VLCCraft folder}
runtime=${2:?Pass the GStreamer MinGW runtime root}
devel=${3:?Pass the GStreamer MinGW development root}
host=${HOST:-x86_64-w64-mingw32}
test -f "$dest/vlccraft.exe"
test -f "$runtime/bin/libgstreamer-1.0-0.dll"
test -f "$devel/lib/pkgconfig/gstreamer-1.0.pc"
for tool in go curl patch pkg-config sha256sum "$host-gcc" "$host-g++" "$host-objdump" "$host-strip"; do
    command -v "$tool" >/dev/null
done

work=$(mktemp -d)
trap 'chmod -R u+w "$work" 2>/dev/null; rm -rf "$work"' EXIT
cd "$work"
curl --fail --silent --show-error --location --proto '=https' \
    https://codeload.github.com/omarroth/doubletake/tar.gz/refs/tags/v0.7.0 -o sender.tar.gz
echo '70d98c7ee0f5a57351dd2207fc76db27a89db159dbb34f5ab337b4788409382d  sender.tar.gz' | sha256sum -c -
tar -xzf sender.tar.gz --no-same-owner
cd doubletake-0.7.0
patch -p1 < "$base/doubletake.patch"
patch -p1 < "$base/doubletake-windows.patch"

# The package files name their own folder as the prefix.
printf '#!/bin/sh\nexec pkg-config --define-prefix "$@"\n' > "$work/pkg-config"
chmod +x "$work/pkg-config"
GOOS=windows GOARCH=amd64 CGO_ENABLED=1 CC="$host-gcc" \
PKG_CONFIG="$work/pkg-config" PKG_CONFIG_LIBDIR="$devel/lib/pkgconfig" PKG_CONFIG_PATH= \
    go build -trimpath -ldflags='-s -w -X doubletake/internal/version.Version=v0.7.0-vlccraft' \
    -o "$work/vlccraft-doubletake.exe" ./cmd/doubletake
"$host-g++" -std=c++17 -O2 -Wall -Wextra -Werror -mwindows -static "$base/pin-dialog-win32.cpp" \
    -o "$work/vlccraft-airplay-pin.exe" -lgdiplus -ldwmapi
"$host-strip" "$work/vlccraft-airplay-pin.exe"

# What playbin needs for the stream the player sends (H.264 and AAC in MPEG-TS),
# the Matroska demuxer for 4K HEVC that the player already encoded,
# the encoders the sender chooses from, and the RTP elements. OpenH264 is left
# out on purpose: it is preferred over x264 when present and is far slower.
plugins="app audioconvert audioparsers audioresample coreelements d3d11 libav
    matroska mpegtsdemux nvcodec playback rtp rtponvif typefindfunctions videoconvertscale
    videofilter videoparsersbad videorate volume x264"
out="$work/airplay"
mkdir -p "$out/bin" "$out/lib/gstreamer-1.0"
install -m755 "$work/vlccraft-doubletake.exe" "$work/vlccraft-airplay-pin.exe" "$out/bin/"
queue=("$out/bin/vlccraft-doubletake.exe")
for plugin in $plugins; do
    install -m755 "$runtime/lib/gstreamer-1.0/libgst$plugin.dll" "$out/lib/gstreamer-1.0/"
    queue+=("$out/lib/gstreamer-1.0/libgst$plugin.dll")
done
# Add every runtime library the chosen files import, and their imports.
while [ ${#queue[@]} -gt 0 ]; do
    file=${queue[0]}
    queue=("${queue[@]:1}")
    while read -r name; do
        if [ -f "$runtime/bin/$name" ] && [ ! -f "$out/bin/$name" ]; then
            install -m755 "$runtime/bin/$name" "$out/bin/"
            queue+=("$out/bin/$name")
        fi
    done < <("$host-objdump" -p "$file" | sed -n 's/.*DLL Name: //p' | tr -d '\r')
done
find "$out" -name '*.dll' -exec "$host-strip" --strip-unneeded {} +

licenses="$dest/licenses/airplay-video"
rm -rf "$dest/airplay" "$licenses"
mkdir -p "$licenses"
cp -r "$out" "$dest/airplay"
install -m644 LICENSE "$licenses/doubletake-LICENSE.txt"
install -m644 COPYING.GPL "$licenses/doubletake-COPYING.GPL.txt"
install -m644 "$base/COPYING" "$licenses/pin-dialog-COPYING.txt"
install -m644 "$base/WINDOWS-NOTICE.txt" "$licenses/NOTICE.txt"
echo "AirPlay video sender installed in $dest/airplay"
