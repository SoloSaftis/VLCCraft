#!/usr/bin/env bash
# Check DLNA casting end to end against a stand-in renderer on this computer.
#
#   check-dlna-stream.sh [PREFIX]
#
# PREFIX is the folder with the vlccraft program (default: found like
# check-vlccraft.sh does). Plays short generated clips to
# dlna-test-renderer.py and checks what a TV would get: the stream format,
# the DLNA headers, the title, delivery at playback speed, pause and resume,
# audio-only receivers, and conversion to the formats every DLNA certified
# device must play. Needs ffmpeg, ffprobe and python3. Nothing leaves this
# computer. Prints one PASS or FAIL line per check; exits 1 on any FAIL.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
prefix=${1:-}
if [[ -z $prefix ]]; then
    for p in "$here/../../../.." "$HOME/.local/opt/vlccraft" /opt/vlccraft; do
        [[ -x $p/vlccraft ]] && { prefix=$(cd "$p" && pwd); break; }
    done
fi
[[ -x ${prefix:-}/vlccraft ]] || { echo "vlccraft not found; pass its folder" >&2; exit 2; }
for tool in ffmpeg ffprobe python3; do
    command -v $tool >/dev/null || { echo "$tool is needed" >&2; exit 2; }
done

work=$(mktemp -d); pids=()
trap 'for p in "${pids[@]}"; do kill "$p" 2>/dev/null; done; rm -rf "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" XDG_DATA_HOME="$work/data"
export QT_QPA_PLATFORM=offscreen
failed=0
pass() { printf 'PASS   %-30s %s\n' "$1" "${2:-}"; }
fail() { printf 'FAIL   %-30s %s\n' "$1" "${2:-}"; failed=1; }
skip() { printf 'SKIP   %-30s %s\n' "$1" "${2:-}"; }

clip() {   # clip NAME SECONDS VIDEO-ARGS AUDIO-ARGS
    ffmpeg -nostdin -v error -f lavfi -i "testsrc2=size=1280x720:rate=25" \
        -f lavfi -i "sine=frequency=440:sample_rate=48000" -t "$2" $3 $4 "$work/$1"
}
clip "Test Clip H264.mp4" 14 "-c:v libx264 -preset ultrafast -pix_fmt yuv420p -g 25" "-c:a aac"
clip "Test Clip VP9.mkv" 10 "-c:v libvpx-vp9 -deadline realtime -cpu-used 8 -b:v 1M" "-c:a libopus"
ffmpeg -nostdin -v error -f lavfi -i "sine=frequency=330:sample_rate=48000" -t 10 -c:a flac "$work/Test Song.flac"

port=49152
run() {   # run KIND CLIP CONTROL-SCRIPT; sets $d to the result folder
    local kind=$1 media=$2 control=$3
    local dir="$work/$kind-$port"
    python3 "$here/dlna-test-renderer.py" $port "$dir" --kind "$kind" & pids+=($!)
    for _ in $(seq 50); do [[ -s $dir/summary.json ]] && break; sleep 0.1; done
    local video=; [[ $kind == audio ]] && video=",no-video"
    # Commands for the player's command line interface go through a pipe
    # that stays open until the player exits.
    mkfifo "$dir/control"
    timeout -k 5 90 env ${numeric:+LC_NUMERIC=$numeric} "$prefix/vlccraft" -I cli --rc-fake-tty -vv --no-one-instance \
        --no-media-library --play-and-exit --demux-filter=dlna_demux \
        --sout-renderer-show-perf-warning=0 \
        --sout "#dlna{ip=127.0.0.1,port=$port,url=http://127.0.0.1:$port/desc.xml,base_url=http://127.0.0.1:$port/$video}" \
        "$work/$media" < "$dir/control" > "$dir/player.log" 2>&1 &
    local player=$!
    exec 3> "$dir/control"
    ( eval "$control" ) >&3
    wait $player
    exec 3>&-
    sleep 2
    kill "${pids[-1]}" 2>/dev/null
    d=$dir; port=$((port + 1))
}

# check NAME DIR CLIP EXPECT-CODECS [pause]
check() {
    local name=$1 dir=$2 media=$3 expect=$4 paused=${5:-}
    python3 - "$dir" "$work/$media" "$expect" "$paused" <<'PY'
import json, subprocess, sys
from pathlib import Path
d, media, expect, paused = Path(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4]
s = json.loads((d / 'summary.json').read_text())
problems = []
raw_pcm = expect == 'pcm_s16be'   # LPCM has no container: read it as raw
def probe(path, what):
    extra = ['-f', 's16be', '-ar', '48000', '-ch_layout', 'stereo'] if raw_pcm and path != Path(media) else []
    r = subprocess.run(['ffprobe', '-v', 'error', *extra, '-show_entries', what, '-of', 'json', str(path)],
                       capture_output=True, text=True)
    return json.loads(r.stdout or '{}')
fetch = max(s['fetches'], key=lambda f: f['bytes'], default=None)
if not fetch or not fetch['bytes']:
    print('FAIL no stream received'); sys.exit()
stream = d / fetch['file']
h = {k.lower(): v for k, v in fetch['headers'].items()}
if h.get('transfermode.dlna.org') != 'Streaming':
    problems.append('no transferMode header')
if 'DLNA.ORG_OP=00' not in h.get('contentfeatures.dlna.org', ''):
    problems.append('contentFeatures missing or offers seeking')
if fetch['head'] != 200:
    problems.append(f'HEAD answered {fetch["head"]}')
if s['title'] != Path(media).stem:
    problems.append(f'title {s["title"]!r}')
codecs = sorted(st['codec_name'] for st in probe(stream, 'stream=codec_name').get('streams', []))
if codecs != sorted(expect.split(',')):
    problems.append(f'streams {codecs}')
length = float(probe(media, 'format=duration')['format']['duration'])
got = (float(probe(stream, 'format=duration').get('format', {}).get('duration', 0) or 0)
       if not raw_pcm else stream.stat().st_size / (48000 * 4))
if got < length - 1.5:
    problems.append(f'{got:.1f} s of {length:.1f} s received')
dec = subprocess.run(['ffmpeg', '-v', 'error', *(['-f', 's16be', '-ar', '48000', '-ch_layout', 'stereo'] if raw_pcm else []),
                      '-i', str(stream), '-f', 'null', '-'],
                     capture_output=True, text=True)
if dec.returncode:
    problems.append('stream does not decode')
spread = (fetch['last_byte'] or 0) - (fetch['first_byte'] or 0)
if spread < 0.5 * length:
    problems.append(f'delivered in {spread:.1f} s, not paced')
actions = [a for _, a in s['actions']]
if paused:
    if 'Pause' not in actions or actions[actions.index('Pause') + 1:].count('Play') < 1:
        problems.append(f'pause not passed on: {actions}')
print(('FAIL ' + '; '.join(problems)) if problems else
      f'PASS {",".join(codecs)}, {got:.1f} s over {spread:.1f} s, {s["protocol_info"].split(":")[3].split(";")[0] if s["protocol_info"] else "?"}')
PY
}

report() {   # report NAME RESULT
    case $2 in PASS*) pass "$1" "${2#PASS }" ;; *) fail "$1" "${2#FAIL }" ;; esac
}

run tv "Test Clip H264.mp4" ":"
# Of the TV's H.264 and AAC profiles, the plain transport stream suits a live
# stream best; the first one listed is a small-picture MP4 profile.
remux=$(check tv "$d" "Test Clip H264.mp4" h264,aac)
[[ $remux == PASS* && $remux != *AVC_TS_MP_HD_AAC_ISO* ]] && remux="FAIL ${remux#PASS }, expected AVC_TS_MP_HD_AAC_ISO"
report dlna-tv-remux "$remux"
run tv "Test Clip H264.mp4" "sleep 5; echo pause; sleep 3; echo pause"
report dlna-pause-resume "$(check tv "$d" "Test Clip H264.mp4" h264,aac pause)"
run tv "Test Clip VP9.mkv" ":"
report dlna-tv-convert "$(check tv "$d" "Test Clip VP9.mkv" aac,h264)"
run audio "Test Clip H264.mp4" ":"
report dlna-audio-receiver "$(check audio "$d" "Test Clip H264.mp4" aac)"
run minimal "Test Clip H264.mp4" ":"
report dlna-minimal-video "$(check minimal "$d" "Test Clip H264.mp4" ac3,mpeg2video)"
run minimal "Test Song.flac" ":"
report dlna-minimal-audio "$(check minimal "$d" "Test Song.flac" pcm_s16be)"

# Conversion must not depend on the system language: FFmpeg reads encoder
# settings with a decimal point, which a decimal-comma locale breaks unless
# the player shields it. Needs such a locale installed on the computer.
numeric=$(locale -a 2>/dev/null | grep -m1 -iE '^(de_DE|nb_NO|fr_FR|es_ES|it_IT|nl_NL|pl_PL|ru_RU|pt_BR|sv_SE)\.utf-?8$' || true)
if [[ -n $numeric ]]; then
    run minimal "Test Clip H264.mp4" ":"
    report dlna-decimal-comma "$(check minimal "$d" "Test Clip H264.mp4" ac3,mpeg2video | sed "s/\$/, LC_NUMERIC=$numeric/")"
else
    skip dlna-decimal-comma "no decimal-comma locale installed"
fi
numeric=

# Seeking gives the renderer a new stream that starts at the new position.
run tv "Test Clip H264.mp4" "sleep 4; echo seek 9"
seek=$(python3 - "$d" <<'PY'
import json, subprocess, sys
from pathlib import Path
d = Path(sys.argv[1]); s = json.loads((d / 'summary.json').read_text())
uris = [a for _, a in s['actions']].count('SetAVTransportURI')
last = [f for f in s['fetches'] if f['bytes']]
if uris < 2 or len(last) < 2:
    print(f'FAIL {uris} stream(s) offered, {len(last)} fetched'); sys.exit()
after = d / last[-1]['file']
# A stream that starts mid-file has no overall duration: measure the span of
# its video packets instead.
r = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v', '-show_entries', 'packet=pts_time',
                    '-of', 'csv=p=0', str(after)], capture_output=True, text=True)
# Older ffprobe ends each line with a comma for packets with side data.
fields = (line.split(',')[0].strip() for line in r.stdout.splitlines())
times = [float(x) for x in fields if x.replace('.', '', 1).isdigit()]
got = max(times) - min(times) if times else 0
print('PASS' if 3.5 <= got <= 6.5 else 'FAIL', f'new stream after the seek: {got:.1f} s (5 s left)')
PY
)
report dlna-seek "$seek"
[[ -n ${DLNA_KEEP:-} ]] && cp -r "$work" "$DLNA_KEEP"
exit $failed
