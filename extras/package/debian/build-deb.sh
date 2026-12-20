#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Build the native Debian 13 (trixie) amd64 package of VLCCraft.
#
#   build-deb.sh deps            as root: install the build dependencies with apt
#   build-deb.sh all             as a regular user: every step below in order
#   build-deb.sh STEP...         toolchains sources libs configure compile
#                                helpers go mcp assemble package
#
# SRC is the VLCCraft source tree (read only), WORK an empty, writable folder.
# Everything is built in WORK; the finished .deb and SHA256SUMS are written to
# WORK/dist. build-in-docker.sh runs the whole build in a fresh debian:trixie
# container. System libraries come from Debian's own repositories. Libraries
# Debian does not ship (live555, aribb25, goom, libtiger), the newest libbluray
# and the static media library are built from their checksum-verified official
# sources. Rust, Go and Node.js come from their official upstream releases
# because Debian's are too old for VLCCraft.
set -euo pipefail

src=${SRC:-/src}
work=${WORK:-/work}
here=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
version=1.1.1
debrev=1
jobs=${JOBS:-6}
export CARGO_BUILD_JOBS=${CARGO_BUILD_JOBS:-4} GOMAXPROCS=${GOMAXPROCS:-4}

# Pinned toolchains and sources that are not Debian packages.
rust_version=1.100.1
go_version=1.27.5
go_sha256=174b28eaedab04ef98bf14ee72d24122d14f66fcde618c76028b61d9f88fff91
node_version=v26.15.1
bluray_version=1.5.1
bluray_sha256=0f415b559d7f074ba78db259f61c3c61458057263a0181aaafdee1856b0fb17f
udfread_version=1.2.0  # libbluray 1.5 needs 1.2, Debian 13 has 1.1.2
udfread_sha512=e3ed8dc7fab472ad382b1b6cd068f1dc0084c34e5ec2c460c1dd84fa14a9d368c4d7af08a23efc5057e7f021f5812222c01247d5f304632716c94fc8c689a1a2
amf_version=1.5.3
amf_sha256=0f521ad98041f8001147cded4a660127f18b1c27a801a5cd691bda1fa48381be
fdk_version=3.0.0  # headers only: Doubletake loads libfdk-aac at run time if present
fdk_sha256=8538ea8f0f9915e460c106a13e1866a9e13c7ee48c1b67d0b2cf7b4e8159bd1a
amf_license_sha256=eb297397aaa455b5668ab67d216b83828466152dab123fa92384c6ec16b74170

# Build dependencies, all from Debian's main repository.
debian_build_packages=(
    build-essential autoconf automake libtool autopoint gettext pkgconf git cmake
    meson ninja-build nasm yasm flex bison clang lld curl ca-certificates xz-utils
    bzip2 unzip file patchelf dpkg-dev fakeroot python3 python3-setuptools lua5.1
    liblua5.1-0-dev ant openjdk-21-jdk openjdk-21-jre zenity protobuf-compiler
    libprotobuf-dev wayland-protocols libwayland-dev libvulkan-dev glslang-dev
    libplacebo-dev libdovi-dev libshaderc-dev
    qt6-base-dev qt6-base-private-dev qt6-declarative-dev qt6-declarative-private-dev
    qt6-5compat-dev qt6-shadertools-dev qt6-svg-dev qt6-wayland-dev qt6-wayland-private-dev
    qt6-tools-dev qt6-tools-dev-tools qt6-l10n-tools qt6-languageserver-dev
    qml6-module-qtquick qml6-module-qtquick-layouts qml6-module-qtquick-templates
    qml6-module-qtquick-controls qml6-module-qtqml-models qml6-module-qtquick-window
    qml6-module-qtqml-workerscript qml6-module-qtqml qt6-qpa-plugins
    libkf6windowsystem-dev
    libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev
    libavfilter-dev libpostproc-dev libva-dev libvdpau-dev libdav1d-dev
    libass-dev libfreetype-dev libfribidi-dev libharfbuzz-dev libfontconfig-dev
    libxml2-dev libarchive-dev libgnutls28-dev libgcrypt20-dev libssh2-1-dev
    libsmbclient-dev libnfs-dev libsrt-gnutls-dev librist-dev libmicrodns-dev
    libupnp-dev libdvbpsi-dev libebml-dev libmatroska-dev libmad0-dev libmpg123-dev
    libflac-dev libogg-dev libvorbis-dev libopus-dev libspeex-dev libspeexdsp-dev
    libtheora-dev libvpx-dev libx264-dev libx265-dev libtwolame-dev libshout-dev
    libtag-dev libfaad-dev libmpcdec-dev libmpeg2-4-dev libdca-dev liba52-0.7.4-dev
    libdvdnav-dev libdvdread-dev libsamplerate0-dev libsoxr-dev libebur128-dev
    libmodplug-dev libopenmpt-dev libgme-dev libzvbi-dev libkate-dev libaribb24-dev
    libpcsclite-dev libprojectm-dev libftgl-dev libglm-dev libcaca-dev
    libpulse-dev libasound2-dev libjack-jackd2-dev libpipewire-0.3-dev libsecret-1-dev
    libnotify-dev libgtk-3-dev libxcb1-dev libxcb-shm0-dev libxcb-composite0-dev
    libxcb-xv0-dev libxcb-randr0-dev libxcb-keysyms1-dev libx11-dev libxext-dev
    libxinerama-dev libxpm-dev libxkbcommon-dev libxkbcommon-x11-dev libdbus-1-dev
    libudev-dev libmtp-dev libusb-1.0-0-dev libraw1394-dev libavc1394-dev
    libdc1394-dev libvncserver-dev libjpeg-dev libpng-dev libchromaprint-dev
    liburing-dev libproxy-dev libspatialaudio-dev libmysofa-dev librsvg2-dev
    libsqlite3-dev libxxhash-dev libutf8proc-dev libudfread-dev libpango1.0-dev
    libcairo2-dev libsdl2-dev libaacs0 libbdplus0 libgl-dev libegl-dev libgles-dev
    libsystemd-dev libaom-dev librav1e-dev libvpl-dev libavahi-client-dev libfluidsynth-dev
    libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libxcb-damage0-dev desktop-file-utils gawk
    ffmpeg python3-minimal
)

log() { printf '\n=== %s\n' "$*"; }
fetch() {  # url file sha(256|512)
    local url=$1 file=$work/sources/$2 sum=$3
    mkdir -p "$work/sources"
    if [[ ! -s $file ]]; then
        curl -fsSL --proto '=https' --proto-redir '=https' --retry 3 "$url" -o "$file.part"
        mv "$file.part" "$file"
    fi
    case ${#sum} in
        64) echo "$sum  $file" | sha256sum --quiet -c - ;;
        128) echo "$sum  $file" | sha512sum --quiet -c - ;;
        *) echo "bad checksum for $2" >&2; return 1 ;;
    esac
}
contrib_sum() { awk -v f="$2" '$2 == f {print $1}' "$work/VLCCraft/contrib/src/$1/SHA512SUMS"; }
toolchain_env() {
    export RUSTUP_HOME=$work/toolchains/rustup CARGO_HOME=$work/toolchains/cargo
    # The source tree pins nightly for development; the release uses stable
    # with the same bootstrap switch as the Arch build.
    export RUSTUP_TOOLCHAIN=$rust_version RUSTC_BOOTSTRAP=vlcrs_core
    export GOROOT=$work/toolchains/go GOPATH=$work/toolchains/gopath GOFLAGS=-trimpath
    export PATH=$CARGO_HOME/bin:$GOROOT/bin:$work/toolchains/node/bin:$PATH
    export CFLAGS="-O2 -g0 -march=x86-64 -mtune=generic -ffile-prefix-map=$work=/usr/src/vlccraft"
    export CXXFLAGS=$CFLAGS
    export RUSTFLAGS="--remap-path-prefix=$work=/usr/src/vlccraft"
    export PKG_CONFIG_PATH=$work/deps/lib/pkgconfig
}
# Move a static library's private dependencies into the public link line so
# VLC links the plugin completely (what contrib's pkg_static does).
pc_static() {
    awk '
        /^Libs.private:/ { sub(/^Libs.private:[ \t]*/, ""); lp = lp " " $0; next }
        /^Requires.private:/ { sub(/^Requires.private:[ \t]*/, ""); rp = rp " " $0; next }
        /^Libs:/ { libs = $0; next }
        /^Requires:/ { req = $0; next }
        { print }
        END {
            if (req == "") req = "Requires:"
            print req (rp != "" && req != "Requires:" ? "," : "") rp
            print libs lp
        }' "$1" >"$1.new"
    mv "$1.new" "$1"
}

step_deps() {
    [[ $(id -u) == 0 ]] || { echo "deps needs root" >&2; exit 1; }
    export DEBIAN_FRONTEND=noninteractive
    apt-get update
    apt-get install -y --no-install-recommends "${debian_build_packages[@]}"
}

step_toolchains() {
    toolchain_env
    mkdir -p "$work/toolchains"
    if [[ ! -x $CARGO_HOME/bin/rustup ]]; then
        log "Rust $rust_version (rustup, official installer)"
        curl -fsSL --proto '=https' --tlsv1.2 https://sh.rustup.rs -o "$work/toolchains/rustup-init.sh"
        sh "$work/toolchains/rustup-init.sh" -y --no-modify-path --profile minimal --default-toolchain none
    fi
    rustup toolchain install "$rust_version" --profile minimal --target wasm32-unknown-unknown
    if [[ ! -x $GOROOT/bin/go ]]; then
        log "Go $go_version (go.dev)"
        fetch "https://go.dev/dl/go$go_version.linux-amd64.tar.gz" "go$go_version.linux-amd64.tar.gz" "$go_sha256"
        rm -rf "$GOROOT"; mkdir -p "$GOROOT"
        tar -xzf "$work/sources/go$go_version.linux-amd64.tar.gz" -C "$GOROOT" --strip-components=1
    fi
    if [[ ! -x $work/toolchains/node/bin/node ]]; then
        log "Node.js $node_version (nodejs.org)"
        local file=node-$node_version-linux-x64.tar.xz
        curl -fsSL --proto '=https' "https://nodejs.org/dist/$node_version/SHASUMS256.txt" -o "$work/sources/node-SHASUMS256.txt"
        fetch "https://nodejs.org/dist/$node_version/$file" "$file" "$(awk -v f="$file" '$2 == f {print $1}' "$work/sources/node-SHASUMS256.txt")"
        rm -rf "$work/toolchains/node"; mkdir -p "$work/toolchains/node"
        tar -xJf "$work/sources/$file" -C "$work/toolchains/node" --strip-components=1
    fi
    rustc --version; go version; node --version
}

step_sources() {
    log "Source tree"
    rm -rf "$work/VLCCraft"
    mkdir -p "$work/VLCCraft"
    tar -C "$src" --exclude=./.git --exclude=./.todo -cf - . | tar -C "$work/VLCCraft" -xf -
    local rev=${VLCCRAFT_REVISION:-}
    [[ -n $rev ]] || rev=$(git -C "$src" rev-parse --short=11 HEAD 2>/dev/null || echo unknown)
    echo "$rev" >"$work/VLCCraft/src/revision.txt"
    grep -q "^VLCCRAFT_VERSION=$version\$" "$work/VLCCraft/configure.ac"
    log "Third-party sources"
    local v=$work/VLCCraft
    fetch "https://code.videolan.org/videolan/medialibrary/-/archive/0.15.0/medialibrary-0.15.0.tar.bz2" \
        medialibrary-0.15.0.tar.bz2 "$(contrib_sum medialibrary medialibrary-0.15.0.tar.bz2)"
    fetch "https://code.videolan.org/videolan/libbluray/-/archive/$bluray_version/libbluray-$bluray_version.tar.bz2" \
        "libbluray-$bluray_version.tar.bz2" "$bluray_sha256"
    fetch "https://downloads.videolan.org/pub/videolan/libudfread/libudfread-$udfread_version.tar.xz" \
        "libudfread-$udfread_version.tar.xz" "$udfread_sha512"
    local live=$(sed -n 's/^LIVE555_VERSION := //p' "$v/contrib/src/live555/rules.mak")
    fetch "https://downloads.videolan.org/pub/contrib/live555/live.$live.tar.gz" "live.$live.tar.gz" \
        "$(contrib_sum live555 "live.$live.tar.gz")"
    fetch https://downloads.videolan.org/pub/videolan/aribb25/0.2.7/aribb25-0.2.7.tar.gz aribb25-0.2.7.tar.gz \
        "$(contrib_sum aribb25 aribb25-0.2.7.tar.gz)"
    fetch https://downloads.videolan.org/pub/contrib/goom/goom-2k4-0-src.tar.gz goom-2k4-0-src.tar.gz \
        "$(contrib_sum goom goom-2k4-0-src.tar.gz)"
    fetch https://storage.googleapis.com/google-code-archive-downloads/v2/code.google.com/libtiger/libtiger-0.3.4.tar.gz \
        libtiger-0.3.4.tar.gz "$(contrib_sum tiger libtiger-0.3.4.tar.gz)"
    fetch "https://github.com/mstorsjo/fdk-aac/archive/refs/tags/v$fdk_version.tar.gz" "fdk-aac-$fdk_version.tar.gz" "$fdk_sha256"
    fetch "https://github.com/GPUOpen-LibrariesAndSDKs/AMF/releases/download/v$amf_version/AMF-headers-v$amf_version.tar.gz" \
        "AMF-headers-v$amf_version.tar.gz" "$amf_sha256"
    fetch "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/AMF/v$amf_version/LICENSE.txt" \
        "AMF-LICENSE-v$amf_version.txt" "$amf_license_sha256"
}

step_libs() {
    toolchain_env
    local v=$work/VLCCraft deps=$work/deps b=$work/libs
    rm -rf "$b"; mkdir -p "$b" "$deps"
    log "medialibrary 0.15.0 (static, VLCCraft patches)"
    tar -C "$b" -xjf "$work/sources/medialibrary-0.15.0.tar.bz2"
    (cd "$b/medialibrary-0.15.0"
     for p in "$v"/contrib/src/medialibrary/000*.patch; do patch -p1 <"$p"; done
     meson setup ../ml-build --prefix="$deps" --libdir=lib --default-library=static --buildtype=release \
         -Dlibvlc=disabled -Dtests=disabled -Dlibtool_workaround=true
     ninja -C ../ml-build -j"$jobs" install)

    log "libbluray $bluray_version (shared, with the BD-J jars and libudfread $udfread_version built in)"
    tar -C "$b" -xjf "$work/sources/libbluray-$bluray_version.tar.bz2"
    (cd "$b/libbluray-$bluray_version"
     rm -rf contrib/libudfread; mkdir -p contrib/libudfread
     tar -C contrib/libudfread -xJf "$work/sources/libudfread-$udfread_version.tar.xz" --strip-components=1
     meson setup ../bluray-build --prefix="$deps" --libdir=lib --buildtype=release \
         -Dbdj_jar=enabled -Dfontconfig=enabled -Dfreetype=enabled -Dlibxml2=enabled \
         -Denable_tools=false -Denable_examples=false -Dembed_udfread=true
     ninja -C ../bluray-build -j"$jobs" install)

    log "live555 (static, as VLC's contrib builds it)"
    local live=$(sed -n 's/^LIVE555_VERSION := //p' "$v/contrib/src/live555/rules.mak")
    tar -C "$b" -xzf "$work/sources/live.$live.tar.gz"
    (cd "$b/live"
     chmod -R u+w .
     sed -e 's%C_COMPILER%#C_COMPILER%' -e 's%CPLUSPLUS_COMPILER%#CPLUSPLUS_COMPILER%' -e 's%LIBRARY_LINK%#LIBRARY_LINK%' -i config.linux
     sed -e 's%CPLUSPLUS_FLAGS =%CPLUSPLUS_FLAGS = $(CXXFLAGS)%' -i config.linux
     sed -e 's%COMPILE_OPTS =%COMPILE_OPTS = $(EXTRA_CFLAGS)%' -i config.linux
     sed -e 's%-D_FILE_OFFSET_BITS=64%-D_FILE_OFFSET_BITS=64 -fPIC -DPIC%' -i config.linux
     for p in add-pkgconfig-file expose_server_string file-offset-bits-64; do
         patch -p1 <"$v/contrib/src/live555/$p.patch"
     done
     for d in testProgs mediaServer proxyServer hlsProxy; do
         sed -e 's,all: $(,all: #,' -e 's,install: $,install: #,' -e 's,install ,#install ,' -i "$d/Makefile.tail"
     done
     ./genMakefiles linux
     local env=(C_COMPILER=cc CPLUSPLUS_COMPILER=c++ "LIBRARY_LINK=ar cr " PREFIX="$deps" DESTDIR= LIBDIR="$deps/lib"
                EXTRA_CFLAGS="-fexceptions -DNO_OPENSSL=1 -DXLOCALE_NOT_USED $CFLAGS")
     make -j"$jobs" "${env[@]}"
     make "${env[@]}" install
     make "${env[@]}" install_shared_libraries)

    log "aribb25 0.2.7 (static)"
    tar -C "$b" -xzf "$work/sources/aribb25-0.2.7.tar.gz"
    (cd "$b/aribb25-0.2.7"
     for p in 0001-fix-build-script 0002-fix-libs-include; do patch -p1 <"$v/contrib/src/aribb25/$p.patch"; done
     autoreconf -fi
     ./configure --prefix="$deps" --libdir="$deps/lib" --disable-shared --enable-static --with-pic
     make -j"$jobs" bin_PROGRAMS=
     make bin_PROGRAMS= install)

    log "goom 2k4 (static)"
    tar -C "$b" -xzf "$work/sources/goom-2k4-0-src.tar.gz"
    (cd "$b/goom2k4-0"
     for p in goom2k4-0-memleaks goom2k4-autotools goom2k4-noxmmx goom2k4-mmx-only goom2k4-xmmslibdir clang-emms; do
         patch -p1 <"$v/contrib/src/goom/$p.patch"
     done
     autoreconf -fi -I m4
     ./configure --prefix="$deps" --libdir="$deps/lib" --disable-shared --enable-static --with-pic
     make -j"$jobs"
     make install)

    log "libtiger 0.3.4 (static)"
    tar -C "$b" -xzf "$work/sources/libtiger-0.3.4.tar.gz"
    (cd "$b/libtiger-0.3.4"
     patch -p1 <"$v/contrib/src/tiger/autotools.patch"
     autoreconf -fi
     ./configure --prefix="$deps" --libdir="$deps/lib" --disable-shared --enable-static --with-pic --disable-doc
     make -j"$jobs"
     make install)

    for pc in "$deps"/lib/pkgconfig/{live555,aribb25,libgoom2,tiger}.pc; do
        pc_static "$pc"
    done
    rm -f "$deps"/lib/*.la
    log "fdk-aac $fdk_version headers (not in Debian main; no library is bundled)"
    rm -rf "$deps/fdk"; mkdir -p "$deps/fdk/include/fdk-aac"
    tar -C "$b" -xzf "$work/sources/fdk-aac-$fdk_version.tar.gz"
    install -m644 "$b/fdk-aac-$fdk_version"/cpp/lib{SYS,AACenc,AACdec}/include/*.h "$deps/fdk/include/fdk-aac/"
    log "AMF $amf_version headers"
    rm -rf "$deps/amf"; mkdir -p "$deps/amf/include" "$deps/amf/share/licenses/amf-headers"
    tar -C "$deps/amf/include" -xzf "$work/sources/AMF-headers-v$amf_version.tar.gz" --strip-components=1
    install -m644 "$work/sources/AMF-LICENSE-v$amf_version.txt" "$deps/amf/share/licenses/amf-headers/LICENSE.txt"
}

step_configure() {
    toolchain_env
    cd "$work/VLCCraft"
    ./bootstrap
    rm -rf "$work/build"; mkdir -p "$work/build"; cd "$work/build"
    # AMF headers for the AMD upscaling and frame rate filters.
    CPPFLAGS="-I$work/deps/amf/include" LUAC=luac5.1 "$work/VLCCraft/configure" --prefix=/opt/vlccraft --disable-debug --enable-libplacebo \
        --enable-vulkan --enable-wayland --enable-qt --enable-bluray --enable-avcodec --disable-update-check \
        --disable-addon-runtime --enable-rust --enable-medialibrary
}

step_compile() {
    toolchain_env
    cd "$work/build"
    nice -n 8 make -j"$jobs" RUSTFLAGS="-C panic=abort -C opt-level=z $RUSTFLAGS"
    rm -rf "$work/stage"
    make install DESTDIR="$work/stage"
}

step_helpers() {
    toolchain_env
    local app=$work/helpers v=$work/VLCCraft qt=$work/VLCCraft/modules/gui/qt
    rm -rf "$app"; mkdir -p "$app"/{bin,libexec/vlc,lib/vlc/plugins,share/vlccraft}
    for p in "$v/extras/airplay2" "$v/modules/access/bluray-episodes" "$qt/addons/worker"; do
        CARGO_TARGET_DIR="$work/rust" cargo build --release --locked --manifest-path "$p/Cargo.toml" -j"$CARGO_BUILD_JOBS"
    done
    install -m755 "$work/rust/release/vlccraft-bluray-episodes" "$app/libexec/vlc/"
    install -m755 "$work/rust/release/vlccraft-airplay2" "$app/lib/vlc/"
    install -m755 "$work/rust/release/vlccraft-addon-worker" "$app/bin/"
    for name in episodes tvmaze thesubtitledb; do
        python3 "$qt/scripts/build-bundled-addon.py" build --cargo "$(command -v cargo)" --package "$v/contrib-addons/$name" \
            --output "$work/bundled/$name" --target-dir "$work/wasm" --stamp "$work/bundled/$name.stamp"
    done
    python3 "$qt/scripts/build-bundled-addon.py" install --staged "$work/bundled" \
        --destination "$app/share/vlc/addons/reference" episodes tvmaze thesubtitledb
}

step_go() {
    toolchain_env
    local app=$work/helpers
    mkdir -p "$app"/{lib/vlc/plugins,share/vlccraft}
    CGO_CFLAGS="-O2 -I$work/deps/fdk/include" bash "$work/VLCCraft/extras/airplay2/build-video.sh" "$app"
}

step_mcp() {
    toolchain_env
    cd "$work/VLCCraft/extras/mcp"
    npm ci --ignore-scripts --no-audit --no-fund
    npm run build
    rm -rf "$work/helpers/mcp"
    cp -r dist "$work/helpers/mcp"
}

# Libraries the Arch package bundles in its own lib folder (MKV, MPEG-TS, UPnP,
# ARIB, Kate, MAD, projectM, Lua 5.1). live555, aribb25, goom and libtiger are
# linked statically into their plugins above.
# Debian has no liboggkate (only the kate tools use it, not VLC).
bundled_libs=(libebml libmatroska libdvbpsi libupnp libixml libaribb24 libkate liblua5.1 libmad libftgl libprojectM)

step_assemble() {
    toolchain_env
    local v=$work/VLCCraft stage=$work/stage/opt/vlccraft app=$work/app
    test -s "$stage/lib/vlc/plugins/gui/libqt_plugin.so"
    test -s "$work/helpers/share/vlc/addons/reference/episodes/dist/addon.wasm"
    test -s "$work/helpers/lib/vlc/vlccraft-doubletake"
    test -s "$work/helpers/mcp/server.cjs"
    rm -rf "$app"; mkdir -p "$app"
    cp -a "$stage/." "$app"
    cp -a "$work/helpers/." "$app"
    install -m644 "$v/share/icons/256x256/vlccraft.png" "$app/share/vlccraft/"
    sed -e 's|^Exec=.*|Exec=vlccraft --started-from-file %U|' -e 's|^TryExec=.*|TryExec=vlccraft|' \
        -e 's/^Name=VLCCraft Media Player/Name=VLCCraft/' "$stage/share/applications/vlccraft.desktop" \
        >"$app/share/vlccraft/vlccraft.desktop"
    mkdir -p "$app/share/vlccraft/licenses/liveaction"
    cp "$stage/share/doc/vlc/LICENSE.LiveActionSR" "$stage/share/doc/vlc/NOTICE.md" "$app/share/vlccraft/licenses/liveaction/"
    while IFS= read -r -d "" lua; do luac5.1 -s -o "$lua.new" "$lua"; mv "$lua.new" "$lua"; done \
        < <(find "$app/libexec" -type f -name "*.luac" -print0)
    install -m644 "$v/CREDITS.md" "$app/share/vlccraft/licenses/"
    strip --strip-unneeded "$app/bin/vlccraft-addon-worker"
    rm -f "$app/lib/vlc/plugins/plugins.dat"

    log "Bundling private media libraries"
    local lib file soname pkg
    : >"$work/bundled-packages.txt"
    for lib in "${bundled_libs[@]}"; do
        file=$(ls /usr/lib/x86_64-linux-gnu/"$lib".so.* 2>/dev/null | head -1)
        [[ -n $file ]] || { echo "missing $lib" >&2; exit 1; }
        soname=$(LC_ALL=C readelf -d "$file" | sed -n 's/.*(SONAME).*\[\([^]]*\)\].*/\1/p')
        [[ $soname == "$lib".so.* && $soname != */* ]]
        install -m755 "$(readlink -f "/usr/lib/x86_64-linux-gnu/$soname")" "$app/lib/$soname"
        pkg=$(dpkg -S "/usr/lib/x86_64-linux-gnu/$soname" | head -1 | cut -d: -f1)
        printf '%s %s %s\n' "$lib" "$pkg" "$(dpkg-query -W -f '${Version}' "$pkg")" >>"$work/bundled-packages.txt"
        mkdir -p "$app/share/vlccraft/licenses/$pkg"
        cp "/usr/share/doc/$pkg/copyright" "$app/share/vlccraft/licenses/$pkg/" 2>/dev/null || true
    done
    cp "$work/bundled-packages.txt" "$app/share/vlccraft/packages.txt"
    for f in "$work"/deps/lib/libbluray.so.*; do
        [[ -L $f ]] && continue
        soname=$(LC_ALL=C readelf -d "$f" | sed -n 's/.*(SONAME).*\[\([^]]*\)\].*/\1/p')
        install -m755 "$f" "$app/lib/$soname"
    done
    for p in demux/libmkv_plugin.so demux/libts_plugin.so mux/libmux_ts_plugin.so access/liblive555_plugin.so \
             services_discovery/libupnp_plugin.so; do
        test -s "$app/lib/vlc/plugins/$p" || { echo "missing plugin $p" >&2; exit 1; }
    done

    log "Packaging the application folder (shared with the Arch build)"
    rm -rf "$work/archive"; mkdir -p "$work/archive"
    (cd "$work/archive"
     AMF_INCLUDE=$work/deps/amf/include VLCCRAFT_BDJ_SCRIPT="$here/bdj.sh" bash "$v/extras/package/vlccraft-linux.sh" "$app"
     tar -xzf vlccraft-linux-x86_64.tar.gz)
}

step_package() {
    local app=$work/archive/vlccraft pkgdir=$work/pkg/debian/vlccraft
    test -x "$app/vlccraft" && test -x "$app/bin/vlccraft"
    test -f "$app/lib/vlc/plugins/gui/libqt_plugin.so"
    local plugin
    for plugin in demux/libmkv_plugin.so demux/libts_plugin.so mux/libmux_ts_plugin.so; do
        test -f "$app/lib/vlc/plugins/$plugin" || { echo "Missing plugin $plugin" >&2; exit 1; }
    done
    if find "$app" -iname 'KEYDB*' -o -name 'verified-1.0' | grep -q .; then
        echo 'Private disc or hardware state found in package' >&2; exit 1
    fi
    local bdversion
    bdversion=$(cat "$app/share/java/libbluray.version")
    test -s "$app/lib/libaacs.so.0" && test -s "$app/lib/libbdplus.so.0" &&
        test -x "$app/jre/bin/java" && test -s "$app/jre/lib/server/libjvm.so" &&
        test -s "$app/jre/lib/modules" && test -s "$app/jre/conf/security/java.security" &&
        test -s "$app/share/java/libbluray-j2se-$bdversion.jar" &&
        test -f "$app/lib/vlc/plugins/access/liblibbluray_plugin.so"

    rm -rf "$work/pkg"; mkdir -p "$pkgdir/opt" "$pkgdir/usr/bin" "$pkgdir/usr/share/applications" "$pkgdir/DEBIAN"
    cp -a "$app" "$pkgdir/opt/"
    chmod -R u+w,a+rX,go-w "$pkgdir/opt/vlccraft"
    ln -s /opt/vlccraft/vlccraft "$pkgdir/usr/bin/vlccraft"
    printf '%s\n' '[Desktop Entry]' 'Name=VLCCraft' 'Type=Application' 'Exec=vlccraft %U' \
        'Icon=vlccraft' 'Terminal=false' 'StartupWMClass=vlccraft' \
        'Categories=AudioVideo;Player;' >"$pkgdir/usr/share/applications/vlccraft.desktop"
    local size
    for size in 16x16 32x32 48x48 128x128 256x256; do
        install -Dm644 "$app/share/icons/$size/vlccraft.png" "$pkgdir/usr/share/icons/hicolor/$size/apps/vlccraft.png"
    done
    install -Dm644 "$app/share/icons/vlccraft.svg" "$pkgdir/usr/share/icons/hicolor/scalable/apps/vlccraft.svg"
    install -Dm644 "$here/copyright" "$pkgdir/usr/share/doc/vlccraft/copyright"

    log "Computing Depends with dpkg-shlibdeps"
    local opt=$pkgdir/opt/vlccraft
    mkdir -p "$work/pkg/debian"
    printf 'Source: vlccraft\n\nPackage: vlccraft\nArchitecture: amd64\n' >"$work/pkg/debian/control"
    find "$opt/lib" "$opt/bin" "$opt/libexec/vlc" "$opt/jre" -type f \
        \( -name '*.so*' -o -perm -u+x \) ! -name '*.py' ! -name '*.sh' ! -name vlccraft-airplay-video -print0 |
        xargs -0 file -00 | tr '\0' '\n' | paste - - | awk -F'\t' '$2 ~ /ELF/ {print $1}' >"$work/pkg/elf-files"
    # The bundled libraries are found in the package itself; leave their
    # Debian packages out of Depends (their own dependencies stay in).
    local -a exclude=()
    while read -r _ pkg _; do exclude+=("-x$pkg"); done <"$work/bundled-packages.txt"
    (cd "$work/pkg"
     xargs -d '\n' dpkg-shlibdeps -O --ignore-missing-info "${exclude[@]}" \
         -l"$opt/lib" -l"$opt/lib/vlc" -l"$opt/jre/lib" -l"$opt/jre/lib/server" -S"$pkgdir" \
         <elf-files >shlibs.substvars 2>shlibdeps.log) || { cat "$work/pkg/shlibdeps.log" >&2; exit 1; }
    grep -v 'binaries to look for' "$work/pkg/shlibdeps.log" >&2 || true
    local shlibs
    shlibs=$(sed -n 's/^shlibs:Depends=//p' "$work/pkg/shlibs.substvars")
    # Programs the helpers run and modules Qt loads at run time, which no
    # ELF dependency shows.
    local runtime="bash, coreutils, util-linux, python3, iproute2, iputils-ping, curl, ffmpeg, ca-certificates, qt6-qpa-plugins, qt6-wayland, qt6-svg-plugins, qml6-module-qtquick, qml6-module-qtquick-layouts, qml6-module-qtquick-templates, qml6-module-qtquick-controls, qml6-module-qtqml-models, qml6-module-qtquick-window, qml6-module-qtqml-workerscript, qml6-module-qtqml, libvulkan1, mesa-vulkan-drivers | vulkan-icd"
    local installed
    installed=$(du -sk --exclude=DEBIAN "$pkgdir" | cut -f1)
    cat >"$pkgdir/DEBIAN/control" <<EOF
Package: vlccraft
Version: $version-$debrev
Architecture: amd64
Maintainer: SoloSaftis <209497060+SoloSaftis@users.noreply.github.com>
Installed-Size: $installed
Depends: $shlibs, $runtime
Recommends: zenity, gstreamer1.0-plugins-base, gstreamer1.0-plugins-good, gstreamer1.0-plugins-bad, gstreamer1.0-libav, gstreamer1.0-plugins-ugly
Suggests: iperf3, v4l-utils, avahi-utils, nodejs, pipewire-bin, systemd, udisks2
Section: video
Priority: optional
Homepage: https://github.com/SoloSaftis/VLCCraft
Description: Native multimedia player with private media plugins
 VLCCraft is a VLC 4 based media player with a Qt 6 interface, Blu-ray menus,
 AirPlay, Google Cast and DLNA casting, upscaling and a media library.
 .
 It is installed in /opt/vlccraft with its own libVLC, plugins, Java runtime
 for Blu-ray menus and the MKV, MPEG-TS and UPnP libraries it needs.
EOF
    cat >"$pkgdir/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
    LD_LIBRARY_PATH=/opt/vlccraft/lib:/opt/vlccraft/lib/vlc /opt/vlccraft/libexec/vlc/vlc-cache-gen /opt/vlccraft/lib/vlc/plugins >/dev/null 2>&1 || true
fi
exit 0
EOF
    cat >"$pkgdir/DEBIAN/prerm" <<'EOF'
#!/bin/sh
set -e
rm -f /opt/vlccraft/lib/vlc/plugins/plugins.dat
exit 0
EOF
    chmod 755 "$pkgdir/DEBIAN/postinst" "$pkgdir/DEBIAN/prerm"
    mkdir -p "$work/dist"
    local deb=$work/dist/vlccraft_${version}-${debrev}_amd64.deb
    dpkg-deb --root-owner-group -Zxz --build "$pkgdir" "$deb"
    (cd "$work/dist" && sha256sum "$(basename "$deb")" >SHA256SUMS)
    dpkg-deb -f "$deb" Depends
    ls -l "$deb"
}

steps=(toolchains sources libs configure compile helpers go mcp assemble package)
[[ $# -gt 0 ]] || { sed -n '3,17p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
for s in "$@"; do
    case $s in
        deps) step_deps ;;
        all) for t in "${steps[@]}"; do "step_$t"; done ;;
        toolchains|sources|libs|configure|compile|helpers|go|mcp|assemble|package) "step_$s" ;;
        *) echo "unknown step $s" >&2; exit 2 ;;
    esac
done
