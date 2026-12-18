#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Usage: playback-soak.sh INSTALL_PREFIX [seconds] >cycles.log
set -euo pipefail
r=$(realpath "${1:?provide a VLCCraft installation prefix}")
seconds=${2:-7260}
[[ $seconds =~ ^[1-9][0-9]*$ ]] || exit 2
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cc -Wall -Wextra -O2 -I"$r/include" "$(dirname "$0")/playback-soak.c" \
    -L"$r/lib" -Wl,-rpath-link,"$r/lib:$r/lib/vlc" -lvlc -o "$work/test"
cd "$work"
generate() {
    local duration=$1 size=$2 fps=$3
    shift 3
    ffmpeg -nostdin -v error -f lavfi -i "testsrc2=size=$size:rate=$fps" \
        -f lavfi -i sine=sample_rate=48000 -t "$duration" -threads 4 "$@"
}
generate 35 640x360 24 -c:v libx264 -preset fast -c:a aac avc.mp4
generate 6 3840x2160 24000/1001 -c:v libx265 -pix_fmt yuv420p10le -preset ultrafast \
    -x265-params pools=4:log-level=error -color_primaries bt2020 -color_trc smpte2084 \
    -colorspace bt2020nc -c:a truehd -ac 2 -strict -2 hdr.mkv
generate 10 720x576 24 -c:v mpeg2video -c:a ac3 dvd.ts
generate 12 640x360 24 -c:v libvpx-vp9 -deadline realtime -c:a libopus vp9.webm
ffmpeg -nostdin -v error -f lavfi -i sine=sample_rate=48000 -t 15 -c:a flac audio.flac
export LD_LIBRARY_PATH="$r/lib:$r/lib/vlc" VLC_LIB_PATH="$r/lib/vlc"
export XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" XDG_DATA_HOME="$work/data"
timeout -k 5 "$((seconds+100))" ./test "$seconds" "$work"/{avc.mp4,hdr.mkv,dvd.ts,vp9.webm,audio.flac}
