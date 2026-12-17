#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Opt-in Linux regression for a changing HEVC picture through adjust + VA-API.
# Requires radeonsi, KWin, Xwayland, openbox, dbus-run-session and ffmpeg
# with libx265 and x11grab. No media argument generates a 720x1280 fixture.
# Usage: VLCCRAFT=/path/to/launcher ./test_vaapi_adjust.sh [moving-video.mp4]
set -euo pipefail
umask 077
player=$(command -v "${VLCCRAFT:-vlccraft}")
player=$(realpath "$player")
if (( $# > 1 )); then echo "Expected at most one video path" >&2; exit 2; fi
for dep in kwin_wayland Xwayland openbox dbus-run-session ffmpeg timeout; do
    command -v "$dep" >/dev/null || { echo "Missing $dep" >&2; exit 77; }
done
work=$(mktemp -d)
cleanup() {
    if [[ -d "$work" ]]; then
        find "$work" -depth -delete
    fi
}
trap cleanup EXIT
if (( $# )); then
    test -f "$1"
    ln -s "$(realpath "$1")" "$work/input.mp4"
else
    ffmpeg -loglevel error -f lavfi -i 'testsrc2=size=720x1280:rate=30,hue=H=2*PI*t/3' \
        -t 9 -pix_fmt yuv420p -c:v libx265 -preset ultrafast -x265-params log-level=error \
        "$work/input.mp4"
fi

# Use private display servers and temporary settings exclusively. Capture
# hashes of a small central area, away from moving control overlays.
cd "$work"
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET XAUTHORITY
export XDG_RUNTIME_DIR="$work" XDG_CONFIG_HOME="$work/config" \
       XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache" XDG_STATE_HOME="$work/state"
mkdir -p config/vlccraft config/xdg-desktop-portal data cache state
# The private bus has no desktop session or keyring to serve portal requests.
export XDG_CURRENT_DESKTOP=VLCCraftTest
printf '[preferred]\ndefault=none\n' >config/xdg-desktop-portal/portals.conf
printf 'qt-privacy-ask=0\n' > config/vlccraft/vlcrc
printf '[video]\nupscaleEnabled=true\nupscaleMethod=auto\nlowResNeural2x=true\n' >config/vlccraft/vlc-qt-interface.conf
export player
dbus-run-session -- bash -eu <<'SESSION'
set -o pipefail
pids=()
stop() {
    for p in "${pids[@]}"; do kill -TERM "$p" 2>/dev/null || :; done
    wait || :
}
trap stop EXIT
ready() {
    for i in {1..100}; do
        kill -0 "$1" || return 1
        if [[ -S "$2" || -s "$2" ]]; then return 0; fi
        sleep 0.1
    done
    echo "Timed out starting private display" >&2
    return 1
}
kwin_wayland --virtual --width 3840 --height 2160 --socket outer --no-lockscreen >outer.log 2>&1 &
pids+=("$!")
ready "$!" outer
WAYLAND_DISPLAY=outer Xwayland -displayfd 3 -nolisten tcp -noreset -geometry 3840x2160 3>display >x.log 2>&1 &
xp=$!
pids+=("$xp")
ready "$xp" display
read -r number <display
[[ "$number" =~ ^[0-9]+$ ]]
DISPLAY=:$number openbox --sm-disable >wm.log 2>&1 &
pids+=("$!")
DISPLAY=:$number kwin_wayland --x11-display ":$number" --width 3840 --height 2160 \
    --scale 1.45 --socket inner --no-lockscreen >inner.log 2>&1 &
pids+=("$!")
ready "$!" inner
for mode in windowed fullscreen; do
    kill -0 "$xp"
    WAYLAND_DISPLAY=inner QT_QPA_PLATFORM=wayland timeout 25 "$player" \
        --no-one-instance --no-media-library --play-and-exit --stop-time=8 \
        --vout=pl --aout=dummy --video-filter=adjust -vv \
        "$([[ "$mode" == windowed ]] && echo --no-fullscreen || echo --fullscreen)" \
        "$PWD/input.mp4" >player.log 2>&1 &
    pid=$!
    sleep 2
    kill -0 "$xp"
    kill -0 "$pid"
    ffmpeg -v error -f x11grab -framerate 6 -draw_mouse 0 -video_size 3840x2160 \
        -i ":$number" -t 5 -vf 'crop=300:300,scale=40:40' -f framemd5 - >frames
    wait "$pid"
    grep -aq 'Using explicit NV12 upload on radeonsi' player.log || {
        echo "Expected filtered radeonsi upload was not exercised" >&2
        exit 1
    }
    awk -v mode="$mode" '!/^#/ { seen[$NF]++; n++ }
        END { printf "%s: %d unique hashes in %d samples\n", mode, length(seen), n
              exit !(n >= 25 && length(seen) >= 20) }' frames
done
SESSION
