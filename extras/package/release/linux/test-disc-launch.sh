#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Opt-in test. Supply an idle optical drive and a known episodic disc whose
# labels are available to the offline scanner. Avoid other drive users.
set -euo pipefail
player=$(realpath "${1:?player executable or wrapper}")
drive=$(realpath "${2:?optical block device}")
expected=${3:?expected number of automatic names}
[[ -b $drive && $expected =~ ^[1-9][0-9]*$ ]]
exec 9>"${XDG_RUNTIME_DIR:?}/vlccraft-$(basename "$drive").lock"
flock -n 9
command -v fuser >/dev/null
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
for mode in menus main; do
    url="bluray://$drive"
    if [[ $mode == main ]]; then url+='?play=main'; fi
    if fuser "$drive" 2>/dev/null; then echo 'Drive busy' >&2; exit 1; fi
    log="$work/$mode.log"
    timeout -k 10 120 "$player" -I dummy -vv --no-one-instance --no-media-library \
        --no-metadata-network-access --aout=dummy --vout=dummy --bluray-menu \
        --play-and-exit --run-time=40 "$url" >"$log" 2>&1 || {
        echo "$mode failed to finish" >&2; exit 1; }
    if [[ $mode == main ]]; then
        grep -q 'Blu-ray main title scan:' "$log"
    elif grep -q 'Blu-ray main title scan:' "$log"; then
        echo 'Menu open fell back to direct playback' >&2; exit 1
    fi
    grep -q 'Started background title lookup' "$log"
    grep -q "Applied $expected automatic playlist names" "$log"
    echo "$mode passed with $expected automatic names"
done
