#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Exercise the actual plugin and muxer without contacting a receiver.
set -euo pipefail
prefix=${1:?Pass an installed VLCCraft prefix}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export VLC_LIB_PATH="$work" LD_LIBRARY_PATH="$prefix/lib:$prefix/lib/vlc"
export XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" XDG_DATA_HOME="$work/data"
ln -s "$prefix/lib/vlc/plugins" "$work/plugins"
cat >"$work/vlccraft-airplay-video" <<'SINK'
#!/bin/sh
test "$1" = 127.0.0.1 && test "$2" = 7000 || exit 1
cat >"$VLC_LIB_PATH/result.ts"
SINK
chmod 700 "$work/vlccraft-airplay-video"
ffmpeg -nostdin -loglevel error -f lavfi -i testsrc2=size=640x360:duration=4 \
    -f lavfi -i sine=frequency=440:duration=4 -c:v libx264 -c:a aac "$work/clip.mp4"
timeout -k 2 16 "$prefix/bin/vlccraft" --no-one-instance -I dummy --play-and-exit \
    --no-media-library --no-sout-all --sout '#airplayvideo{ip=127.0.0.1,port=7000}' "$work/clip.mp4"
streams=$(ffprobe -v error -show_entries stream=codec_name,channels -of csv=p=0 "$work/result.ts")
grep -q '^h264' <<<"$streams"
grep -q '^aac,2' <<<"$streams"
echo 'AirPlay renderer passed H.264 + stereo AAC to the media-only helper'
