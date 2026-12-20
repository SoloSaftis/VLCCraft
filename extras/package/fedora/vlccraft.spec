# SPDX-License-Identifier: GPL-2.0-or-later
# Repack of a VLCCraft build made by build-rpm.sh in a clean Fedora container.
# build-rpm.sh passes vlccraft_version, vlccraft_release and
# vlccraft_private_libs (the SONAMEs bundled in /opt/vlccraft).

Name:           vlccraft
Version:        %{vlccraft_version}
Release:        %{vlccraft_release}%{?dist}
Summary:        Native multimedia player with private media plugins
License:        GPL-2.0-or-later
URL:            https://github.com/SoloSaftis/VLCCraft
Source0:        vlccraft-linux-x86_64.tar.gz
ExclusiveArch:  x86_64

# The build is already stripped and has no runtime search paths.
%global debug_package %{nil}
%global _build_id_links none
%global __brp_strip %{nil}
%global __brp_strip_static_archive %{nil}
%global __brp_strip_comment_note %{nil}
%global __brp_mangle_shebangs %{nil}
%global __brp_python_bytecompile %{nil}
%global __brp_check_rpaths %{nil}
# Libraries in /opt/vlccraft are private: never offer them to other
# packages, and never ask the system for the ones the package brings itself.
%global __provides_exclude_from ^/opt/vlccraft/.*$
%global __requires_exclude ^(%{vlccraft_private_libs})(\\(.*)?$

# Libraries found in the binaries are added automatically. These are used by
# helper scripts or loaded at run time. FFmpeg with all codecs comes from
# RPM Fusion free (ffmpeg and ffmpeg-libs, not ffmpeg-free).
Requires:       bash coreutils util-linux-core glibc python3 iproute iputils curl
Requires:       ca-certificates
Requires:       ffmpeg
Requires:       ffmpeg-libs%{?_isa}
Suggests:       zenity
Suggests:       iperf3
Suggests:       gstreamer1-plugins-base gstreamer1-plugins-good gstreamer1-plugins-bad-freeworld
Suggests:       gstreamer1-plugin-libav gstreamer1-plugins-ugly
Suggests:       v4l-utils avahi-tools nodejs pipewire-utils udisks2

%description
VLCCraft is a VLC 4 based media player with Blu-ray menus, AirPlay, Google
Cast and DLNA casting, a media library and upscaling. It brings its own libVLC
and plugins in /opt/vlccraft and uses the system's Qt and codec libraries.

%prep
%setup -q -c -T
tar -xzf %{SOURCE0} --no-same-owner

%build
# Built by build-rpm.sh.

%install
app=vlccraft
test -x "$app/vlccraft" && test -x "$app/bin/vlccraft"
test -f "$app/lib/vlc/plugins/gui/libqt_plugin.so"
for plugin in demux/libmkv_plugin.so demux/libts_plugin.so mux/libmux_ts_plugin.so; do
    test -f "$app/lib/vlc/plugins/$plugin" || { echo "Missing plugin $plugin" >&2; exit 1; }
done
for lib in libebml.so.5 libmatroska.so.7 libdvbpsi.so.10; do
    test -s "$app/lib/$lib" || { echo "Missing private library $lib" >&2; exit 1; }
done
test -x "$app/libexec/vlc/videosr/probe.py"
test -s "$app/libexec/vlc/videosr/libvlccraft_videosr.so"
test -s "$app/libexec/vlc/vlccraft-disc-match.py"
if find "$app" -iname 'KEYDB*' -o -name 'verified-1.0' | grep -q .; then
    echo 'Private disc or hardware state found in package' >&2
    exit 1
fi
bdversion=$(cat "$app/share/java/libbluray.version")
test -s "$app/lib/libaacs.so.0" && test -s "$app/lib/libbdplus.so.0"
test -x "$app/jre/bin/java" && test -s "$app/jre/lib/server/libjvm.so"
test -s "$app/share/java/libbluray-j2se-$bdversion.jar"
test -s "$app/share/java/libbluray-awt-j2se-$bdversion.jar"
test -f "$app/lib/vlc/plugins/access/liblibbluray_plugin.so"
install -d %{buildroot}/opt %{buildroot}%{_bindir} %{buildroot}%{_datadir}/applications
cp -a "$app" %{buildroot}/opt/
chmod -R a+rX %{buildroot}/opt/vlccraft
ln -s /opt/vlccraft/vlccraft %{buildroot}%{_bindir}/vlccraft
printf '%s\n' '[Desktop Entry]' 'Name=VLCCraft' 'Type=Application' 'Exec=vlccraft %%U' \
    'Icon=vlccraft' 'Terminal=false' 'StartupWMClass=vlccraft' \
    'Categories=AudioVideo;Player;' >%{buildroot}%{_datadir}/applications/vlccraft.desktop
for size in 16x16 32x32 48x48 128x128 256x256; do
    install -Dm644 "$app/share/icons/$size/vlccraft.png" \
        %{buildroot}%{_datadir}/icons/hicolor/$size/apps/vlccraft.png
done
install -Dm644 "$app/share/icons/vlccraft.svg" \
    %{buildroot}%{_datadir}/icons/hicolor/scalable/apps/vlccraft.svg

%post
# Never load a user's libraries or execute GPU driver code as root.
mask=$(env -i PATH=/usr/bin HOME=/nonexistent /usr/bin/setpriv \
    --reuid=nobody --regid=nobody --clear-groups --no-new-privs \
    /usr/bin/timeout 34 /opt/vlccraft/libexec/vlc/videosr/probe.py 2>/dev/null) || mask=unavailable
case "$mask" in
    1) echo 'VLCCraft verified AMD VideoSR.' ;;
    2) echo 'VLCCraft verified NVIDIA VideoSR.' ;;
    3) echo 'VLCCraft verified AMD and NVIDIA VideoSR.' ;;
    *) echo 'No vendor engine verified during install. VLCCraft will check again when AI is enabled.' ;;
esac
:

%files
/opt/vlccraft
%{_bindir}/vlccraft
%{_datadir}/applications/vlccraft.desktop
%{_datadir}/icons/hicolor/*/apps/vlccraft.png
%{_datadir}/icons/hicolor/scalable/apps/vlccraft.svg

%changelog
* Sun Dec 20 2026 SoloSaftis <209497060+SoloSaftis@users.noreply.github.com> - 1.1.1-1
- First Fedora package: VLCCraft 1.1.1 built on Fedora 45
