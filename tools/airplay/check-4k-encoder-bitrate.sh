#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test a real VAAPI encoder with an isolated local receiver. No TV or disc.
set -euo pipefail
umask 077
prefix=$(realpath "${1:?Pass an installed Linux prefix}")
input=$(realpath "${2:?Pass a 54-second 24000/1001 fps UHD fixture with audio}")
test -f "$input"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export VLC_LIB_PATH="$work" LD_LIBRARY_PATH="$prefix/lib:$prefix/lib/vlc"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export VLCCRAFT_AIRPLAY_VAAPI_TEST=1
cd "$work"
ln -s "$prefix/lib/vlc/plugins" plugins
cat >cast-preflight <<'SH'
#!/bin/sh
echo '78000 320 fixture 64000 0 80'
SH
cat >vlccraft-airplay-video <<'PY'
#!/usr/bin/python3
import os
import socket
import sys
import time

assert sys.argv[1:] == ["127.0.0.1", "7000", "64000", "native"]
sock = socket.socket(fileno=3)
start = time.monotonic()
count = 0
with open("capture.mkv", "wb") as capture:
    while data := os.read(0, 65536):
        capture.write(data)
        # Bound producer speed so the encoder sees multiple delivery windows.
        time.sleep(len(data) / 22000000)
        if time.monotonic() - start >= 1:
            fps = 150 if count < 3 else 240
            sock.send(f"3840 2160 true 2 64000 38000 {fps}".encode())
            start = time.monotonic()
            count += 1
PY
chmod 700 cast-preflight vlccraft-airplay-video
timeout -k 3 120 "$prefix/bin/vlccraft" -I dummy -vv --no-one-instance \
    --no-media-library --play-and-exit --no-sout-all \
    --sout '#airplayvideo{ip=127.0.0.1,port=7000}' "$input" >player.log 2>&1 || {
    tail -20 player.log >&2
    exit 1
}
grep 'Cast VAAPI target' player.log
grep -q 'Cast VAAPI target 64000 -> 48000 kbps' player.log
grep -q 'Cast VAAPI target 48000 -> 52000 kbps' player.log
ffmpeg -nostdin -v error -xerror -i capture.mkv -map 0:v:0 -f null -
frames=$(ffprobe -v error -select_streams v:0 -count_packets -show_entries stream=nb_read_packets -of csv=p=0 "$input")
ffprobe -v error -select_streams v:0 -show_entries packet=pts_time -of csv=p=0 capture.mkv |
    awk -v frames="$frames" '
        NR > 1 && ($1 - last < .040 || $1 - last > .043) {bad++}
        {last=$1}
        END {print NR " frames, " (bad+0) " timestamp gaps"; exit (NR != frames || bad > 0)}'
