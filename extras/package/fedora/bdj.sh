#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Fedora counterpart of extras/package/arch/bdj.sh: the private Java runtime for
# Blu-ray menus, libbluray with its BD-J jars, and libaacs/libbdplus, all in the
# package's own folders. Called by vlccraft-linux.sh through VLCCRAFT_BDJ_SCRIPT.
set -euo pipefail
app=$(realpath "${1:?package root}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
jdk=${VLCCRAFT_JDK:-/usr/lib/jvm/java-25-openjdk}

# A Java runtime made from Fedora's JDK with jlink. Keep the system trust
# store as a link, never a copy of the builder's certificates.
jre="$app/jre"
rm -rf "$jre"
"$jdk/bin/jlink" --module-path "$jdk/jmods" --add-modules java.se,jdk.unsupported,jdk.zipfs \
    --strip-debug --no-man-pages --no-header-files --output "$jre"
ln -sfn /etc/pki/java/cacerts "$jre/lib/security/cacerts"
test -s "$jre/conf/security/java.security"
test -s "$jre/legal/java.base/LICENSE"
test -s "$jre/lib/server/libjvm.so"
test -s "$jre/lib/modules"
"$jre/bin/java" --list-modules >"$tmp/modules"
grep -q '^java.desktop@25' "$tmp/modules"

# libbluray as built by build-rpm.sh (lib step) and its BD-J jars.
deps=$(pkg-config --variable=prefix libbluray)
version=$(pkg-config --modversion libbluray)
lib=$(pkg-config --variable=libdir libbluray)/libbluray.so
soname=$(LC_ALL=C readelf -d "$lib" | sed -n 's/.*(SONAME).*\[\([^]]*\)\].*/\1/p')
[[ $soname =~ ^libbluray\.so\.[0-9]+$ ]]
install -m755 "$(readlink -f "$lib")" "$app/lib/$soname"
mkdir -p "$app/share/java" "$app/share/licenses/libbluray"
install -m644 "$deps/../lib-build/libbluray-$version/COPYING" "$app/share/licenses/libbluray/LICENSE"
for part in libbluray libbluray-awt; do
    jar="$part-j2se-$version.jar"
    install -m644 "$deps/share/java/$jar" "$app/share/java/$jar"
    python3 -I -c 'import sys, zipfile; names = zipfile.ZipFile(sys.argv[1]).namelist(); sys.exit(not any(n.endswith(".class") for n in names))' \
        "$app/share/java/$jar"
done
printf '%s\n' "$version" >"$app/share/java/libbluray.version"

# Loaded dynamically by libbluray. RPM Fusion free packages, exact SONAMEs.
for name in libaacs libbdplus; do
    install -m755 "$(readlink -f "/usr/lib64/$name.so.0")" "$app/lib/$name.so.0"
    install -Dm644 "/usr/share/licenses/$name/COPYING" "$app/share/licenses/$name/LICENSE"
done
