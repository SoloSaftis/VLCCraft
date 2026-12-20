#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Debian version of ../arch/bdj.sh: assemble the private Blu-ray menu runtime
# from Debian's OpenJDK 21 and the libbluray built by build-deb.sh, without
# changing the system's selected Java.
set -euo pipefail
app=$(realpath "${1:?package root}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
jdk=/usr/lib/jvm/java-21-openjdk-amd64
test -s "$jdk/lib/server/libjvm.so"
test -s "$jdk/lib/libawt_xawt.so"
jre="$app/jre"
rm -rf "$jre"
mkdir -p "$jre" "$app/share/java" "$app/share/licenses/libbluray"
# Debian keeps the configuration in /etc and links it into the JDK folder;
# copy the files themselves. The accessibility bridge belongs to another
# package and is left out.
cp -a "$jdk/bin" "$jdk/lib" "$jdk/conf" "$jdk/legal" "$jre/"
rm -rf "$jre/lib/security/cacerts" "$jre/lib/libatk-wrapper.so" "$jre/lib/src.zip" "$jre/lib/ct.sym"
while IFS= read -r -d '' link; do
    target=$(readlink -f "$link" || true)
    if [[ -n $target && -d $target ]]; then
        rm "$link"; cp -rL "$target" "$link"
    elif [[ -n $target && -e $target ]]; then
        cp --remove-destination "$target" "$link"
    else
        rm "$link"  # points into a package that is not installed
    fi
done < <(find "$jre" -type l -print0)
find "$jre/bin" -type f ! -name java ! -name keytool -delete
# Keep the distribution trust store link. Never copy a builder's own roots.
ln -s /etc/ssl/certs/java/cacerts "$jre/lib/security/cacerts"
test -s "$jre/conf/security/java.security"
# Debian ships OpenJDK's licence as the package copyright file.
install -m644 /usr/share/doc/openjdk-21-jre-headless/copyright "$jre/legal/java.base/LICENSE"
test -s "$jre/legal/java.base/LICENSE"
test -s "$jre/lib/modules"
"$jre/bin/java" --list-modules >"$tmp/modules"
grep -q '^java.desktop@21' "$tmp/modules"

version=$(pkg-config --modversion libbluray)
lib=$(pkg-config --variable=libdir libbluray)/libbluray.so
soname=$(LC_ALL=C readelf -d "$lib" | sed -n 's/.*(SONAME).*\[\([^]]*\)\].*/\1/p')
[[ $soname =~ ^libbluray\.so\.[0-9]+$ ]]
install -m755 "$(readlink -f "$lib")" "$app/lib/$soname"
install -m644 /usr/share/common-licenses/LGPL-2.1 "$app/share/licenses/libbluray/LICENSE"
jars=$(pkg-config --variable=prefix libbluray)/share/java
for part in libbluray libbluray-awt; do
    jar="$part-j2se-$version.jar"
    install -m644 "$jars/$jar" "$app/share/java/$jar"
    unzip -l "$app/share/java/$jar" >"$tmp/classes" 2>/dev/null || jar tf "$app/share/java/$jar" >"$tmp/classes"
    grep -q '\.class$' "$tmp/classes"
done
printf '%s\n' "$version" >"$app/share/java/libbluray.version"

# libbluray loads these at run time. Bundle Debian's exact SONAMEs so the
# player finds them without a developer profile, as the Arch package does.
for name in libaacs libbdplus; do
    file=/usr/lib/x86_64-linux-gnu/$name.so.0
    test -e "$file"
    install -m755 "$(readlink -f "$file")" "$app/lib/$name.so.0"
    install -Dm644 /usr/share/common-licenses/LGPL-2.1 "$app/share/licenses/$name/LICENSE"
done
