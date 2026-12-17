#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Experimental Linux media-only AirPlay mirroring via Doubletake 0.7.
set -euo pipefail
umask 077
if [[ $# != 2 ]]; then
    echo "Usage: $0 RECEIVER_IPV4 LOCAL_FILE_OR_BLURAY_DEVICE" >&2
    exit 2
fi
host=$1
source_path=$(realpath -e -- "$2")
[[ $host =~ ^[0-9]{1,3}(\.[0-9]{1,3}){3}$ ]] || exit 2
for octet in ${host//./ }; do
    (( 10#$octet <= 255 )) || exit 2
done
player=${VLCCRAFT_PLAYER:-vlccraft}
sender=${DOUBLETAKE:-doubletake}
command -v "$player" >/dev/null
command -v "$sender" >/dev/null
help=$("$sender" -help 2>&1)
grep -q -- '-video-source string' <<<"$help" || {
    echo 'A Doubletake build supporting media input is required.' >&2
    exit 1
}
options=()
if [[ -b $source_path && $source_path =~ ^/dev/sr[0-9]+$ ]]; then
    exec 8>"${XDG_RUNTIME_DIR:?}/vlccraft-${source_path##*/}.lock"
    flock -n 8 || exit 1
    command -v fuser >/dev/null
    if fuser "$source_path" >/dev/null 2>&1; then
        echo 'Optical drive in use' >&2
        exit 1
    fi
    options+=(--no-bluray-menu)
    source_path="bluray://$source_path"
elif [[ ! -f $source_path ]]; then
    echo 'Expected a regular local file or Blu-ray device' >&2
    exit 2
fi
# Never fall back to capturing a desktop or a system monitor. The explicit
# media source consumes the two selected streams via one anonymous pipe.
args=(-target "$host" -video-source - -video-codec h264 -s 1920x1080@30)
if [[ -n ${DOUBLETAKE_PORT_RANGE:-} ]]; then
    args+=(-port-range "$DOUBLETAKE_PORT_RANGE")
fi
"$player" -I dummy --no-one-instance --no-media-library --play-and-exit \
    --no-sout-all --no-sout-spu --sout \
    '#transcode{vcodec=h264,venc=x264{preset=veryfast,tune=zerolatency},vb=8000,acodec=mp4a,aenc=avcodec{strict=-2},ab=192,channels=2,samplerate=48000}:std{access=file,mux=ts,dst=-}' \
    "${options[@]}" "$source_path" | "$sender" "${args[@]}"
