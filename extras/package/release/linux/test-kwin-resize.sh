#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Usage: test-kwin-resize.sh /absolute/path/to/vlccraft [rounds]
# Exercise a private nested Wayland compositor. Never use the desktop bus.
set -euo pipefail
if [[ ${1:-} != --private ]]; then
    player=$(realpath "${1:?provide player executable}")
    rounds=${2:-3}
    [[ $rounds =~ ^[1-9][0-9]*$ && -x $player ]]
    work=$(mktemp -d)
    trap 'rm -rf -- "$work"' EXIT
    c++ -std=c++17 "$(dirname "$0")/test-kwin-click.cpp" \
        $(pkg-config --libs --cflags KWaylandClient wayland-client Qt6Gui) -o "$work/double-click"
    ffmpeg -nostdin -v error -f lavfi -i testsrc2=size=640x360:rate=24 \
        -f lavfi -i sine=sample_rate=48000 -t 35 -c:v libx264 -threads 4 -c:a aac "$work/movie.mp4"
    env -u DBUS_SESSION_BUS_ADDRESS -u DISPLAY -u WAYLAND_DISPLAY -u SESSION_MANAGER \
        dbus-run-session -- bash "$(realpath "$0")" --private "$work" "$player" "$rounds"
    exit
fi
cd "$2"
[[ -x ./double-click && -f movie.mp4 ]]
export XDG_CONFIG_HOME=$PWD/config XDG_CACHE_HOME=$PWD/cache XDG_DATA_HOME=$PWD/data
export XDG_RUNTIME_DIR=$PWD/runtime QT_QPA_PLATFORM=wayland XDG_CURRENT_DESKTOP=KDE
mkdir -m700 "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
export WAYLAND_DISPLAY=test-vlccraft
kwin_wayland --virtual --no-lockscreen --width 1600 --height 900 --socket "$WAYLAND_DISPLAY" >kwin.log 2>&1 &
kwin=$!
cleanup() {
    if [[ $? != 0 ]]; then tail -n 12 player.log kwin.log || true; fi
    for p in ${player:-} ${monitor:-} "$kwin"; do kill "$p" 2>/dev/null || :; done
}
trap cleanup EXIT
for i in {1..100}; do [[ -S runtime/test-vlccraft ]] && break; sleep .1; done
[[ -S runtime/test-vlccraft ]]
"$3" -I qt -vv --no-one-instance --no-media-library --no-qt-privacy-ask \
    --aout=dummy --vout=pl --repeat "$PWD/movie.mp4" >player.log 2>&1 &
player=$!
bus() {
    timeout 4 busctl --user -- "$1" org.mpris.MediaPlayer2.vlccraft \
        /org/mpris/MediaPlayer2 org.mpris.MediaPlayer2.Player "${@:2}"
}
for i in {1..150}; do
    kill -0 "$player"
    if [[ $(bus get-property PlaybackStatus 2>/dev/null || :) == 's "Playing"' ]]; then break; fi
    sleep .2
done
[[ $(bus get-property PlaybackStatus) == 's "Playing"' ]]
dbus-monitor --session "interface='local.vlccraft.Test'" >events 2>/dev/null &
monitor=$!
sleep 2
serial=0
script() {
    local name=test$((++serial)) id
    cat >"$name.js" <<JS
const w = workspace.windowList().find(x => x.pid === $player);
function send(value) {
    callDBus("local.vlccraft.Test", "/test", "local.vlccraft.Test", "Result", "$name " + value);
}
$1
JS
    id=$(qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$PWD/$name.js" "$name")
    qdbus6 org.kde.KWin "/Scripting/Script$id" org.kde.kwin.Script.run
    if [[ -n ${2:-} ]]; then
        for ((tick=0; tick<${3:-30}; tick++)); do
            kill -0 "$player"
            grep -Fq "$name $2" events && return 0
            sleep .1
        done
        echo "No response for $name, expected $2" >&2
        return 1
    fi
}
toggle() {
    ./double-click
    sleep .65
    script 'send(String(w.fullScreen));' "$1"
}
for ((round=1; round<=$4; round++)); do
    bus call Pause
    sleep .25
    [[ $(bus get-property PlaybackStatus) == 's "Paused"' ]]
    bus call Play
    sleep .4
    bus call Seek x 5000000
    sleep .4
    bus call Seek x -4000000
    script 'w.setMaximize(false,false);'
    sleep .6
    toggle true; toggle false
    script '
        let i = 0;
        const timer = new QTimer();
        timer.interval = 250;
        timer.timeout.connect(function() {
            const f = w.frameGeometry;
            if (i === 48) { timer.stop(); send("done"); return; }
            switch(i++ % 4) {
            case 0: w.setMaximize(true,true); break;
            case 1: w.setMaximize(false,false); break;
            case 2: f.width=760+2*i; f.height=510+i; w.frameGeometry=f; break;
            case 3: f.x=230+i; f.y=150+i; w.frameGeometry=f; break;
            }
        });
        timer.start();' done 180
    script 'w.setMaximize(true,true);'
    sleep .6
    toggle true; toggle false
    [[ $(bus get-property PlaybackStatus) == 's "Playing"' ]]
    echo "Round $round passed at $(bus get-property Position)"
done
busctl --user call org.mpris.MediaPlayer2.vlccraft /org/mpris/MediaPlayer2 org.mpris.MediaPlayer2 Quit
wait "$player"
unset player
if grep -E 'Cannot queue arguments|Wayland connection experienced a fatal error|no release point' player.log; then exit 1; fi
