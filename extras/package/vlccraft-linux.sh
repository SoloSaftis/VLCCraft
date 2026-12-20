#!/bin/sh
# Package a trusted native Arch/CachyOS, Debian or Fedora install including its private media libraries.
set -eu
prefix=${1:?pass the directory containing bin/vlccraft from a staged install}
test -x "$prefix/bin/vlccraft"
src=$(cd "$(dirname "$0")/../.." && pwd)
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
app="$temp/vlccraft"
mkdir -p "$app/bin" "$app/share"
cp "$prefix/bin/vlccraft" "$app/bin/"
if test -x "$prefix/bin/vlccraft-addon-worker"; then cp "$prefix/bin/vlccraft-addon-worker" "$app/bin/"; fi
cp -a "$prefix/lib" "$prefix/libexec" "$app/"
install -m755 "$src/extras/package/cast-preflight" "$app/lib/vlc/cast-preflight"
cp -a "$prefix/share/vlc" "$prefix/share/locale" "$app/share/"
for part in share/vlccraft mcp; do
    if test -d "$prefix/$part"; then cp -a "$prefix/$part" "$app/$part"; fi
done
cp "$src/COPYING" "$src/COPYING.LIB" "$src/AUTHORS" "$src/THANKS" "$app/"
# Check tools for the installed player (tools/README.md).
mkdir -p "$app/share/vlccraft"
cp -R "$src/tools" "$app/share/vlccraft/tools"
# Ship the application icons so the package can register a menu icon.
mkdir -p "$app/share/icons"
for size in 16x16 32x32 48x48 128x128 256x256; do
    install -Dm644 "$src/share/icons/$size/vlccraft.png" "$app/share/icons/$size/vlccraft.png"
done
install -m644 "$src/share/icons/vlccraft.svg" "$app/share/icons/vlccraft.svg"
if test -x "$app/lib/vlc/vlccraft-airplay2"; then
    air="$app/share/vlccraft/airplay2"
    mkdir -p "$air"
    for entry in COPYING README.md Cargo.lock Cargo.toml src video.sh video-helper build-video.sh export-shader.c doubletake.patch pin-dialog.cpp; do
        cp -R "$src/extras/airplay2/$entry" "$air/"
    done
    mkdir -p "$air/weights/libplacebo"
    cp "$src/modules/video_output/libplacebo/liveaction.h" "$air/weights/libplacebo/"
    cp "$src/modules/video_output/liveaction_weights.h" "$src/modules/video_output/liveaction_quality.h" "$air/weights/"
fi
# Bundle the bridge and model notices, never a vendor runtime or a cached result.
vsr="$app/libexec/vlc/videosr"
mkdir -p "$vsr"
sr="$src/extras/dvd-sr"
amf=${AMF_INCLUDE:-/usr/include}
# Naming the default system directory again breaks the C++ library's own
# header lookup, so only add a search path for a separate AMF location.
amf_flags=
case "$amf" in /usr/include|/usr/include/) ;; *) amf_flags="-isystem $amf" ;; esac
# shellcheck disable=SC2086
"${CXX:-c++}" -O2 -std=c++17 $amf_flags -fPIC -shared -fvisibility=hidden \
    "$sr/amd_videosr.cpp" -ldl -o "$vsr/libvlccraft_videosr.so"
install -m644 "${AMF_LICENSE:-$amf/../share/licenses/amf-headers/LICENSE.txt}" "$vsr/LICENSE.amf-headers"
install -m644 "$sr/verify_amd_videosr.py" "$sr/NOTICE.md" "$sr/LICENSE.LiveActionSR" "$sr/nvidia_videosr.cpp" "$vsr/"
install -m755 "$sr/probe.py" "$sr/install-nvidia-videosr.sh" "$vsr/"
if test -n "${NVVFX_INCLUDE:-}"; then
    "$sr/install-nvidia-videosr.sh" --stage "$vsr"
fi
rm -rf "$app/lib/pkgconfig"
find "$app/lib" -type f \( -name '*.la' -o -name '*.a' -o -name plugins.dat \) -delete
find "$app/lib" "$app/libexec" "$app/bin" -type f \( -name '*.so*' -o -name vlccraft-addon-worker -o -name 'vlccraft*' ! -name '*.py' ! -name vlccraft-airplay-video -o -name 'vlc-*' \) -exec strip --strip-unneeded {} +
install -m644 "$src/extras/package/arch/bluray-match.py" "$app/libexec/vlc/vlccraft-disc-match.py"
"$src/extras/package/arch/runtime.sh" relocate "$app"
"$src/extras/package/arch/runtime.sh" audit "$app"
# Debian and Fedora pass their own Blu-ray menu runtime script
# (extras/package/debian/bdj.sh, extras/package/fedora/bdj.sh).
"${VLCCRAFT_BDJ_SCRIPT:-$src/extras/package/arch/bdj.sh}" "$app"
cat > "$app/vlccraft" <<'LAUNCH'
#!/bin/sh
set -eu
base=$(dirname "$(readlink -f "$0")")
export LD_LIBRARY_PATH="$base/lib:$base/lib/vlc${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export JAVA_HOME="$base/jre"
version=$(cat "$base/share/java/libbluray.version")
export LIBBLURAY_CP="$base/share/java/libbluray-j2se-$version.jar"
if ! test -s "$JAVA_HOME/lib/server/libjvm.so" || ! test -s "$LIBBLURAY_CP" ||
   ! test -s "$base/share/java/libbluray-awt-j2se-$version.jar"; then
    echo "VLCCraft BD-J runtime incomplete. Reinstall the package." >&2
    exit 1
fi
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
