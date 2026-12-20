<div align="center">

# VLCCraft

**Play a disc at your desk. Send the next episode to the living room.**

A desktop media player built on VLC 4, with disc navigation,<br>
GPU upscaling and live playback statistics.

<br>

<a href="#wireless-playback"><img src="doc/badges/google-cast.png" alt="Google Cast" height="44"></a>
&nbsp;&nbsp;&nbsp;&nbsp;
<a href="#wireless-playback"><img src="doc/badges/airplay.svg" alt="Apple AirPlay 2" height="44"></a>
&nbsp;&nbsp;&nbsp;&nbsp;
<a href="#wireless-playback"><img src="doc/badges/dlna.png" alt="DLNA and UPnP" height="44"></a>

<br>

**[Downloads](https://github.com/SoloSaftis/VLCCraft/releases)** &nbsp;·&nbsp;
[Casting](#wireless-playback) &nbsp;·&nbsp;
[Playback quality](#playback-quality) &nbsp;·&nbsp;
[Music visualizers](#audio-visualizations)

[Install on Linux](#installing-on-linux) &nbsp;·&nbsp;
[Install on Windows](#installing-on-windows) &nbsp;·&nbsp;
[Build on Linux](#building-on-arch-linux--cachyos)

<br>

<sub>Unofficial Google Cast and AirPlay 2 integrations for Linux and Windows, and DLNA/UPnP casting on Linux.<br>
No endorsement or certification by Google, Apple, the Digital Living Network Alliance or the Open Connectivity Foundation.</sub>

</div>

<br>

![VLCCraft opening screen with Open media centered over a mountain sunset](doc/screenshots/idle.png)

<br>

## Start watching

| Platform | Get the player |
| --- | --- |
| **Linux** · x86-64 | [VLCCraft 1.1.1](https://github.com/SoloSaftis/VLCCraft/releases/tag/1.1.1-linux) for Arch Linux, CachyOS, Debian 13 and Fedora 45 · [How to install](#installing-on-linux) |
| **Windows** · x64 | [VLCCraft 1.1.0](https://github.com/SoloSaftis/VLCCraft/releases/tag/1.1.0-windows) as a portable ZIP or MSIX installer · [How to install](#installing-on-windows) · [HDR setup](#hdr-on-windows-11) |

**Open a file or a disc.** Choose **Open media** for a file or **Open Disc** for a DVD or Blu-ray.

**TV series on disc.** Let the disc scan finish, then open **Episodes**. When a disc can be identified, VLCCraft adds episode names to the playlist numbers.

**Repeat and loop.** **Repeat** on the bottom bar cycles through the queue, one item and off. To practice a scene or replay a line, click **A–B** at the start and again at the end; click a third time to clear the loop. Segment looping requires seekable media.

<br>

### Wireless playback

<p>
<img src="doc/badges/google-cast.png" alt="Google Cast" height="32">
&nbsp;&nbsp;
<img src="doc/badges/airplay.svg" alt="Apple AirPlay 2" height="32">
&nbsp;&nbsp;
<img src="doc/badges/dlna.png" alt="DLNA and UPnP" height="32">
</p>

1. Put the player and the receiver on the same network.
2. Open **Cast** and wait for discovery to finish.
3. Select the receiver, then choose **Google Cast**, **AirPlay 2** or **DLNA**. The menu lists the modes each receiver offers.
4. If the TV shows a four-digit AirPlay code, type it into the box that opens on the computer. The pairing is remembered.
5. Select **This computer** to return to local playback.

On Windows, allow the player and its sender programs when Windows Firewall asks, then select the receiver again.

For discs, choose the episode or feature locally. The upper-right panel shows the outgoing format, the encoder target and the measured throughput.

| Output | What to expect |
| --- | --- |
| **Google Cast** | Video and audio on a compatible TV or streamer, or audio on supported speakers and receivers. |
| **AirPlay 2** | [Video with audio, or audio only](extras/airplay2/README.md#video-and-audio), depending on the receiver. |
| **DLNA** · Linux | Video and audio on a DLNA TV, or audio on a DLNA receiver or speaker. Pause, seeking and the title reach the TV. |
| **4K UHD** | Choose **Recording, Casting & Streaming Out → Casting → Cast quality → 4K UHD (2160p)**. The PC can scale video and encode HEVC with stereo sound. **Medium** is less demanding. |

**How DLNA picks a format.** Files the device lists are sent unchanged. Others are converted to a format it lists, or to MPEG-2 video and LPCM audio, which every DLNA certified device plays.

**4K and upscaling.** A 4K stream can come from an upscaled source; the source and outgoing resolutions are listed separately. Receiver support, network speed and the available encoding hardware decide which modes work. See [disc compatibility](doc/bluray-playback.md#remote-playback-from-linux).

<sub>Google Cast is a trademark of Google LLC. AirPlay is a trademark of Apple Inc. DLNA is a trademark of the Digital Living Network Alliance. UPnP is a trademark of the Open Connectivity Foundation.</sub>

<br>

## Inside the player

| Playback | Seek preview |
| --- | --- |
| ![Beyond the Ridge playing above the compact toolbar](doc/screenshots/player.png) | ![A thumbnail shows the frame at 2 minutes 45 seconds](doc/screenshots/seek-preview.png) |
| Jump ten seconds either way with the buttons beside Play. | Hover over the timeline to preview a scene before you jump. |

| Library | Play queue |
| --- | --- |
| ![Recent files in the left sidebar](doc/screenshots/library.png) | ![The queue, bookmarks and chapters on the right](doc/screenshots/queue.png) |
| Reopen a recent file, browse music and videos, or manage playlists. | Reorder media or switch to the Bookmarks and Chapters tabs. |

| Track selection | Playback settings |
| --- | --- |
| ![Video, audio and subtitle tabs in a single track picker](doc/screenshots/tracks.png) | ![Playback settings open above the gear on the left](doc/screenshots/settings.png) |
| Choose video, audio and subtitle tracks from one menu. | Set a sleep timer or adjust video, audio and subtitles. The panel opens on the same side as the gear. |

### Playback quality

![Playback quality overlay comparing two video and two audio tracks](doc/screenshots/playback-quality.png)

Click the resolution badge above the video or choose **Show playback quality** in the audio or video track picker. **Compare available tracks** shows alternatives when the file contains multiple streams. Checkmarks identify the streams playing now. VLCCraft reads the stream metadata and the renderer’s HDR status. A filename alone never enables an HDR label.

Video tracks appear in descending order of pixel count, followed by HDR metadata, bitrate and frame rate. Audio tracks are grouped by how well they fit the current output, then ordered by channel count, lossless encoding, bitrate and sample rate. When a movie starts, VLCCraft selects the highest-ranked eligible embedded audio track. Ties keep the original selection. Set a preferred audio language to limit automatic changes to that language. Without a language preference the highest-ranked track may be in another language. Explicit track choices take priority. Changing outputs during playback reorders the list and leaves your selection alone.

On Linux, install `pactl` (Arch package `libpulse`) for output matching. For HDMI, VLCCraft matches the active sink to the audio capabilities reported by the kernel in `/proc/asound`. The device’s advertised formats and the active PCM profile describe the output setup. Neither confirms that the receiver is decoding a particular bitstream. If the output is unknown, ranking uses the media metadata alone.

A windowed player fits the video or local cover art to the available screen area, allowing room for controls. To keep a fixed window size, set **Resize window to fit video or cover art** to **Never** in Preferences.

### Audio visualizations

Play a song and open **Audio → Visualizations → Classic visualizations**. The stereo **VU meter** shows the left and right channels independently. Each needle follows the average signal level in dBFS, while the orange markers show peaks.

![Stereo VU meter with two needles, peak markers and a 24-bit FLAC track](doc/screenshots/stereo-meter.png)

| Goom | Prism |
| --- | --- |
| ![Ribbons of blue and red plasma in Goom](doc/screenshots/goom.png) | ![A kaleidoscope of interlocking neon lines in Prism](doc/screenshots/prism.png) |
| Flowing plasma responds to the beat. | An original kaleidoscope inspired by projectM. |

| Spectrometer | Scope |
| --- | --- |
| ![A circular spectrometer with a sweeping radial trace](doc/screenshots/spectrometer.png) | ![A green waveform across the oscilloscope grid](doc/screenshots/scope.png) |
| See the frequency bands arranged around a dial. | Follow the waveform of the playing audio. |

| Spectrum | 3D spectrum |
| --- | --- |
| ![Multicolored frequency bars in Spectrum](doc/screenshots/spectrum.png) | ![Pink and blue ridges in 3D spectrum](doc/screenshots/spectrum-3d.png) |
| Compare the strength of different frequencies. | Watch the spectrum move in perspective. |

Saved classic selections migrate to these scenes. Prism does not load projectM presets.

#### More scenes

Choose **Orbit**, **Neon Horizon** or **Silk** directly under **Audio → Visualizations**.

| Orbit | Neon Horizon | Silk |
| --- | --- | --- |
| ![Orbit's circular spectrum](doc/screenshots/visualizer.png) | ![Neon Horizon's sunset, mountains and grid](doc/screenshots/neon-horizon.png) | ![Flowing ribbons in Silk](doc/screenshots/silk.png) |

**Audio → Show track quality** toggles track details. VLCCraft shows the codec, sample rate, channel count and, when available, source bit depth or bitrate. Playback settings also include the scene selector and the timeline waveform.

Animation follows the window’s render loop, including on 240 Hz displays. Frame delivery depends on the compositor and GPU load. Choose **Album art** for a still view.

The scenes use Qt’s GPU renderer and analyze decoded audio locally. An adaptive classifier learns the balance of bass, mids and treble for color changes in Orbit and Silk. No model download, microphone, network service or ROCm installation is needed. Software rendering falls back to artwork. Reduced motion freezes the animation.

## Setup and development

- [AI & MCP setup](extras/mcp/README.md) for the optional local server, which requires Node.js 22 or newer
- [Building for Windows](doc/BUILD-win32.md), [AirPlay senders](extras/airplay2/README.md) and [MSIX packaging](extras/package/release/MSIX.md)
- [Licenses, attribution and upstream sources](CREDITS.md)

## Building on Arch Linux / CachyOS

The autotools build works with the distribution's packages; Meson is not
needed. Build outside the source tree and install to a private prefix, never
over a system VLC.

For media plugins that should survive system package cleanup, use the
[private runtime and pacman package instructions](extras/package/arch/README.md).

```sh
./bootstrap
src="$PWD"
mkdir ../VLCCraft-build && cd ../VLCCraft-build
LUAC=luac5.1 "$src/configure" \
    --prefix="$PWD/install" --disable-debug \
    --enable-qt --enable-wayland \
    --enable-libplacebo --enable-vulkan \
    --enable-avcodec --enable-bluray \
    --disable-update-check --disable-addon-runtime
make -j"$(nproc)"
make install
```

Notes:

- `LUAC=luac5.1`: the Lua scripts must be compiled with the Lua 5.1 compiler.
- The Vulkan output needs the Vulkan headers (`vulkan-headers`), not only the
  loader. Without the package, point `CPPFLAGS=-I<dir>/include` at a copy of
  [Khronos' Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers).
- The library pages need VideoLAN's medialibrary 0.15.0 with the patches in
  `contrib/src/medialibrary`. It is not in the Arch repositories. Build it
  with Meson (`meson`, `ninja`) as a static library and point `PKG_CONFIG_PATH`
  at it before running `configure`; without it the player is built without a
  media library:

  ```sh
  curl -LO https://code.videolan.org/videolan/medialibrary/-/archive/0.15.0/medialibrary-0.15.0.tar.bz2
  sha512sum medialibrary-0.15.0.tar.bz2   # compare with contrib/src/medialibrary/SHA512SUMS
  mkdir ml && tar -xjf medialibrary-0.15.0.tar.bz2 -C ml --strip-components=1 && cd ml
  for p in "$src"/contrib/src/medialibrary/000*.patch; do patch -p1 < "$p"; done
  meson setup build --prefix="$PWD/install" --libdir=lib --default-library=static \
      --buildtype=release -Dlibvlc=disabled -Dtests=disabled -Dlibtool_workaround=true
  ninja -C build install
  export PKG_CONFIG_PATH="$PWD/install/lib/pkgconfig"
  ```
- `--disable-addon-runtime` leaves out the add-on worker, which needs Rust and
  downloads crates. Leave the option out to build it.
- `--disable-debug` also turns assertions off.

### Optional Rust waveform scanner on Linux

For the Qt player, add `--enable-rust` to the configure command above in a
fresh build directory. This enables VLC's Rust modules and uses Rust for
peak calculation when scanning local audio files. The scanner uses only the
Rust standard library and works with the add-on runtime disabled. The
default build keeps the C++ implementation. Streaming audio continues to
use the progressive C++ scanner in either build.

### Packaging on Linux

To package a native build, stage the install from the build directory and run the packaging script. Use the same absolute prefix you passed to configure.

```sh
make install DESTDIR="$PWD/stage"
"$src/extras/package/vlccraft-linux.sh" "$PWD/stage$PWD/install"
```

Run it from the build tree with `./vlccraft`, or from the prefix with
`install/bin/vlccraft`.

## Installing on Linux

Download the files for your distribution and `SHA256SUMS` from the
[Linux release page](https://github.com/SoloSaftis/VLCCraft/releases/tag/1.1.1-linux)
into one folder, open a terminal there and check them first:

```sh
sha256sum --check --ignore-missing SHA256SUMS
```

### Arch Linux and CachyOS

```sh
sudo pacman -U ./vlccraft-1.1.1-1-x86_64.pkg.tar.zst
```

To install without root, extract the `arch-linux` archive and run
`vlccraft/install-user.sh vlccraft-1.1.1-arch-linux-x86_64.tar.gz`. It installs
into `~/.local/opt/vlccraft` and keeps the previous version.

### Debian 13 (trixie)

```sh
sudo apt install ./vlccraft_1.1.1-1_amd64.deb
```

Write the `./`, or apt looks for a package of that name in the repositories.
Everything the player needs comes from Debian's main repository. See the
[Debian package notes](extras/package/debian/README.md).

### Fedora 45

Fedora's own `ffmpeg-free` cannot play H.264, HEVC and several other formats.
Enable RPM Fusion free and switch to its full FFmpeg first, then install:

```sh
sudo dnf install https://mirrors.rpmfusion.org/free/fedora/rpmfusion-free-release-$(rpm -E %fedora).noarch.rpm
sudo dnf swap ffmpeg-free ffmpeg --allowerasing
sudo dnf install ./vlccraft-1.1.1-1.fc45.x86_64.rpm
```

See the [Fedora package notes](extras/package/fedora/README.md).

### Firewall

Casting needs the receiver to reach the computer. Debian has no firewall by
default, and Fedora Workstation already allows these ports. With a firewall
that blocks incoming connections, such as ufw on Arch Linux or CachyOS, allow
them from your receivers only:

| Casting | Allow in from the receiver |
| --- | --- |
| **Google Cast** | TCP 8010 |
| **AirPlay 2** | UDP 8011–8012 |
| **DLNA** | TCP 7070, and UDP for the answers to the device search |

Discovery itself (multicast DNS on UDP 5353, SSDP on UDP 1900) is usually
allowed already. With ufw, replace `192.168.1.50` with the receiver's address
and repeat for each receiver:

```sh
sudo ufw allow in proto tcp from 192.168.1.50 to any port 8010 comment 'VLCCraft Google Cast'
sudo ufw allow in proto udp from 192.168.1.50 to any port 8011:8012 comment 'VLCCraft AirPlay'
sudo ufw allow in proto tcp from 192.168.1.50 to any port 7070 comment 'VLCCraft DLNA'
sudo ufw allow in proto udp from 192.168.1.50 comment 'VLCCraft DLNA discovery'
```

With firewalld:

```sh
sudo firewall-cmd --permanent --add-rich-rule='rule family=ipv4 source address=192.168.1.50 port port=8010 protocol=tcp accept'
sudo firewall-cmd --permanent --add-rich-rule='rule family=ipv4 source address=192.168.1.50 port port=8011-8012 protocol=udp accept'
sudo firewall-cmd --permanent --add-rich-rule='rule family=ipv4 source address=192.168.1.50 port port=7070 protocol=tcp accept'
sudo firewall-cmd --permanent --add-rich-rule='rule family=ipv4 source address=192.168.1.50 protocol value=udp accept'
sudo firewall-cmd --reload
```

If a receiver is missing from **Cast**, or it is listed but never starts
playing, check these rules first.

### Check the installation

```sh
bash /opt/vlccraft/share/vlccraft/tools/check-vlccraft.sh
```

It checks the player, its plugins and add-ons, AirPlay and DLNA casting
against stand-in receivers, in about three minutes and without opening a
window. See [`tools/README.md`](tools/README.md) for more checks.

## Installing on Windows

VLCCraft 1.1.0 runs on 64-bit Windows 10 and 11. Download it from the [Windows release page](https://github.com/SoloSaftis/VLCCraft/releases/tag/1.1.0-windows). Each file has a `.sha256` file beside it. Compare it with `Get-FileHash <file>` in PowerShell.

**Portable ZIP, recommended**

1. Download `vlccraft-1.1.0-windows-x86_64.zip`.
2. Extract the whole archive, for example to `%LOCALAPPDATA%\Programs\VLCCraft`. Keep the folder together: the player needs the `plugins` and `airplay` folders beside it.
3. Open `vlccraft.exe`. Windows SmartScreen can warn about an unrecognized app because the build is not signed by a trusted publisher. Choose **More info**, then **Run anyway**, only for a download whose checksum matches.

Nothing is written outside your user profile. To update, extract a newer version to a new folder. To remove the player, delete the folder. Settings are in `%APPDATA%\vlccraft`.

**MSIX installer**

The MSIX holds the same files and adds a Start menu entry and clean removal through Windows Settings. It is signed with a self-signed development certificate, published beside it as a `.cer` file, which Windows does not trust by default. Installing it requires adding that certificate to **Local Machine → Trusted People**, which is a trust decision for your whole computer. Check the certificate fingerprint against the release notes first, never add it to Trusted Root Certification Authorities, and use the ZIP if in doubt. Each release uses a new certificate.

**First start**

- **Casting**: Windows Firewall asks once for `vlccraft.exe` and once for each sender program (`vlccraft-airplay2.exe`, `vlccraft-doubletake.exe`). Allow them on private networks. If a first attempt times out while the question is open, select the receiver again. Computers with VMware, Hyper-V or WSL network adapters are supported.
- **AirPlay 2** offers **Audio Only** and **Video + Audio**. A 4K film at 24 frames per second is sent as 4K HEVC to a Samsung S90D when the graphics driver has an HEVC encoder, and Google Cast does the same for the Google TV Streamer. Other video is sent as 1080p H.264. The panel in the top right corner shows the format, target and measured rate while casting. Pairings are stored in `.config\doubletake\credentials.json` in your user folder. Delete that file to pair again.
- **AI upscaling**: turn it on under **AI & MCP**. Automatic mode uses Intel VSR, RTX VSR or AMD VideoSR when the graphics driver provides it, and LiveActionSR otherwise. On Windows, **Preferred AI mode** also lists the driver upscaler of your graphics adapter as a choice of its own, named **Intel VSR**, **RTX VSR** or **AMD VideoSR**. With Intel graphics it is used for software-decoded video too, 8-bit and 10-bit. For 10-bit video the Intel driver uses its video scaler instead of the AI model; the quality panel then shows **Intel video scaling**. It applies to SDR video shown larger than its own size; HDR video is upscaled only with the experimental option `--d3d11-hdr-upscale`, whose picture quality is not verified. The driver upscalers take a source of any size and scale it to its size on the display; LiveActionSR doubles any source below 8K. If the graphics processor cannot keep up, the driver upscaler first lowers its target to 1.5 times the source and the normal scaler does the rest. If that is still too slow, the player warns once and lets you keep upscaling, use a lighter step or turn it off for that video. RTX VSR and AMD VideoSR were not tested with these rules.
- **Blu-ray menus** need a 64-bit Java runtime. The Windows package includes the libaacs library but no disc keys. **Disc → Disc keys…** selects or downloads a key database that you are authorized to use.
- **AI & MCP** needs Node.js 22 or newer. See [AI & MCP setup](extras/mcp/README.md).

## Platform launchers

[Windows playback notes](extras/package/release/windows/) · [Linux launcher notes](extras/package/release/linux/) · [Check tools](tools/README.md)

## HDR on Windows 11

Enable HDR for the playback display in Windows, set video output to Direct3D 11 and leave HDR on **Auto**. Reopen the video after changing these settings. Try the [15-second HDR10 test pattern](https://github.com/SoloSaftis/VLCCraft/releases/download/1.1.0-windows/VLCCraft-HDR10-test.mp4).

If **Use HDR** is unavailable while duplicating displays, press **Win+P**, choose **Extend**, then select the playback monitor in **Settings > System > Display > HDR**. Move the player there before opening the clip. DirectComposition can accept HDR10 metadata while the desktop is still SDR.

The badge reports the source and Direct3D render surface. **HDR10** means both use PQ with BT.2020 primaries. **HDR10 → SDR** indicates conversion to standard range. Windows and the graphics driver control the physical output. Check the display's signal information separately. A 12-bit connection can carry HDR10 video.

To check from a player log that HDR10 reached the display, use [`tools/display/check-windows-hdr-log.ps1`](tools/README.md#display).

### GPU music visualizers on Windows

Use `--qt-compositor=win7 --qt-titlebar --vout=direct3d11 --d3d11-hdr-mode=auto --hw-dec` to run the original Qt Quick music shaders alongside native Direct3D video. The compositor name also applies to Windows 11. Restart the player when switching compositors. Leave `QT_QUICK_BACKEND` unset so Qt can use the GPU. The `platform` profile uses the software music scenes instead.

## Video scaling and remote playback

Use **AI & MCP → Turn AI upscaling off** to disable enhancement during
playback. Turn it back on to reuse the previous source selection and mode.
On first use with no sources selected, enabling it selects both DVDs and
other eligible videos. **AI sources** and **Preferred AI mode** let you
change those choices. Disc menus bypass enhancement.

The Arch package checks vendor upscalers on installation and upgrade.
Linux also checks whenever you enable AI upscaling, including launches
where it was already enabled. Automatic uses LiveActionSR on compatible
Vulkan devices. Select a verified vendor engine under **Preferred AI mode**.
AMD VideoSR needs an installed AMF runtime. NVIDIA Video Super Resolution
is experimental and requires the separate Linux VFX SDK and a built bridge.
See [Linux setup and limitations](extras/package/arch/README.md#gpu-frame-checks).
Use the playback badge to check which engine is active. Cropping can
force standard scaling even when an engine has passed the frame check.

A video can still fill the screen with AI disabled. Use **AI & MCP →
Video size → Original size (1:1)** for native sizing or **Fit inside
window** to restore fitting. The playback badge distinguishes standard
scaling, active enhancement and fallback.

## UHD Blu-ray playback

The Arch package includes a private OpenJDK 21 runtime and matching
libbluray Java archives. A readable disc is required. No disc keys are
included. DVD and Blu-ray menus use their original framing. Disc Menu
requests the main menu and may open the disc's pop-up during playback.
See [HDMI setup and receiver checks](doc/hdmi-audio.md).

Enable hardware decoding, audio and Blu-ray menus. Windows downloads
include the libbluray Java archives and require a compatible 64-bit JVM.
When a key database has no entry for the exact disc edition, the player
can match another edition of the same title with libaacs.
If automatic detection fails, select the Java home directory in the
Blu-ray settings where available. For the tested Windows configuration
use `--qt-compositor=platform --vout=direct3d11 --d3d11-hdr-mode=auto --hw-dec --audio --disc-caching=3000 --bluray-menu`.

See [Blu-ray playback](doc/bluray-playback.md) for menus, episode names and casting.

## HDR on Wayland

The portable Linux launcher prefers libplacebo. For a build-tree run, use
`./vlccraft --vout=pl,any <file>`. Enable HDR in the desktop display settings
and leave **Video → HDR** on **Automatic**. Reopen the video after changing
the output mode. Choose **SDR** to tone-map HDR video to standard range.

During HDR playback, the player header shows the video format and, when it
differs, the renderer output. **HDR10+ → HDR10** means the renderer uses
HDR10+ scene metadata and produces HDR10. **Dolby Vision → SDR** indicates
tone mapping to SDR. A question mark means the surface format is unknown.
The badge hides for SDR sources and when the menus need the space.

The badge describes the rendering surface. The compositor and display
determine the final signal. Supported Dolby Vision metadata takes priority
on hybrid streams. This does not imply native Dolby Vision or HDR10+
passthrough. DTS decoding uses FFmpeg and works without a surround receiver.
