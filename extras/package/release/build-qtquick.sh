#!/usr/bin/env bash
# Rebuild the matching Qt Quick library so Linux releases include our Qt fixes.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
qt_prefix=${QT_ROOT_DIR:?QT_ROOT_DIR must point to the installed Qt SDK}
version=$("$qt_prefix/bin/qmake" -query QT_VERSION)
archive="qtdeclarative-everywhere-src-$version.tar.xz"
patch_dir="$root/contrib/src/qtdeclarative"
checksum=$(awk -v archive="$archive" '$2 == archive { print $1 }' "$patch_dir/SHA512SUMS")
[[ -n "$checksum" ]] || { echo "No verified Qt Declarative source for Qt $version" >&2; exit 1; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
curl --fail --location --retry 3 \
    "https://download.qt.io/archive/qt/${version%.*}/$version/submodules/$archive" \
    -o "$work/$archive"
printf '%s  %s\n' "$checksum" "$work/$archive" | sha512sum -c -
tar -xJf "$work/$archive" -C "$work"
source_dir="$work/qtdeclarative-everywhere-src-$version"
patch -d "$source_dir" -p1 < "$patch_dir/0001-QtQuick-parent-pixmap-cache-timer-to-application.patch"
cmake -S "$source_dir" -B "$work/build" -G Ninja \
    -DCMAKE_PREFIX_PATH="$qt_prefix" -DCMAKE_BUILD_TYPE=Release \
    -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF \
    -DQT_BUILD_EXAMPLES_BY_DEFAULT=OFF -DQT_BUILD_TOOLS_BY_DEFAULT=OFF
# Qt Quick uses private QML interfaces. Keep its feature configuration equal to
# the binary SDK rather than installing a differently configured replacement.
for module in qml quick; do
    name="Qt${module^}"
    cmp "$work/build/src/$module/qt$module-config.h" "$qt_prefix/include/$name/qt$module-config.h"
    cmp "$work/build/src/$module/qt$module-config_p.h" \
        "$qt_prefix/include/$name/$version/$name/private/qt$module-config_p.h"
done
cmake --build "$work/build" --target Quick --parallel "${JOBS:-4}"

# Other Qt Declarative libraries built as dependencies stay local.
mkdir "$work/runtime"
cp "$work/build/lib/libQt6Quick.so.$version" "$work/runtime/"
# Keep the installed library relocatable and remove build-tree search paths.
patchelf --set-rpath '$ORIGIN' "$work/runtime/libQt6Quick.so.$version"
install -m 755 "$work/runtime/libQt6Quick.so.$version" "$qt_prefix/lib/libQt6Quick.so.$version"
