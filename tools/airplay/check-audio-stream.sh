#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Verify the plugin and PCM path with a local stand-in, without a network session.
set -eu
prefix=${1:?Pass an installed Linux prefix}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export VLC_LIB_PATH="$work"
export LD_LIBRARY_PATH="$prefix/lib:$prefix/lib/vlc"
export XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache"
export XDG_DATA_HOME="$work/data"
ln -s "$prefix/lib/vlc/plugins" "$work/plugins"
cat > "$work/vlccraft-airplay2" <<'SINK'
#!/bin/sh
test "$1" = 127.0.0.1 && test "$2" = 7000 || exit 3
if test -f "$VLC_LIB_PATH/reject"; then cat "$VLC_LIB_PATH/reject"; exit 1; fi
echo READY
cat > "$VLC_LIB_PATH/result.pcm"
SINK
chmod 700 "$work/vlccraft-airplay2"
ffmpeg -nostdin -loglevel error -f lavfi -i sine=frequency=440:duration=3:sample_rate=48000 "$work/tone.flac"
play_tone() {
    timeout -k 2 12 "$prefix/bin/vlccraft" --no-one-instance -I dummy --play-and-exit \
      --sout '#airplay2{ip=127.0.0.1,port=7000}' -vv "$work/tone.flac"
}
play_tone > "$work/success.log" 2>&1
grep -q 'AirPlay 2 audio session ready' "$work/success.log"
python3 - "$work/result.pcm" <<'PY'
import struct, sys
with open(sys.argv[1], "rb") as f:
    samples = list(struct.iter_unpack("<hh", f.read()))
assert abs(len(samples) - 3 * 44100) < 1024
assert max(abs(l) for l, r in samples) > 100
assert max(abs(l - r) for l, r in samples) <= 2
PY
rm "$work/result.pcm"
check_failure() {
    echo "$1" > "$work/reject"
    play_tone > "$work/failure.log" 2>&1 || test "$?" -eq 1
    grep -q "$2" "$work/failure.log"
    test ! -f "$work/result.pcm"
}
check_failure ERROR 'receiver did not confirm'
check_failure 'CONN!' 'control port unavailable'
check_failure 'AUTH!' 'authentication failed'
check_failure 'BIND!' 'free local UDP ports'
check_failure SETUP 'media setup failed'
check_failure AUDIO 'audio setup failed'
echo 'Stereo resampling and receiver rejection passed'
