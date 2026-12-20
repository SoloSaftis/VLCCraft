#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Check an installed VLCCraft on Linux in one go.
#
#   check-vlccraft.sh [--full] [--keep-logs] [PREFIX]
#
# PREFIX is the folder with the vlccraft launcher (/opt/vlccraft,
# ~/.local/opt/vlccraft or an extracted archive). Without it the script uses the
# installation it belongs to, then ~/.local/opt/vlccraft, then /opt/vlccraft.
#
# By default every check runs without a window, in a temporary profile, and
# takes about three minutes. --full also runs the long playback scenarios, which
# open the player window for several minutes; leave the computer alone while
# they run. Nothing is sent over the network and no settings are changed.
set -uo pipefail

full=0 keep=0 prefix=
for arg in "$@"; do
    case "$arg" in
        --full) full=1 ;;
        --keep-logs) keep=1 ;;
        -h|--help) sed -n '3,15p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        -*) echo "Unknown option $arg (see --help)" >&2; exit 2 ;;
        *) prefix=$arg ;;
    esac
done

tools=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
is_prefix() { [[ -x "$1/vlccraft" && -x "$1/bin/vlccraft" ]]; }
if [[ -z $prefix ]]; then
    for candidate in "$tools/../../.." "$HOME/.local/opt/vlccraft" /opt/vlccraft; do
        if is_prefix "$candidate"; then prefix=$candidate; break; fi
    done
fi
if [[ -z $prefix ]] || ! is_prefix "$prefix"; then
    echo "No VLCCraft installation found${prefix:+ in $prefix}. Pass the folder that holds the vlccraft launcher." >&2
    exit 2
fi
prefix=$(cd "$prefix" && pwd)

logs=$(mktemp -d "${TMPDIR:-/tmp}/vlccraft-check.XXXXXX")
cleanup() { if [[ $keep == 0 && $failed == 0 ]]; then rm -rf "$logs"; fi; }
failed=0 passed=0 skipped=0
trap cleanup EXIT

have() { command -v "$1" >/dev/null 2>&1; }
if [[ -t 1 ]]; then
    progress() { printf '%-6s %s\r' '....' "$1"; }
    result() { printf '\r\033[K%-6s %-22s %s\n' "$1" "$2" "$3"; }
else
    progress() { :; }
    result() { printf '%-6s %-22s %s\n' "$1" "$2" "$3"; }
fi
skip() { skipped=$((skipped + 1)); result SKIP "$1" "$2"; }
run() {
    local name=$1 log="$logs/$1.log"; shift
    progress "$name"
    if "$@" >"$log" 2>&1; then
        passed=$((passed + 1)); result PASS "$name" ""
    else
        failed=$((failed + 1)); result FAIL "$name" "see $log"
    fi
}

echo "Checking $("$prefix/vlccraft" --version 2>/dev/null | head -1 || echo VLCCraft) in $prefix"
echo

# Qt starts without showing a window.
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software

if have python3 && have ffmpeg; then
    run player python3 "$tools/check-installed-player.py" "$prefix/vlccraft" --gui --gui-runs 1 --diagnostics-dir "$logs/player"
else
    skip player "needs python3 and ffmpeg"
fi

if [[ ! -x $prefix/lib/vlc/vlccraft-airplay2 ]]; then
    skip airplay "AirPlay is not part of this installation"
elif ! have ffmpeg || ! have ffprobe; then
    skip airplay "needs ffmpeg and ffprobe"
else
    run airplay-audio bash "$tools/airplay/check-audio-stream.sh" "$prefix"
    run airplay-video bash "$tools/airplay/check-video-stream.sh" "$prefix"
    run airplay-repeat bash "$tools/airplay/check-repeat-playback.sh" "$prefix"
fi

# DLNA casting against a stand-in renderer on this computer.
if ! have ffmpeg || ! have ffprobe || ! have python3; then
    skip dlna "needs python3, ffmpeg and ffprobe"
else
    dlna() {
        local out
        out=$(bash "$tools/dlna/check-dlna-stream.sh" "$prefix" 2>&1); local rc=$?
        printf '%s\n' "$out"
        return $rc
    }
    run dlna dlna
fi

probe=$prefix/libexec/vlc/videosr/probe.py
if [[ -f $probe ]] && have python3; then
    if [[ $(python3 "$probe" 2>/dev/null) == 1 ]]; then
        result INFO "amd-videosr" "verified on this PC"
    else
        result INFO "amd-videosr" "not set up (optional, see the release notes)"
    fi
fi

if [[ $full == 0 ]]; then
    skip playback-scenarios "add --full (opens the player window for several minutes)"
elif ! have node || ! have ffmpeg; then
    skip playback-scenarios "needs node 22+ and ffmpeg"
elif [[ -z ${WAYLAND_DISPLAY:-}${DISPLAY:-} ]]; then
    skip playback-scenarios "needs a desktop session"
else
    clips=$logs/clips
    mkdir -p "$clips"
    make_clip() {  # name seconds size rate video-options...
        local name=$1 seconds=$2 size=$3 rate=$4; shift 4
        ffmpeg -nostdin -v error -y -f lavfi -i "testsrc2=size=$size:rate=$rate" \
            -f lavfi -i "sine=frequency=440:sample_rate=48000" -t "$seconds" "$@" -c:a aac "$clips/$name"
    }
    progress "making test clips"
    if make_clip film1080p24.mp4 30 1920x1080 24 -c:v libx264 -preset veryfast -pix_fmt yuv420p &&
       make_clip long1080p24.mp4 90 1920x1080 24 -c:v libx264 -preset veryfast -pix_fmt yuv420p &&
       make_clip h264_1920x800.mkv 30 1920x800 24 -c:v libx264 -preset veryfast -pix_fmt yuv420p &&
       make_clip hevc10_1080p24.mp4 30 1920x1080 24 -c:v libx265 -preset ultrafast -pix_fmt yuv420p10le -tag:v hvc1 &&
       make_clip hdr10_1080p24.mp4 30 1920x1080 24 -c:v libx265 -preset ultrafast -pix_fmt yuv420p10le -tag:v hvc1 \
           -color_primaries bt2020 -color_trc smpte2084 -colorspace bt2020nc \
           -x265-params "hdr10=1:colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc:master-display=G(13250,34500)B(7500,3000)R(34000,16000)WP(15635,16450)L(10000000,1):max-cll=1000,400" &&
       make_clip film720p24.mp4 30 1280x720 24 -c:v libx264 -preset veryfast -pix_fmt yuv420p &&
       make_clip mpeg2_1080i25.ts 30 1920x1080 25 -c:v mpeg2video -flags +ildct+ilme -b:v 8M &&
       make_clip film1080p60.mp4 30 1920x1080 60 -c:v libx264 -preset veryfast -pix_fmt yuv420p \
       2>"$logs/clips.log"; then
        unset QT_QPA_PLATFORM QT_QUICK_BACKEND
        for scenario in files controls; do
            run "playback-$scenario" node "$tools/check-playback-stability.cjs" --player "$prefix/vlccraft" \
                --clips "$clips" --log "$logs/playback-$scenario.player.log" --arg --no-qt-privacy-ask "$scenario"
        done
    else
        failed=$((failed + 1)); result FAIL "test clips" "see $logs/clips.log"
    fi
fi

echo
echo "$passed passed, $failed failed, $skipped skipped."
if [[ $failed -gt 0 || $keep == 1 ]]; then echo "Logs: $logs"; fi
cat <<'EOF'

Checks that need your disc, your logs or extra hardware are described in
tools/README.md (Blu-ray episode names, HDR and Blu-ray logs on Windows,
upscaling quality and timing, AMD VideoSR support).
EOF
[[ $failed == 0 ]]
