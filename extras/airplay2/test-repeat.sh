#!/bin/bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Exercise real playlist repeats with a local capture in place of the TV.
set -euo pipefail
prefix=$(realpath "${1:?Pass the installed prefix}")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export VLC_LIB_PATH="$work" LD_LIBRARY_PATH="$prefix/lib:$prefix/lib/vlc"
export XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" XDG_DATA_HOME="$work/data"
cd "$work"
ln -s "$prefix/lib/vlc/plugins" plugins
cat >vlccraft-airplay-video <<'SH'
#!/bin/sh
test "$1" = 127.0.0.1 || exit 1
echo start >>events
cat >>capture
SH
printf '#!/bin/sh\necho "8000 320 test 6400 0 0 0"\n' >cast-preflight
chmod 700 cast-preflight vlccraft-airplay-video
ffmpeg -nostdin -loglevel error -f lavfi -i testsrc2=size=640x360:rate=24 \
    -f lavfi -i sine=frequency=300:sample_rate=48000 -t 3 -c:v libx264 \
    -preset ultrafast -g 12 -threads 3 -c:a aac clip.mp4
# Stop via the remote control interface after three passes.
status=0
mkfifo commands
exec 4<>commands
timeout -k 3 20 "$prefix/bin/vlccraft" -I rc --rc-fake-tty -vv --no-one-instance \
    --no-media-library --repeat --sout-keep --sout='#airplayvideo{ip=127.0.0.1,port=7000}' \
    "$PWD/clip.mp4" <&4 >log 2>&1 &
pid=$!
for n in {1..150}; do
    if [[ -f log && $(grep -c "EOF reached" log) -ge 3 ]]; then break; fi
    sleep 0.1
done
echo quit >&4
wait "$pid" || status=$?
if [[ $status != 0 || $(grep -c 'EOF reached' log) -lt 3 || $(wc -l <events) != 1 ]]; then
    tail -30 log
    exit 1
fi
for track in v:0 a:0; do
    ffprobe -v quiet -select_streams "$track" -show_entries packet=pts_time \
        -of csv=p=0 capture | awk -F, -v track="$track" '
        $1 ~ /^[0-9.]+$/ {
            if ($1 + 0 < last) { print track, "timestamp reversed", last, $1; failed=1 }
            last=$1+0
        }
        END { print track, "last timestamp", last; exit (failed || last < 8) }'
done
