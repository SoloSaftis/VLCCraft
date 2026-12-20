#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Prepare native Arch/CachyOS media plugins for a trusted local build.
set -euo pipefail
packages=(aribb24 aribb25 libdvbpsi libebml libgoom2 libkate libmad libmatroska
          libtiger libupnp live-media lua51 projectm ftgl)
case ${1:-} in
fetch)
    dest=$(realpath -m "${2:?private dependency root}")
    mkdir -p "$dest"
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    # Trust the local sync database as pacman does. Never refresh or update
    # the system here. Reject incomplete downloads and mirrors with old files.
    pacman -Spdd --print-format '%n %l %h' "${packages[@]}" glm patchelf >"$tmp/files"
    while read -r name url sha; do
        [[ $sha =~ ^[a-f0-9]{64}$ ]]
        curl -fsSL --proto '=https,file' --proto-redir '=https' --retry 2 "$url" -o "$tmp/pkg"
        echo "$sha  $tmp/pkg" | sha256sum --quiet -c -
        bsdtar -C "$dest" -xf "$tmp/pkg" usr
        printf '%s %s %s\n' "$name" "${url##*/}" "$sha"
    done <"$tmp/files" >"$dest/packages.txt"
    ;;
bundle)
    root=${2:?staged install prefix}
    src=${3:?private dependency root}
    test -x "$root/bin/vlccraft"
    mkdir -p "$root/share/vlccraft"
    cp -a "$src/usr/share/licenses" "$root/share/vlccraft/"
    cp "$src/packages.txt" "$root/share/vlccraft/"
    # Copy the exact SONAMEs, never a system GPU driver or an unversioned alias.
    for lib in BasicUsageEnvironment UsageEnvironment aribb24 aribb25 dvbpsi ebml ftgl goom2 \
               groupsock ixml kate liveMedia lua5.1 mad matroska oggkate projectM tiger upnp; do
        file="$src/usr/lib/lib$lib.so"
        soname=$(LC_ALL=C readelf -d "$file" | sed -n 's/.*(SONAME).*\[\([^]]*\)\].*/\1/p')
        [[ $soname == lib"$lib".so.* && $soname != */* ]]
        install -m755 "$file" "$root/lib/$soname"
    done
    "$0" audit "$root"
    ;;
relocate)
    # Change only the throwaway package copy. Clear the original path string
    # before removing the dynamic entry, which alone leaves stale path bytes.
    root=$(realpath "${2:?package copy}")
    test -x "$root/bin/vlccraft"
    command -v patchelf >/dev/null || { echo "Packaging requires patchelf on PATH" >&2; exit 1; }
    paths=()
    while IFS= read -r -d '' file; do
        [[ $file == */vlccraft-airplay-video ]] && continue
        if LC_ALL=C readelf -d "$file" | grep -E '\((RUNPATH|RPATH)\)' >/dev/null; then
            paths+=("$file")
        fi
    done < <(find "$root/lib" "$root/bin" "$root/libexec/vlc" -type f \
        \( -name '*.so*' -o -name 'vlc-*' -perm /111 -o -name vlccraft-addon-worker -o -name 'vlccraft*' \) -print0)
    if (( ${#paths[@]} )); then
        patchelf --set-rpath '' "${paths[@]}"
        patchelf --remove-rpath "${paths[@]}"
    fi
    ;;
audit)
    root=$(realpath "${2:?install prefix}")
    test -x "$root/bin/vlccraft"
    test -f "$root/lib/vlc/plugins/gui/libqt_plugin.so"
    export LC_ALL=C
    report=$(mktemp)
    trap 'rm -f "$report"' EXIT
    find "$root/lib" "$root/bin" "$root/libexec/vlc" \
        -type f \( -name '*.so*' -o -name 'vlc-*' -perm /111 -o -name vlccraft -o -name vlccraft-bluray-episodes -o -name vlccraft-airplay2 -o -name vlccraft-doubletake -o -name vlccraft-addon-worker -o -name vlccraft-airplay-pin \) \
        -print0 | env -u LD_PRELOAD LD_LIBRARY_PATH="$root/lib:$root/lib/vlc" xargs -0 -n 32 ldd >"$report"
    if grep -B1 'not found' "$report"; then exit 1; fi
    echo "Verified $(find "$root/lib/vlc/plugins" -name '*.so' | wc -l) plugins"
    ;;
*) echo "Usage: $0 fetch DIR | bundle PREFIX DIR | relocate PACKAGE_COPY | audit PREFIX" >&2; exit 2 ;;
esac
