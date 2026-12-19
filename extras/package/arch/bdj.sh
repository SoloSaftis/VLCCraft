#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Assemble the private menu runtime from distribution files, without
# installing a system JVM or changing archlinux-java's selected runtime.
set -euo pipefail
app=$(realpath "${1:?package root}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
read -r url sha < <(pacman -Spdd --print-format '%l %h' jre21-openjdk)
[[ $sha =~ ^[a-f0-9]{64}$ ]]
pkg=${VLCCRAFT_JRE_PACKAGE:-"$tmp/jre.pkg"}
if [[ -z ${VLCCRAFT_JRE_PACKAGE:-} ]]; then
    curl -fsSL --proto '=https,file' --proto-redir '=https' --retry 2 "$url" -o "$pkg"
fi
echo "$sha  $pkg" | sha256sum -c -
bsdtar -xf "$pkg" -C "$tmp" usr/lib/jvm/java-21-openjdk etc/java21-openjdk usr/share/licenses/java21-openjdk
jre="$app/jre"
mkdir -p "$jre" "$app/share/java" "$app/share/licenses/libbluray"
cp -a "$tmp/usr/lib/jvm/java-21-openjdk/"{bin,lib} "$jre/"
cp -a "$tmp/etc/java21-openjdk" "$jre/conf"
cp -a "$tmp/usr/share/licenses/java21-openjdk" "$jre/legal"
# Retain the distro trust-store link. Never copy a builder's personal roots.
test -s "$jre/conf/security/java.security"
test -s "$jre/legal/java.base/LICENSE"
test -s "$jre/lib/server/libjvm.so"
"$jre/bin/java" --list-modules >"$tmp/modules"
grep -q '^java.desktop@21' "$tmp/modules"
version=$(pkg-config --modversion libbluray)
lib=$(pkg-config --variable=libdir libbluray)/libbluray.so
soname=$(LC_ALL=C readelf -d "$lib" | sed -n 's/.*(SONAME).*\[\([^]]*\)\].*/\1/p')
[[ $soname =~ ^libbluray\.so\.[0-9]+$ ]]
install -m755 "$lib" "$app/lib/$soname"
install -m644 /usr/share/licenses/spdx/LGPL-2.1-only.txt "$app/share/licenses/libbluray/LICENSE"
for part in libbluray libbluray-awt; do
    jar="$part-j2se-$version.jar"
    install -m644 "/usr/share/java/$jar" "$app/share/java/$jar"
    bsdtar -tf "$app/share/java/$jar" >"$tmp/classes"
    grep -q '\.class$' "$tmp/classes"
done
printf '%s\n' "$version" >"$app/share/java/libbluray.version"

# These libraries are loaded dynamically by libbluray. Bundle the exact
# SONAMEs so the extracted player also works without a developer profile.
for name in libaacs libbdplus; do
    read -r url sha < <(pacman -Spdd --print-format '%l %h' "$name")
    [[ $sha =~ ^[a-f0-9]{64}$ ]]
    pkg="$tmp/$name.pkg"
    if [[ -n ${VLCCRAFT_DISC_PACKAGES:-} ]]; then
        pkg="$VLCCRAFT_DISC_PACKAGES/$name.pkg"
    else
        curl -fsSL --proto '=https,file' --proto-redir '=https' --retry 2 "$url" -o "$pkg"
    fi
    echo "$sha  $pkg" | sha256sum -c -
    bsdtar -xf "$pkg" -C "$tmp" "usr/lib/$name.so.0*"
    install -m755 "$tmp/usr/lib/$name.so.0" "$app/lib/$name.so.0"
    install -Dm644 /usr/share/licenses/spdx/LGPL-2.1-only.txt "$app/share/licenses/$name/LICENSE"
done
