#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Usage: test-gui-matrix.sh /path/to/configured/build /new/log/directory
set -euo pipefail
build=$(realpath "${1:?configured build directory}")
root=$(realpath "$(dirname "$0")/../../../..")
qt="$build/modules/gui/qt"
tests="$root/modules/gui/qt/tests"
logs=$(realpath -m "${2:?new directory for logs}")
mkdir "$logs"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
export XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" XDG_DATA_HOME="$work/data"
unset DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS
failures=0
run() {
    local name=$1 rc=0
    shift
    timeout -k 10 600 "$@" >"$logs/$name.log" 2>&1 || rc=$?
    if grep -Eq '^FAIL!|^QFATAL|^Totals: .* [1-9][0-9]* failed' "$logs/$name.log"; then
        if ((rc == 0)); then rc=1; fi
    fi
    if [[ $name == qml-* ]] && ! grep -Eq '^Totals: [1-9][0-9]* passed, 0 failed' "$logs/$name.log"; then
        if ((rc == 0)); then rc=1; fi
    fi
    printf '%s exit=%d\n' "$name" "$rc" | tee -a "$logs/results"
    if ((rc != 0)); then failures=$((failures+1)); fi
}
run actions node --test "$tests/test_linux_disc.mjs" "$tests/test_player_actions.mjs"
for test in test_video_window_geometry test_viewblockingrectangle test_lyric_timeline; do
    run "$test" "$qt/$test"
done
run blur env VLC_TEST_GRAPHICS_API=software "$qt/test_backdrop_blur"
# Start a fresh process for each locale and scale. The first pass uses
# the caller's locale including per-category overrides from KDE.
for language in system en_US.UTF-8 nb_NO.UTF-8; do
    locale_args=()
    if [[ $language != system ]]; then
        if ! LC_ALL="$language" locale charmap 2>/dev/null | grep -qi '^UTF-8$'; then
            echo "Missing locale $language" >&2
            failures=$((failures+1))
            continue
        fi
        locale_args=("LC_ALL=$language")
    fi
    for scale in 1 1.25 1.5 2; do
        run "qml-$language-$scale" env "${locale_args[@]}" QT_SCALE_FACTOR="$scale" \
            "$qt/qml_test" -input "$tests"
    done
done
exit "$failures"
