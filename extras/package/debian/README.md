# Debian package

Native VLCCraft package for Debian 13 (trixie) on x86-64, built against
Debian's own libraries (Qt 6.8, FFmpeg 7.1, libplacebo 7.349).

## Install

Download `vlccraft_1.1.1-1_amd64.deb` and `SHA256SUMS` from the release into
one folder, then:

```sh
sha256sum -c SHA256SUMS
sudo apt install ./vlccraft_1.1.1-1_amd64.deb
```

Write the `./`: without it apt looks for a package of that name in the
repositories. apt installs everything the player needs from Debian's main
repository; no other repository has to be enabled. Start VLCCraft from the
applications menu or with `vlccraft`.

To check the installed player (about three minutes, no window, nothing sent
over the network):

```sh
bash /opt/vlccraft/share/vlccraft/tools/check-vlccraft.sh
```

Remove it with `sudo apt remove vlccraft`.

Notes:

- AirPlay video needs the GStreamer plugins and zenity, which apt installs as
  recommended packages. If you install with `--no-install-recommends`, add
  them with `sudo apt install gstreamer1.0-plugins-good gstreamer1.0-plugins-bad
  gstreamer1.0-plugins-ugly gstreamer1.0-libav zenity`.
- Casting finds AirPlay, Google Cast and DLNA devices on the local network.
  If a firewall is active, allow multicast DNS (UDP 5353) and SSDP (UDP 1900)
  on the local network.
- The local MCP server needs Node.js 22 or newer; Debian 13 has Node.js 20,
  so it is not available with Debian's `nodejs`.
- The package is installed in `/opt/vlccraft` with its own libVLC, plugins,
  Java runtime for Blu-ray menus, libbluray, and the MKV, MPEG-TS and UPnP
  libraries. It does not change your system's VLC or Java.

## Build

The build runs in a fresh `debian:trixie` container with Docker and writes
nothing outside the work folder you name:

```sh
extras/package/debian/build-in-docker.sh ~/vlccraft-debian
```

The package and `SHA256SUMS` are written to `~/vlccraft-debian/dist`. It takes
about an hour; the container is limited to 8 CPUs and 7 GB of memory (set
`CPUS`, `MEMORY` and `JOBS` to change that). Run single steps again with
`build-in-docker.sh WORK STEP...`; the steps are listed in `build-deb.sh`.

Without Docker, on a Debian 13 system or container: run
`build-deb.sh deps` as root, then `SRC=/path/to/VLCCraft WORK=/path/to/work
build-deb.sh all` as a regular user.

What the build uses:

- Debian 13 main for every system library and the build tools.
- Rust, Go and Node.js from their official releases (rustup, go.dev,
  nodejs.org; versions and checksums are pinned in `build-deb.sh`), because
  Debian's are older than VLCCraft needs.
- Built from checksum-verified official sources: medialibrary 0.15.0 with
  VLCCraft's patches (static), libbluray 1.5.1 with its BD-J jars and
  libudfread 1.2.0 built in (Debian has libbluray 1.3.4 and libudfread 1.1.2),
  and live555, aribb25, goom and libtiger with VLC's contrib patches (static,
  not in Debian). The AMF 1.5.3 and fdk-aac 3.0.0 headers are used at build
  time only; no AMD or fdk-aac library is bundled. AirPlay receiving of
  AAC-ELD audio uses `libfdk-aac2` if it is installed (Debian non-free).
- Bundled from Debian into `/opt/vlccraft/lib`, as the Arch package does:
  libebml, libmatroska, libdvbpsi, libupnp, libixml, libaribb24, libkate,
  liblua5.1, libmad, libftgl, libprojectM, libaacs, libbdplus, and OpenJDK 21
  in `/opt/vlccraft/jre`.

`Depends` is computed from the binaries with `dpkg-shlibdeps`, plus the
programs the helpers call and the Qt modules loaded at run time.
