#!/bin/sh
# Package a trusted native Arch/CachyOS install including its private media libraries.
set -eu
prefix=${1:?pass the directory containing bin/vlccraft from a staged install}
test -x "$prefix/bin/vlccraft"
src=$(cd "$(dirname "$0")/../.." && pwd)
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
app="$temp/vlccraft"
mkdir -p "$app/bin" "$app/share"
cp "$prefix/bin/vlccraft" "$app/bin/"
if test -x "$prefix/bin/hakone-addon-worker"; then cp "$prefix/bin/hakone-addon-worker" "$app/bin/"; fi
cp -a "$prefix/lib" "$prefix/libexec" "$app/"
install -m755 "$src/extras/package/cast-preflight" "$app/lib/vlc/cast-preflight"
cp -a "$prefix/share/vlc" "$prefix/share/locale" "$app/share/"
for part in share/vlccraft mcp; do
    if test -d "$prefix/$part"; then cp -a "$prefix/$part" "$app/$part"; fi
done
cp "$src/COPYING" "$src/COPYING.LIB" "$src/AUTHORS" "$src/THANKS" "$app/"
if test -x "$app/lib/vlc/vlccraft-airplay2"; then
    air="$app/share/vlccraft/airplay2"
    mkdir -p "$air"
    for entry in COPYING README.md Cargo.lock Cargo.toml src test-pipe.sh video.sh video-helper test-video.sh build-video.sh export-shader.c doubletake.patch dialog_test.go pin-dialog.cpp test-pin-dialog.cpp test-adaptive.sh test-switch.sh test-repeat.sh; do
        cp -R "$src/extras/airplay2/$entry" "$air/"
    done
    mkdir -p "$air/weights/libplacebo"
    cp "$src/modules/video_output/libplacebo/liveaction.h" "$air/weights/libplacebo/"
    cp "$src/modules/video_output/liveaction_weights.h" "$src/modules/video_output/liveaction_quality.h" "$air/weights/"
fi
rm -rf "$app/lib/pkgconfig"
find "$app/lib" -type f \( -name '*.la' -o -name '*.a' -o -name plugins.dat \) -delete
find "$app/lib" "$app/libexec" "$app/bin" -type f \( -name '*.so*' -o -name hakone-addon-worker -o -name 'vlccraft*' ! -name vlccraft-airplay-video -o -name 'vlc-*' \) -exec strip --strip-unneeded {} +
"$src/extras/package/arch/runtime.sh" relocate "$app"
"$src/extras/package/arch/runtime.sh" audit "$app"
cat > "$app/vlccraft" <<'LAUNCH'
#!/bin/sh
set -eu
base=$(dirname "$(readlink -f "$0")")
export LD_LIBRARY_PATH="$base/lib:$base/lib/vlc${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export VLC_LIB_PATH="$base/lib/vlc"
export VLC_LIBEXEC_PATH="$base/libexec/vlc"
export VLC_DATA_PATH="$base/share/vlc"
export VLC_LOCALE_PATH="$base/share/locale"
# The USB drive can prefill direct HD Blu-rays faster than UHD and
# menu sessions. Keep explicit disc cache overrides authoritative.
hd_cache=--bluray-hd-caching=3000
for arg in "$@"; do
    case "$arg" in
        --disc-caching|--disc-caching=*|--bluray-hd-caching|--bluray-hd-caching=*) hd_cache= ;;
    esac
done
exec "$base/bin/vlccraft" --vout=pl,any ${hd_cache:+"$hd_cache"} "$@"
LAUNCH
chmod +x "$app/vlccraft"
tar --numeric-owner --owner=0 --group=0 -C "$temp" -czf vlccraft-linux-x86_64.tar.gz vlccraft
sha256sum vlccraft-linux-x86_64.tar.gz > vlccraft-linux-x86_64.tar.gz.sha256
