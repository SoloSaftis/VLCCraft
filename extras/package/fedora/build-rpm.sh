#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Build the VLCCraft Fedora package (x86-64) in a clean Fedora container.
#
#   docker run --rm -v "$PWD":/src:ro -v /path/to/work:/work \
#       -e VLCCRAFT_REVISION=$(git rev-parse --short=11 HEAD) \
#       registry.fedoraproject.org/fedora:45 bash /src/extras/package/fedora/build-rpm.sh
#
# Run as root, the script installs the build dependencies with dnf (Fedora and
# RPM Fusion free only), creates the user "builder" with the owner of the work
# folder's user id and runs every build step as that user. Run as a regular
# user, it expects the dependencies to be installed already. Single steps:
#
#   build-rpm.sh [deps|prepare|lib|configure|compile|helpers|go|mcp|assemble|rpm|build]
#
# Environment: WORK (default /work), JOBS (default 6), CARGO_BUILD_JOBS
# (default 4), VLCCRAFT_REVISION (shown by vlccraft --version). The finished
# package and SHA256SUMS are written to $WORK/dist.
set -euo pipefail

fedora_release=45
here=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
src_in=$(cd "$here/../../.." && pwd)
work=${WORK:-/work}
jobs=${JOBS:-6}
version=$(sed -n 's/^VLCCRAFT_VERSION=//p' "$src_in/configure.ac")
release=1

medialibrary_version=0.15.0
medialibrary_url=https://code.videolan.org/videolan/medialibrary/-/archive/$medialibrary_version/medialibrary-$medialibrary_version.tar.bz2
libbluray_version=1.5.0
libbluray_url=https://download.videolan.org/pub/videolan/libbluray/$libbluray_version/libbluray-$libbluray_version.tar.xz
libbluray_sha256=f676408e91a5d321abf8b8d4dfdae36205c297dab5c54c3ec519639025f474a2
goom_url=https://downloads.videolan.org/pub/contrib/goom/goom-2k4-0-src.tar.gz
doubletake_url=https://codeload.github.com/omarroth/doubletake/tar.gz/refs/tags/v0.7.0
doubletake_sha256=70d98c7ee0f5a57351dd2207fc76db27a89db159dbb34f5ab337b4788409382d

# Build dependencies. Everything comes from Fedora, except FFmpeg with all
# codecs and libaacs/libbdplus (bundled, like the Arch package), which come
# from RPM Fusion free.
packages=(
    # tools
    gcc gcc-c++ make autoconf automake libtool gettext-devel pkgconf-pkg-config
    flex bison patch patchelf meson ninja-build cmake nasm git which file findutils
    diffutils util-linux xz bzip2 cpio tar curl binutils rpm-build python3 python3-setuptools
    rust cargo rust-std-static-wasm32-unknown-unknown clang clang-devel golang
    nodejs nodejs-npm zenity compat-lua compat-lua-devel
    java-25-openjdk-devel java-25-openjdk-jmods ant
    # Qt and desktop
    qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtsvg-devel
    qt6-qtshadertools-devel qt6-qtwayland-devel qt6-qt5compat-devel qt6-qtlanguageserver-devel
    qt6-qttools-devel kf6-kwindowsystem-devel wayland-devel wayland-protocols-devel
    libxkbcommon-x11-devel libxcb-devel xcb-util-keysyms-devel libXinerama-devel
    libXrandr-devel libXpm-devel libXv-devel libXcursor-devel libXext-devel libXft-devel
    libX11-devel fribidi-devel harfbuzz-devel librsvg2-devel cairo-devel libnotify-devel libsecret-devel dbus-devel
    glib2-devel gtk3-devel vulkan-headers vulkan-loader-devel libplacebo-devel libdovi-devel
    libva-devel libvdpau-devel
    # audio
    alsa-lib-devel pulseaudio-libs-devel pipewire-devel pipewire-jack-audio-connection-kit-devel
    libsamplerate-devel soxr-devel libebur128-devel fluidsynth-devel
    # codecs and formats
    ffmpeg-devel faad2-devel flac-devel libogg-devel libvorbis-devel opus-devel speex-devel
    speexdsp-devel libtheora-devel libvpx-devel x264-devel x265-devel twolame-devel
    libdca-devel libmpeg2-devel mpg123-devel libmodplug-devel libmpcdec-devel
    libopenmpt-devel taglib-devel libass-devel zvbi-devel libkate-devel libtiger-devel
    libmad-devel aribb24-devel aribb25-devel libdvbpsi-devel libebml-devel libmatroska-devel
    libdvdnav-devel libdvdread-devel libaacs libbdplus fdk-aac-free-devel xvidcore-devel
    libpng-devel libjpeg-turbo-devel libwebp-devel libxml2-devel fontconfig-devel
    freetype-devel libprojectM-devel ftgl-devel glm-devel libcaca-devel SDL3-devel
    libaom-devel libdav1d-devel rav1e-devel libvpl-devel libchromaprint-devel game-music-emu-devel
    # network, devices and services
    libupnp-devel live555-devel libmicrodns-devel libnfs-devel libsmbclient-devel
    libssh2-devel srt-devel librist-devel gnutls-devel libgcrypt-devel libproxy-devel
    openssl-devel libshout-devel libarchive-devel libmtp-devel libavc1394-devel
    libdc1394-devel libraw1394-devel libusb1-devel liburing-devel libvncserver-devel
    protobuf-devel protobuf-compiler ncurses-devel sqlite-devel
    gstreamer1-devel gstreamer1-plugins-base-devel gstreamer1-plugins-bad-free-devel
    AMF-devel
)

# Private copies, as in the Arch package (extras/package/arch/runtime.sh):
# MKV, MPEG-TS, UPnP, live555, ARIB, Kate, MAD, projectM, FTGL and Lua 5.1.
# Goom is not packaged by Fedora and is linked statically from source.
bundled=(BasicUsageEnvironment UsageEnvironment aribb24 aribb25 dvbpsi ebml ftgl
         groupsock ixml kate liveMedia lua-5.1 mad matroska oggkate projectM tiger upnp)

step_deps() {
    test "$(id -u)" = 0 || { echo "deps must run as root" >&2; exit 1; }
    grep -qx "VERSION_ID=$fedora_release" /etc/os-release ||
        { echo "This script targets Fedora $fedora_release" >&2; exit 1; }
    rpm -q rpmfusion-free-release >/dev/null 2>&1 ||
        dnf -y install "https://mirrors.rpmfusion.org/free/fedora/rpmfusion-free-release-$fedora_release.noarch.rpm"
    dnf -y upgrade --refresh
    dnf -y install --setopt=install_weak_deps=False "${packages[@]}"
    # The libavcodec-free family from Fedora lacks H.264, HEVC and more.
    rpm -q ffmpeg-libs >/dev/null
    rpm -qa --qf '%{NAME} %{VERSION}-%{RELEASE}\n' | sort >"$work/BUILD-PACKAGES.txt"
}

env_setup() {
    export HOME="$work/home"
    mkdir -p "$HOME"
    export CARGO_BUILD_JOBS=${CARGO_BUILD_JOBS:-4} RUSTC_BOOTSTRAP=vlcrs_core
    export GOFLAGS=-trimpath GOMAXPROCS=4 GOTOOLCHAIN=local
    export CFLAGS="-O2 -g0 -march=x86-64 -mtune=generic -ffile-prefix-map=$work=/usr/src/vlccraft"
    export CXXFLAGS="$CFLAGS"
    export RUSTFLAGS="--remap-path-prefix=$work=/usr/src/vlccraft --remap-path-prefix=$HOME=/usr/src"
    export PKG_CONFIG_PATH="$work/deps/lib/pkgconfig:$work/deps/lib64/pkgconfig"
    src=$work/VLCCraft
}

fetch() {  # url file
    test -s "$work/downloads/$2" && return
    mkdir -p "$work/downloads"
    curl -fsSL --proto '=https' --retry 2 "$1" -o "$work/downloads/$2.part"
    mv "$work/downloads/$2.part" "$work/downloads/$2"
}

step_prepare() {
    rm -rf "$src"
    mkdir -p "$src"
    tar -C "$src_in" --exclude=./.git --exclude=./.todo -cf - . | tar -C "$src" -xf -
    if test -n "${VLCCRAFT_REVISION:-}"; then
        printf '%s\n' "$VLCCRAFT_REVISION" >"$src/src/revision.txt"
    fi
}

step_lib() {
    rm -rf "$work/deps" "$work/lib-build"
    mkdir -p "$work/lib-build"
    cd "$work/lib-build"

    # medialibrary 0.15.0, static, with VLCCraft's patches (as the Arch build).
    fetch "$medialibrary_url" "medialibrary-$medialibrary_version.tar.bz2"
    (cd "$work/downloads" && sha512sum -c "$src/contrib/src/medialibrary/SHA512SUMS")
    tar xf "$work/downloads/medialibrary-$medialibrary_version.tar.bz2"
    (cd "medialibrary-$medialibrary_version" &&
        for p in "$src"/contrib/src/medialibrary/000*.patch; do patch -p1 <"$p"; done)
    meson setup ml-build "medialibrary-$medialibrary_version" --prefix="$work/deps" --libdir=lib \
        --default-library=static --buildtype=release -Dlibvlc=disabled -Dtests=disabled \
        -Dlibtool_workaround=true
    ninja -C ml-build -j"$jobs" install

    # libbluray: Fedora's 1.4.0 predates the Java 25 fixes of 1.4.1, and Java 25
    # is the only Java runtime in Fedora 45. Use the newest release, bundled.
    fetch "$libbluray_url" "libbluray-$libbluray_version.tar.xz"
    echo "$libbluray_sha256  $work/downloads/libbluray-$libbluray_version.tar.xz" | sha256sum -c -
    tar xf "$work/downloads/libbluray-$libbluray_version.tar.xz"
    meson setup bluray-build "libbluray-$libbluray_version" --prefix="$work/deps" --libdir=lib \
        --buildtype=release -Dbdj_jar=enabled -Djdk_home=/usr/lib/jvm/java-25-openjdk \
        -Denable_tools=false -Denable_docs=false -Dembed_udfread=true
    ninja -C bluray-build -j"$jobs" install

    # Goom 2k4 (visualization), not packaged by Fedora: VLC's contrib recipe,
    # static and position independent so it ends up inside the goom plugin.
    fetch "$goom_url" goom-2k4-0-src.tar.gz
    (cd "$work/downloads" && sha512sum -c "$src/contrib/src/goom/SHA512SUMS")
    tar xf "$work/downloads/goom-2k4-0-src.tar.gz"
    (cd goom2k4-0 &&
        for p in goom2k4-0-memleaks goom2k4-autotools goom2k4-noxmmx goom2k4-mmx-only \
                 goom2k4-xmmslibdir clang-emms; do
            patch -p1 <"$src/contrib/src/goom/$p.patch"
        done &&
        autoreconf -fi -I m4 &&
        CFLAGS="$CFLAGS -std=gnu17 -Wno-error=incompatible-pointer-types -Wno-error=implicit-function-declaration -Wno-error=int-conversion" \
            ./configure --prefix="$work/deps" --libdir="$work/deps/lib" --disable-shared --enable-static --with-pic &&
        make -j"$jobs" && make install)
}

step_configure() {
    cd "$src"
    ./bootstrap
    rm -rf "$work/build"
    mkdir -p "$work/build"
    cd "$work/build"
    LUAC=luac-5.1 LUA_CFLAGS="$(pkg-config --cflags lua-5.1)" LUA_LIBS="$(pkg-config --libs lua-5.1)" \
        "$src/configure" --prefix=/opt/vlccraft --disable-debug --enable-libplacebo --enable-vulkan \
        --enable-wayland --enable-qt --enable-bluray --enable-avcodec --disable-update-check \
        --disable-addon-runtime --enable-rust --enable-medialibrary
}

step_compile() {
    cd "$work/build"
    nice -n 8 make -j"$jobs" RUSTFLAGS="-C panic=abort -C opt-level=z $RUSTFLAGS"
    rm -rf "$work/stage"
    make install DESTDIR="$work/stage"
}

step_helpers() {
    local app="$work/helpers" qt="$src/modules/gui/qt" p name
    mkdir -p "$app"/{bin,libexec/vlc,lib/vlc/plugins,share/vlccraft}
    for p in "$src/extras/airplay2" "$src/modules/access/bluray-episodes" "$qt/addons/worker"; do
        CARGO_TARGET_DIR="$work/rust" cargo build --release --locked --manifest-path "$p/Cargo.toml" -j"$CARGO_BUILD_JOBS"
    done
    install -m755 "$work/rust/release/vlccraft-bluray-episodes" "$app/libexec/vlc/"
    install -m755 "$work/rust/release/vlccraft-airplay2" "$app/lib/vlc/"
    install -m755 "$work/rust/release/vlccraft-addon-worker" "$app/bin/"
    for name in episodes tvmaze thesubtitledb; do
        python3 "$qt/scripts/build-bundled-addon.py" build --cargo "$(command -v cargo)" \
            --package "$src/contrib-addons/$name" --output "$work/bundled/$name" \
            --target-dir "$work/wasm" --stamp "$work/bundled/$name.stamp"
    done
    python3 "$qt/scripts/build-bundled-addon.py" install --staged "$work/bundled" \
        --destination "$app/share/vlc/addons/reference" episodes tvmaze thesubtitledb
}

step_go() {
    local app="$work/helpers"
    mkdir -p "$app"/{lib/vlc/plugins,share/vlccraft}
    bash "$src/extras/airplay2/build-video.sh" "$app"
    # Vendor the sender's Go modules once more, for their license notices.
    fetch "$doubletake_url" sender.tar.gz
    echo "$doubletake_sha256  $work/downloads/sender.tar.gz" | sha256sum -c -
    rm -rf "$work/doubletake-0.7.0"
    tar -C "$work" -xzf "$work/downloads/sender.tar.gz" --no-same-owner
    (cd "$work/doubletake-0.7.0" && go mod vendor)
}

step_mcp() {
    cd "$src/extras/mcp"
    npm ci --ignore-scripts --no-audit --no-fund
    npm run build
    rm -rf "$work/helpers/mcp"
    mkdir -p "$work/helpers"
    cp -r dist "$work/helpers/mcp"
}

notices() {  # app
    python3 -I - "$1" "$work" "$HOME" <<'PY'
import re, shutil, sys, tomllib
from pathlib import Path
app, work, home = map(Path, sys.argv[1:])
dest = app / 'share/vlccraft/licenses'
dest.mkdir(parents=True, exist_ok=True)
src = work / 'VLCCraft'
ml = work / 'lib-build/medialibrary-0.15.0'
shutil.copyfile(ml / 'COPYING', dest / 'medialibrary.txt')
for utf in ml.glob('subprojects/utf8proc-*/LICENSE.md'):
    shutil.copyfile(utf, dest / 'utf8proc.md')
shutil.copyfile(work / 'lib-build/goom2k4-0/COPYING', dest / 'goom.txt')
shutil.copyfile(src / 'extras/airplay2/COPYING', dest / 'GPL-3.txt')
shutil.copyfile(src / 'modules/video_output/liveaction_weights.h', dest / 'LiveActionSR-balanced.h')
shutil.copyfile(src / 'modules/video_output/liveaction_quality.h', dest / 'LiveActionSR-quality.h')
pattern = re.compile(r'^(LICENSE|LICENCE|COPYING|NOTICE|COPYRIGHT|UNLICENSE|AUTHORS|PATENTS)', re.I)
registry = next((home / '.cargo/registry/src').iterdir())
for sub in (work / 'doubletake-0.7.0/vendor', registry):
    for p in sub.rglob('*'):
        if p.is_file() and pattern.match(p.name):
            out = dest / sub.name / p.relative_to(sub)
            out.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(p, out)
rows = []
for path in sorted(registry.glob('*/Cargo.toml')):
    data = tomllib.loads(path.read_text())['package']
    rows.append(' '.join([data['name'], str(data['version']), str(data.get('license', 'See source')), str(data.get('repository', ''))]))
(dest / 'rust-notices.txt').write_text('\n'.join(rows) + '\n')
PY
}

bundle_libs() {  # app
    local root=$1 lib file soname real owner
    mkdir -p "$root/share/vlccraft/licenses"
    : >"$root/share/vlccraft/packages.txt"
    for lib in "${bundled[@]}"; do
        file=/usr/lib64/lib$lib.so
        soname=$(LC_ALL=C readelf -d "$file" | sed -n 's/.*(SONAME).*\[\([^]]*\)\].*/\1/p')
        [[ $soname == lib"$lib".so* && $soname != */* ]]
        real=$(readlink -f "/usr/lib64/$soname")
        install -m755 "$real" "$root/lib/$soname"
        owner=$(rpm -qf --qf '%{NAME}' "$real")
        rpm -qf --qf '%{NAME} %{VERSION}-%{RELEASE} %{LICENSE}\n' "$real" >>"$root/share/vlccraft/packages.txt"
        if test -d "/usr/share/licenses/$owner"; then
            mkdir -p "$root/share/vlccraft/licenses/$owner"
            cp -a "/usr/share/licenses/$owner/." "$root/share/vlccraft/licenses/$owner/"
        fi
    done
    sort -u -o "$root/share/vlccraft/packages.txt" "$root/share/vlccraft/packages.txt"
    # libbluray from the lib step. bdj.sh installs it again with its jars;
    # the library audits before that need it in place already.
    soname=$(LC_ALL=C readelf -d "$work/deps/lib/libbluray.so" | sed -n 's/.*(SONAME).*\[\([^]]*\)\].*/\1/p')
    install -m755 "$(readlink -f "$work/deps/lib/libbluray.so")" "$root/lib/$soname"
    printf 'libbluray %s built from source LGPL-2.1-or-later\n' \
        "$(pkg-config --modversion libbluray)" >>"$root/share/vlccraft/packages.txt"
}

step_assemble() {
    local stage="$work/stage/opt/vlccraft" app="$work/app" lua p
    test -s "$stage/lib/vlc/plugins/gui/libqt_plugin.so"
    test -s "$work/helpers/share/vlc/addons/reference/episodes/dist/addon.wasm"
    test -s "$work/helpers/lib/vlc/vlccraft-doubletake"
    test -s "$work/helpers/mcp/server.cjs"
    rm -rf "$app"
    mkdir -p "$app"
    cp -a "$stage/." "$app"
    cp -a "$work/helpers/." "$app"
    install -m644 "$src/share/icons/256x256/vlccraft.png" "$app/share/vlccraft/"
    sed -e 's|^Exec=.*|Exec=vlccraft --started-from-file %U|' -e 's|^TryExec=.*|TryExec=vlccraft|' \
        -e 's/^Name=VLCCraft Media Player/Name=VLCCraft/' \
        "$stage/share/applications/vlccraft.desktop" >"$app/share/vlccraft/vlccraft.desktop"
    notices "$app"
    mkdir -p "$app/share/vlccraft/licenses/liveaction"
    cp "$stage/share/doc/vlc/LICENSE.LiveActionSR" "$stage/share/doc/vlc/NOTICE.md" "$app/share/vlccraft/licenses/liveaction/"
    while IFS= read -r -d '' lua; do
        luac-5.1 -s -o "$lua.new" "$lua"
        mv "$lua.new" "$lua"
    done < <(find "$app/libexec" -type f -name '*.luac' -print0)
    install -m644 "$src/CREDITS.md" "$app/share/vlccraft/licenses/"
    strip --strip-unneeded "$app/bin/vlccraft-addon-worker"
    rm -f "$app/lib/vlc/plugins/plugins.dat"
    bundle_libs "$app"
    bash "$src/extras/package/arch/runtime.sh" audit "$app"
    for p in demux/libmkv_plugin.so demux/libts_plugin.so mux/libmux_ts_plugin.so \
             access/liblive555_plugin.so services_discovery/libupnp_plugin.so \
             visualization/libgoom_plugin.so; do
        test -s "$app/lib/vlc/plugins/$p" || { echo "missing plugin $p" >&2; exit 1; }
    done
    mkdir -p "$work/out"
    cd "$work/out"
    rm -f vlccraft-linux-x86_64.tar.gz*
    VLCCRAFT_BDJ_SCRIPT="$here/bdj.sh" AMF_LICENSE=/usr/share/licenses/AMF-devel/LICENSE.txt \
        bash "$src/extras/package/vlccraft-linux.sh" "$app"
}

step_rpm() {
    local top="$work/rpmbuild" archive="$work/out/vlccraft-linux-x86_64.tar.gz"
    (cd "$work/out" && sha256sum -c vlccraft-linux-x86_64.tar.gz.sha256)
    rm -rf "$top"
    mkdir -p "$top"/{SOURCES,SPECS,BUILD,RPMS,SRPMS}
    cp "$archive" "$top/SOURCES/"
    cp "$here/vlccraft.spec" "$top/SPECS/"
    # Every shared object in the package by SONAME (or file name), so rpm
    # does not ask the system for libraries the package brings itself.
    local private
    private=$(tar -xzf "$archive" -C "$top/BUILD" && find "$top/BUILD/vlccraft" -type f -name '*.so*' |
        while read -r f; do
            s=$(LC_ALL=C readelf -d "$f" 2>/dev/null | sed -n 's/.*(SONAME).*\[\([^]]*\)\].*/\1/p')
            printf '%s\n' "${s:-${f##*/}}"
        done | sort -u | sed 's/[.+]/\\\\&/g' | paste -sd '|')
    rm -rf "$top/BUILD/vlccraft"
    test -n "$private"
    rpmbuild -bb --define "_topdir $top" --define "vlccraft_version $version" \
        --define "vlccraft_release $release" --define "vlccraft_private_libs $private" \
        "$top/SPECS/vlccraft.spec"
    mkdir -p "$work/dist"
    local rpm
    rpm=$(find "$top/RPMS" -name "vlccraft-$version-$release.fc$fedora_release.x86_64.rpm")
    test -s "$rpm"
    cp "$rpm" "$work/dist/"
    (cd "$work/dist" && sha256sum vlccraft-*.rpm >SHA256SUMS)
    rpm -qp --requires "$rpm" >"$work/dist/requires.txt"
    echo "Package: $work/dist/${rpm##*/}"
}

as_builder() {
    local uid
    uid=$(stat -c %u "$work")
    test "$uid" != 0 || { echo "$work must belong to a regular user" >&2; exit 1; }
    getent passwd "$uid" >/dev/null || useradd -m -u "$uid" builder
    runuser -u "$(getent passwd "$uid" | cut -d: -f1)" -- env WORK="$work" JOBS="$jobs" \
        CARGO_BUILD_JOBS="${CARGO_BUILD_JOBS:-4}" VLCCRAFT_REVISION="${VLCCRAFT_REVISION:-}" \
        bash "$here/build-rpm.sh" "$@"
}

main() {
    local stepname=${1:-all}
    case $stepname in
        all)
            if test "$(id -u)" = 0; then
                step_deps
                as_builder build
            else
                main build
            fi ;;
        build)
            for s in prepare lib configure compile helpers go mcp assemble rpm; do main "$s"; done ;;
        deps) step_deps ;;
        prepare|lib|configure|compile|helpers|go|mcp|assemble|rpm)
            if test "$(id -u)" = 0; then as_builder "$stepname"; return; fi
            env_setup
            echo "== $stepname"
            "step_$stepname" ;;
        *) echo "unknown step $stepname" >&2; exit 2 ;;
    esac
}
main "$@"
