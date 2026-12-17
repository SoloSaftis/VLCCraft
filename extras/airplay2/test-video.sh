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
# A mock sender reports a negotiated HEVC stream back on the stats socket.
printf '3840 2160 true 2 12000 9560 240 quality' >&3
cat >"$VLC_LIB_PATH/result.ts"
SINK
chmod 700 "$work/vlccraft-airplay-video"
check_video() {
    local video=$1 audio=$2 extension=$3
    rm -f "$work/result.ts"
    ffmpeg -y -nostdin -loglevel error -f lavfi -i testsrc2=size=640x360:duration=3 \
        -f lavfi -i sine=frequency=440:duration=3 -c:v "$video" -c:a "$audio" "$work/clip.$extension"
    timeout -k 2 16 "$prefix/bin/vlccraft" --no-one-instance -I dummy --play-and-exit \
        --no-media-library --no-sout-all --sout '#airplayvideo{ip=127.0.0.1,port=7000}' "$work/clip.$extension"
    streams=$(ffprobe -v error -show_entries stream=codec_name,channels -of csv=p=0 "$work/result.ts")
    grep -q '^h264' <<<"$streams"
    grep -q '^aac,2' <<<"$streams"
    echo "$video + $audio in $extension passed as H.264 + stereo AAC to the media-only helper"
}
check_video libx264 aac mp4
check_video mpeg2video ac3 mkv
check_video libvpx-vp9 libopus webm
check_video mpeg4 flac mkv
