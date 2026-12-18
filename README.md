<div align="center">

# VLCCraft

**Play a disc at your desk. Send the next episode to the living room.**

A desktop media player built on VLC 4, with disc navigation, GPU upscaling and live playback statistics.

[Downloads](https://github.com/SoloSaftis/VLCCraft/releases) · [Casting](#wireless-playback) · [Playback quality](#playback-quality) · [Music visualizers](#audio-visualizations) · [Build on Linux](#building-on-arch-linux--cachyos)

<a href="#wireless-playback"><img src="doc/badges/google-cast.png" alt="Google Cast" height="42"></a>
&nbsp;&nbsp;
<a href="#wireless-playback"><img src="doc/badges/airplay.svg" alt="Apple AirPlay 2" height="42"></a>

<sub>Unofficial Google Cast and AirPlay 2 integrations for Linux. No endorsement or certification by Google or Apple.</sub>

</div>

![VLCCraft opening screen with Open media centered over a mountain sunset](doc/screenshots/idle.png)

## Start watching

| Platform | Get the player |
| --- | --- |
| **Linux · x86-64** | [Linux downloads and installation notes](https://github.com/SoloSaftis/VLCCraft/releases) for Arch Linux and CachyOS |
| **Windows · x64** | [Windows development builds](https://github.com/SoloSaftis/VLCCraft/releases/tag/vlccraft-2026.12.17.11) and [HDR setup](#hdr-on-windows-11) |

Choose **Open media** for a file or **Open Disc** for a DVD or Blu-ray. For a TV series, let the disc scan finish, then open **Episodes**. When a disc can be identified, VLCCraft adds episode names to the playlist numbers.

Use **Repeat** on the bottom bar to cycle through the queue, one item and off. To practice a scene or replay a line, click **A–B** at the start and again at the end. Click a third time to clear the loop. Segment looping requires seekable media.

### Wireless playback

1. Put the player and receiver on the same network. Open **Cast** and wait for discovery to finish.
2. Select the receiver, then choose **Google Cast** or **AirPlay 2**. The menu lists the modes advertised by each receiver. Enter any AirPlay pairing code in the player.
3. For discs, choose the episode or feature locally. Check the upper-right panel for the outgoing format, encoder target and measured throughput. Select **This computer** to return to local playback.

| Output | What to expect |
| --- | --- |
| **Google Cast** | Video and audio on a compatible TV or streamer, or audio on supported speakers and receivers |
| **AirPlay 2** | [Video with audio or an audio-only connection](extras/airplay2/README.md#video-and-audio), depending on the receiver |
| **4K UHD** | Choose **Recording, Casting & Streaming Out → Casting → Cast quality → 4K UHD (2160p)**. The PC can scale video and encode HEVC with stereo sound. Choose **Medium** for a less demanding stream. |

A 4K stream can come from an upscaled source. The source resolution and the outgoing resolution are listed separately. Receiver support, network speed and available encoding hardware determine which modes work. See [disc compatibility](doc/bluray-playback.md#remote-playback-from-linux) and [Linux stability tests](doc/linux-stability.md).

Google Cast is a trademark of Google LLC. AirPlay is a trademark of Apple Inc.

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
- [Linux playback benchmarks](doc/playback-benchmarks.md) and [Linux testing notes](doc/linux-amd-2026-12-17.md)
- [Windows handoff to Linux](doc/linux-handoff-2026.12.17.11.md) and [Linux handoff to Windows](doc/windows-handoff-2026.12.17.12.md)

## Credits

VLCCraft starts from the code of [Hakone](https://github.com/hakone-org/hakone),
which is [VLC media player](https://www.videolan.org/vlc/) with an interface
adapted from *VLC Redesign* by [Juxtopposed](https://www.juxtopposed.com/)
(CC BY 4.0). The player and the interface are the work of those projects; see
[Hakone's README](doc/README-hakone.md), [AUTHORS](AUTHORS) and
[THANKS](THANKS). The licences are unchanged: GPLv2 or later for the player,
LGPLv2.1 or later for libVLC.

The rest of this file describes what VLCCraft changes and how it takes in
changes from VLC and Hakone.

The player is named VLCCraft. The executable, desktop file and settings directory keep the lowercase name `vlccraft`. The name Hakone is
kept where it belongs to Hakone: credits and copyright lines, Hakone's web
addresses, and the names used by its add-on system (`x-hakone-...` manifest
keys, `org.hakone....` add-on ids, the `hakone-addon-worker` program), so
add-ons written for Hakone keep their format. The add-on system and the
update check are switched off in the build described below; if switched on
they still talk to Hakone's servers.

## What is different here

- **Subtitles with the libplacebo output:** bitmap subtitles (Blu-ray PGS, DVD)
  no longer get a pale ring and a hard dark edge.
  `modules/video_output/libplacebo/display.c`
- **Crash when a file opens:** the title text no longer crashes the text
  renderer. `modules/text_renderer/freetype/freetype.c`

- **Native Wayland, and with it HDR, in an autotools build:** the interface
  looked for its Wayland video integration under a name that only a Meson
  build gives it, did not find it, and started through X11, where HDR output
  is not available. It now looks for what the module provides.
  `modules/gui/qt/qt.cpp`

The first two are small and are meant to be offered upstream.

## Icon

The icon is a lying tiger on VLC orange, in the engraved style of the Craft
Apps. Every icon file in the tree is made from the same two drawings, a
detailed one for 128 pixels and up and a bolder one for smaller sizes:

| File | Used for |
| --- | --- |
| `share/icons/<size>/vlccraft.png`, `share/icons/vlccraft.svg` | desktop icon, and the Qt interface's window and tray icon |
| `modules/gui/qt/pixmaps/misc/vlccraft.svg` | the logo inside the Qt interface |
| `share/icons/<size>/vlccraft.xpm` | skins2 interface on X11 |
| `share/icons/vlccraft.ico`, `extras/package/win32/NSIS/vlccraft_branding.bmp` | Windows program and installer |
| `share/icons/vlccraft.icns`, `modules/gui/macosx/Resources/App-Icons/vlccraft.icns` | macOS |
| `share/vlc512x512.png` | packaging |
| `share/upnp_server/vlc.png`, `share/upnp_server/vlc512x512.png` | the icon the UPnP server shows to other devices |
| `share/lua/http/favicon.ico`, `share/lua/http/images/vlc-48.png`, `vlc16x16.png` | web interface |

The interface also has the logo built in as shapes, in
`modules/gui/qt/player/qml/redesign/RedesignIcon.qml`: `"logo"` for large
sizes (welcome screen, empty player) and `"logo-small"`, with only the bold
lines, for small sizes. `extras/icon/glyph.py` traces both from the bold
drawing as smooth curves; paste what it prints into those entries:

```sh
python3 extras/icon/glyph.py small-1024.png tol=0.5 min_area=60              # "logo"
python3 extras/icon/glyph.py small-1024.png soften=4 tol=0.5 min_area=150    # "logo-small"
```

The SVG files hold a picture, not paths. The Windows and macOS files have
not been tried in a build.

The tiger was drawn by `extras/icon/engrave.py` from the photo
[Majestic Bengal Tigers Resting in Black and White](https://www.pexels.com/photo/majestic-bengal-tigers-resting-in-black-and-white-31447776/)
by Anil Sharma, used under the [Pexels licence](https://www.pexels.com/license/).
The outline was traced by hand and is kept in `extras/icon/tiger-outline.txt`.
`extras/icon/export.py` writes the files into the tree. To make them again,
with the photo saved as `tiger.jpg` at 3000 pixels wide:

```sh
common="x0=0.1458 y0=0.2538 size=0.5833 nose_x=0.545 nose_y=0.435 seed_x=0.6 seed_y=0.4 \
    open=3 smooth=2.0 work=2048 local=0.0 srad=10 scap=0.36 sfloor=0.08 gain=1.7"
outline="only=$(cat extras/icon/tiger-outline.txt)"
python3 extras/icon/engrave.py tiger.jpg big $common "$outline" \
    hatch=0.40 stroke=0.9 fur=30 sdiff=0.08 edge=0.45 line=6
python3 extras/icon/engrave.py tiger.jpg small $common "$outline" \
    hatch=0.0 sdiff=0.09 edge=0.3 line=10
python3 extras/icon/export.py big-1024.png small-1024.png .
```

(In zsh, write `${=common}` instead of `$common`.)

## Sources

The repository follows two sources:

| Remote | What | Address |
| --- | --- | --- |
| `hakone` | the redesigned player VLCCraft starts from | `https://github.com/hakone-org/hakone.git` |
| `videolan` | official VLC | `https://code.videolan.org/videolan/vlc.git` |

```sh
git remote add hakone   https://github.com/hakone-org/hakone.git
git remote add videolan https://code.videolan.org/videolan/vlc.git
git fetch hakone
git fetch videolan
```

To take new work from Hakone, merge `hakone/master`. To take a single fix from
official VLC, cherry-pick it from `videolan/master`:

```sh
git merge hakone/master
git cherry-pick -x <commit on videolan/master>
```

A full merge of `videolan/master` is possible but touches many of the files
Hakone has changed, mostly in `modules/gui/qt`, so expect conflicts.

Because VLCCraft renames the program, a merge from Hakone also conflicts on
lines that only differ in the name. `extras/rename/rename_hakone.py` does the
rename by rule; run it on Hakone's side first, in a scratch branch, and merge
that:

```sh
git checkout -b hakone-renamed hakone/master
python3 extras/rename/rename_hakone.py . --apply        # program, files, texts
python3 extras/rename/rename_hakone.py . --po --apply   # translations
git commit -am "Rename to vlccraft" && git checkout master && git merge hakone-renamed
```


## Building on Arch Linux / CachyOS

The autotools build works with the distribution's packages; Meson is not
needed. Build outside the source tree and install to a private prefix, never
over a system VLC.

For media plugins that should survive system package cleanup, use the
[private runtime and pacman package instructions](extras/package/arch/README.md).
The [Linux playback handoff](doc/linux-amd-2026-12-17.md) records tested
hardware, scaling modes, diagnostics and outstanding hardware checks.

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

To run the standalone peak calculation tests from the build directory, use

```sh
rustc --edition=2021 --test "$src/modules/gui/qt/player/waveform_peaks.rs" -o test-waveform-peaks
./test-waveform-peaks
```

### Packaging on Linux

To package a native build, stage the install from the build directory and run the packaging script. Use the same absolute prefix you passed to configure.

```sh
make install DESTDIR="$PWD/stage"
"$src/extras/package/vlccraft-linux.sh" "$PWD/stage$PWD/install"
```

Run it from the build tree with `./vlccraft`, or from the prefix with
`install/bin/vlccraft`.

## Platform launchers

[Windows playback and HDR checks](extras/package/release/windows/) · [Linux launcher and checks](extras/package/release/linux/)

## HDR on Windows 11

Enable HDR for the playback display in Windows, set video output to Direct3D 11 and leave HDR on **Auto**. Reopen the video after changing these settings. Try the [15-second HDR10 test pattern](https://github.com/SoloSaftis/VLCCraft/releases/download/vlccraft-2026.12.17.2/VLCCraft-HDR10-test.mp4).

If **Use HDR** is unavailable while duplicating displays, press **Win+P**, choose **Extend**, then select the playback monitor in **Settings > System > Display > HDR**. Move the player there before opening the clip. DirectComposition can accept HDR10 metadata while the desktop is still SDR.

To check the display and render surface together, close VLCCraft and run the following in PowerShell from the source root with the extracted player and test clip in the current directory. The Windows 7 compositor option uses a native window on Windows 11. Keep verbose logs private because they can include local paths.

```powershell
.\VLCCraft\vlccraft.exe --qt-compositor=win7 --vout=direct3d11 --d3d11-hdr-mode=auto --play-and-exit --file-logging "--logfile=$PWD\hdr.log" -vvv .\VLCCraft-HDR10-test.mp4 | Out-Null
.\extras\package\release\windows\test-windows-hdr.ps1 -Log .\hdr.log
```

Use a fresh log for each run. For the same clip on an SDR display, add `-Expected SDR` to the check. Neither test measures the panel itself.

For an HDR10 movie with audio, use a separate log per clip and add `-RequireAudio -RequireNoDrops` to the check. It checks WASAPI startup and rejects late picture drops and decoder drop messages. Frames that arrived late but were displayed are counted separately. For Intel HEVC Main 10 playback, add `-RequireIntelP010` to check that the decoder limited queued work and Direct3D rendered P010 hardware surfaces. Run with `--hw-dec` and leave late-frame dropping enabled. The decoder keeps the original path when the driver lacks D3D11 fences or a fence fails.

The badge reports the source and Direct3D render surface. **HDR10** means both use PQ with BT.2020 primaries. **HDR10 → SDR** indicates conversion to standard range. Windows and the graphics driver control the physical output. Check the display's signal information separately. A 12-bit connection can carry HDR10 video.

### GPU music visualizers on Windows

Use `--qt-compositor=win7 --qt-titlebar --vout=direct3d11 --d3d11-hdr-mode=auto --hw-dec` to run the original Qt Quick music shaders alongside native Direct3D video. The compositor name also applies to Windows 11. Restart the player when switching compositors. Leave `QT_QUICK_BACKEND` unset so Qt can use the GPU. The `platform` profile uses the software music scenes instead.

For the verbose HDR check above, add `-RequireGpuInterface` to verify hardware adapter selection by Qt separately from video decoding. To check the effects themselves, play a stereo music file with reduced motion disabled and switch through all ten scenes. Scope should follow the waveform, and the two VU needles should respond independently.

## Video scaling and remote playback

Use **AI & MCP → Turn AI upscaling off** to disable enhancement during
playback. Turn it back on to reuse the previous source selection and mode.
On first use with no sources selected, enabling it selects both DVDs and
other eligible videos. **AI sources** and **Preferred AI mode** let you
change those choices. Disc menus bypass enhancement.

On Linux, **AI & MCP → Preferred AI mode → AMD VideoSR 1.0** is available
after the [optional Radeon setup](extras/dvd-sr/README.md#enable-amd-videosr-on-linux)
passes its frame checks. Enable upscaling and select the desired sources.
The playback badge shows the engine in use. Automatic retains LiveActionSR.

A video can still fill the screen with AI disabled. Use **AI & MCP →
Video size → Original size (1:1)** for native sizing or **Fit inside
window** to restore fitting. The playback badge distinguishes standard
scaling, active enhancement and fallback.

## UHD Blu-ray playback

Enable hardware decoding, audio and Blu-ray menus. For Java menus, install a
compatible 64-bit Java runtime and select its home directory if detection
fails. The Windows downloads include the libbluray Java archives. Supply
the JVM and a readable disc separately. For the tested Windows configuration
use `--qt-compositor=platform --vout=direct3d11 --d3d11-hdr-mode=auto --hw-dec --audio --disc-caching=3000 --bluray-menu`.

See [Blu-ray checks and Linux handoff](doc/bluray-playback.md) for test
commands, playback results and remaining Java shutdown warnings.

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
