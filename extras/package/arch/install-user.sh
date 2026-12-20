#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Install the VLCCraft Linux archive for the current user, without root.
#
#   install-user.sh vlccraft-<version>-arch-linux-x86_64.tar.gz [--prefix DIR] [--no-launcher]
#
# Checks SHA256SUMS when it lies next to the archive, checks that the system
# libraries in runtime-packages.txt are installed, extracts into a new folder,
# checks that every part of the application is there, and only then swaps it
# in. The previous installation is kept as <prefix>.previous.
set -euo pipefail

archive=${1:?usage: install-user.sh ARCHIVE [--prefix DIR] [--no-launcher]}
shift
prefix=$HOME/.local/opt/vlccraft
launcher=1
while (($#)); do
    case $1 in
        --prefix) prefix=${2:?}; shift 2 ;;
        --no-launcher) launcher=0; shift ;;
        *) echo "unknown option: $1" >&2; exit 2 ;;
    esac
done
archive=$(realpath "$archive")
prefix=$(realpath -m "$prefix")
fail() { echo "install-user: $*" >&2; exit 1; }

sums=$(dirname "$archive")/SHA256SUMS
if test -f "$sums"; then
    (cd "$(dirname "$archive")" && grep -F " $(basename "$archive")" SHA256SUMS | sha256sum --check --quiet) ||
        fail "checksum does not match SHA256SUMS"
    echo "Checksum verified."
else
    echo "No SHA256SUMS next to the archive: checksum not verified."
fi

new=$prefix.new
rm -rf -- "$new"
mkdir -p -- "$new"
trap 'rm -rf -- "$new"' EXIT
tar -xzf "$archive" -C "$new" --strip-components=1 --no-same-owner
app=$new

# Every library each program file links to must resolve. runtime-packages.txt
# names the Arch packages; libraries already bundled in lib/ need none.
export LD_LIBRARY_PATH="$app/lib:$app/lib/vlc:$app/jre/lib:$app/jre/lib/server"
missing=$(find "$app" -type f \( -name '*.so*' -o -perm -u+x \) -print0 |
    xargs -0 file -00 | tr '\0' '\n' | paste - - | awk -F'\t' '$2 ~ /ELF/ {print $1}' |
    while read -r elf; do
        ldd "$elf" 2>/dev/null | awk -v f="${elf#"$app"/}" '/not found/ {print f ": " $1}'
    done)
unset LD_LIBRARY_PATH
if test -n "$missing"; then
    echo "$missing" | sed 's/^/  missing library: /' >&2
    if echo "$missing" | grep -qv '^lib/vlc/plugins/'; then
        fail "the player needs system libraries that are not installed; see runtime-packages.txt (sudo pacman -S --needed ...)"
    fi
    echo "Plugins above will not load until their library is installed (see runtime-packages.txt)." >&2
fi

# Every part the application needs. A missing one is a broken archive.
need=(
    vlccraft bin/vlccraft bin/vlccraft-addon-worker lib/libvlc.so.12 lib/libvlccore.so.9
    lib/vlc/plugins/gui/libqt_plugin.so
    lib/vlc/plugins/video_output/libplacebo_plugin.so
    lib/vlc/plugins/demux/libmkv_plugin.so lib/vlc/plugins/demux/libts_plugin.so
    lib/vlc/plugins/mux/libmux_ts_plugin.so
    lib/vlc/plugins/access/liblive555_plugin.so
    lib/vlc/plugins/services_discovery/libupnp_plugin.so
    lib/vlc/plugins/access/liblibbluray_plugin.so lib/vlc/plugins/access/libdvdnav_plugin.so
    libexec/vlc/vlc-cache-gen libexec/vlc/vlccraft-disc-match.py
    libexec/vlc/videosr/probe.py libexec/vlc/videosr/libvlccraft_videosr.so
    libexec/vlc/videosr/verify_amd_videosr.py libexec/vlc/videosr/install-nvidia-videosr.sh
    jre/bin/java jre/lib/server/libjvm.so share/java/libbluray.version
    mcp/server.cjs
    share/vlccraft/airplay2/video-helper
    share/vlccraft/vlccraft.desktop share/icons/vlccraft.svg
)
for f in "${need[@]}"; do
    test -e "$app/$f" || fail "archive is missing $f"
done
plugins=$(find "$app/lib/vlc/plugins" -name '*_plugin.so' | wc -l)
((plugins >= 400)) || fail "only $plugins plugins in the archive"

LD_LIBRARY_PATH="$app/lib:$app/lib/vlc" "$app/libexec/vlc/vlc-cache-gen" "$app/lib/vlc/plugins" >/dev/null 2>&1 ||
    fail "the plugin cache could not be written"
version=$("$app/vlccraft" --version 2>/dev/null | head -1)
case $version in VLCCraft\ version*) ;; *) fail "the player does not start: $version" ;; esac
echo "Checked $plugins plugins: $version"

# Swap in, keep the previous installation.
mkdir -p -- "$(dirname "$prefix")"
kept=
if test -e "$prefix"; then
    rm -rf -- "$prefix.previous"
    mv -- "$prefix" "$prefix.previous"
    kept=" (previous installation: $prefix.previous)"
fi
mv -- "$new" "$prefix"
trap - EXIT

mask=$(timeout 34 "$prefix/libexec/vlc/videosr/probe.py" 2>/dev/null) || mask=0
case $mask in
    1) echo "AMD VideoSR verified." ;;
    2) echo "NVIDIA VideoSR verified." ;;
    3) echo "AMD and NVIDIA VideoSR verified." ;;
    *) echo "No AMD or NVIDIA VideoSR engine verified (LiveActionSR is always available)." ;;
esac

if ((launcher)); then
    bin=$HOME/.local/bin data=${XDG_DATA_HOME:-$HOME/.local/share}
    mkdir -p "$bin" "$data/applications"
    ln -sfn "$prefix/vlccraft" "$bin/vlccraft"
    sed "s|^Exec=[^ ]*|Exec=$bin/vlccraft|; s|^TryExec=.*|TryExec=$bin/vlccraft|" \
        "$prefix/share/vlccraft/vlccraft.desktop" >"$data/applications/vlccraft.desktop"
    for size in 16 32 48 128 256; do
        install -Dm644 "$prefix/share/icons/${size}x$size/vlccraft.png" \
            "$data/icons/hicolor/${size}x$size/apps/vlccraft.png"
    done
    install -Dm644 "$prefix/share/icons/vlccraft.svg" "$data/icons/hicolor/scalable/apps/vlccraft.svg"
    echo "Launcher: $bin/vlccraft"
fi
echo "Installed in $prefix$kept."
