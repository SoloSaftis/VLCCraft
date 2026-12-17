#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Exercise the staging audit with an unstripped prefix and a missing SONAME.
set -euo pipefail
runtime=$(dirname "$0")/runtime.sh
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
mkdir -p "$root"/{bin,lib/pkgconfig,lib/vlc/plugins/gui,libexec/vlc}
cp /usr/bin/true "$root/bin/vlccraft"
echo 'Name: vlc-plugin' >"$root/lib/pkgconfig/vlc-plugin.pc"
echo 'int test_symbol(void) { return 1; }' |
    cc -shared -fPIC -x c - -Wl,-soname,libvlccraft_audit_test.so.1 -o "$root/lib/libvlccraft_audit_test.so.1"
echo 'extern int test_symbol(void); int plugin(void) { return test_symbol(); }' |
    cc -shared -fPIC -x c - -L"$root/lib" -l:libvlccraft_audit_test.so.1 \
       -o "$root/lib/vlc/plugins/gui/libqt_plugin.so"
"$runtime" audit "$root"
rm "$root/lib/libvlccraft_audit_test.so.1"
if "$runtime" audit "$root" >"$root/errors" 2>&1; then
    echo 'Missing plugin dependency went undetected' >&2
    exit 1
fi
grep -q 'libvlccraft_audit_test.so.1 => not found' "$root/errors"
