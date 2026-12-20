# VLCCraft for Fedora

A native x86-64 package for Fedora 45, built against Fedora's own libraries
(Qt 6.12, glibc 2.44) and RPM Fusion's full FFmpeg. The player, its libVLC and
plugins go to `/opt/vlccraft`, with the launcher `/usr/bin/vlccraft`, a menu
entry and icons. No separate VLC is needed.

## Install

Fedora's own `ffmpeg-free` cannot play H.264, HEVC and several other formats.
Enable RPM Fusion free and switch to its full FFmpeg first:

```sh
sudo dnf install https://mirrors.rpmfusion.org/free/fedora/rpmfusion-free-release-$(rpm -E %fedora).noarch.rpm
sudo dnf swap ffmpeg-free ffmpeg --allowerasing
```

Check the package against `SHA256SUMS`, then install it. dnf installs the
libraries it needs from Fedora and RPM Fusion:

```sh
sha256sum -c SHA256SUMS
sudo dnf install ./vlccraft-1.1.1-1.fc45.x86_64.rpm
vlccraft
```

To check the installed player (about three minutes, no window, nothing sent
over the network):

```sh
bash /opt/vlccraft/share/vlccraft/tools/check-vlccraft.sh
```

To remove it: `sudo dnf remove vlccraft`.

Optional extras, installed separately: `zenity` (AirPlay video pairing
dialog), the GStreamer plugins from Fedora and RPM Fusion (AirPlay video),
`avahi-tools`, `nodejs` (local MCP server), `udisks2` (disc ejection). Disc
keys and proprietary GPU runtimes are not included.

## What the package brings itself

Like the Arch package, it keeps private copies in `/opt/vlccraft/lib` of the
MKV and MPEG-TS libraries (libebml, libmatroska, libdvbpsi), UPnP, live555,
ARIB, Kate, MAD, projectM, FTGL and Lua 5.1. It also brings:

- medialibrary 0.15.0 with VLCCraft's patches (static),
- libbluray 1.5.0 with its BD-J jars, because Fedora's 1.4.0 predates the
  Java 25 fixes of 1.4.1 and Fedora 45 has no older Java,
- a Java 25 runtime for Blu-ray menus, made from Fedora's OpenJDK with jlink,
- libaacs and libbdplus from RPM Fusion free,
- Goom 2k4 (visualization), which Fedora does not package, linked statically.

## Build

Use a clean `fedora:45` container. From the source checkout:

```sh
mkdir -p ../fedora-work
docker run --rm --cpus=8 --memory=7g -v "$PWD":/src:ro -v "$PWD/../fedora-work":/work \
    -e VLCCRAFT_REVISION="$(git rev-parse --short=11 HEAD)" \
    fedora:45 bash /src/extras/package/fedora/build-rpm.sh
```

Run as root in the container, `build-rpm.sh` enables RPM Fusion free, installs
the build dependencies with dnf, then builds everything as a regular user that
owns the work folder: medialibrary, libbluray and Goom from their checked
release tarballs, VLCCraft (`/opt/vlccraft`, the same configure options as the
Arch release), the Rust, Go and Node.js helpers, the archive made by
`extras/package/vlccraft-linux.sh`, and finally the package with `rpmbuild`.
The package, `SHA256SUMS` and the list of its requirements are written to
`dist/` in the work folder. It needs network access for the source tarballs,
Rust crates, Go modules and npm packages.

Single steps, for example after changing the source:
`build-rpm.sh compile`, then `assemble` and `rpm`. The steps are `deps`,
`prepare`, `lib`, `configure`, `compile`, `helpers`, `go`, `mcp`, `assemble`
and `rpm`. `JOBS` (default 6) and `CARGO_BUILD_JOBS` (default 4) set the
parallel jobs.

rpm adds the system libraries the binaries use as requirements. The libraries
the package brings itself are excluded, and nothing in `/opt/vlccraft` is
offered to other packages.
