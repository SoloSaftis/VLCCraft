#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Optional, local build of the separate media sender. No system service.
set -euo pipefail
base=$(cd "$(dirname "$0")" && pwd)
prefix=${1:?Pass the VLCCraft install prefix}
test -d "$prefix/lib/vlc/plugins"
command -v zenity >/dev/null
command -v go >/dev/null
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
curl --fail --silent --show-error --location --proto '=https' \
    https://codeload.github.com/omarroth/doubletake/tar.gz/refs/tags/v0.7.0 -o sender.tar.gz
echo '70d98c7ee0f5a57351dd2207fc76db27a89db159dbb34f5ab337b4788409382d  sender.tar.gz' | sha256sum -c -
tar -xzf sender.tar.gz --no-same-owner
cd doubletake-0.7.0
patch -p1 < "$base/doubletake.patch"
cp "$base/dialog_test.go" cmd/doubletake/vlccraft_dialog_test.go
go test -tags fdk_aac ./cmd/doubletake -run '^TestVLCCraft'
make doubletake VERSION=v0.7.0-vlccraft
c++ -std=c++17 -fPIC -O2 "$base/pin-dialog.cpp" -o pin-dialog $(pkg-config --cflags --libs Qt6Widgets)
c++ -std=c++17 -fPIC "$base/test-pin-dialog.cpp" -o test-pin-dialog $(pkg-config --cflags --libs Qt6Widgets Qt6Test)
QT_QPA_PLATFORM=offscreen ./test-pin-dialog
dest="$prefix/lib/vlc"
if pkg-config --exists libplacebo && command -v cc >/dev/null; then
    headers="$base/../../modules/video_output"
    test -d "$base/weights" && headers="$base/weights"
    cc -O2 -I"$headers" $(pkg-config --cflags libplacebo) "$base/export-shader.c" -o export-shader
    for mode in balanced quality; do
        ./export-shader "$mode" > "$mode.hook"
        install -m644 "$mode.hook" "$dest/$mode.hook.new"
        mv -f "$dest/$mode.hook.new" "$dest/$mode.hook"
    done
fi
install -m755 pin-dialog "$dest/vlccraft-airplay-pin.new"
mv -f "$dest/vlccraft-airplay-pin.new" "$dest/vlccraft-airplay-pin"
install -m755 bin/doubletake "$dest/vlccraft-doubletake.new"
mv -f "$dest/vlccraft-doubletake.new" "$dest/vlccraft-doubletake"
install -m755 "$base/video-helper" "$dest/vlccraft-airplay-video.new"
mv -f "$dest/vlccraft-airplay-video.new" "$dest/vlccraft-airplay-video"
install -Dm644 LICENSE "$prefix/share/vlccraft/doubletake/LICENSE"
install -Dm644 COPYING.GPL "$prefix/share/vlccraft/doubletake/COPYING.GPL"
