# Check tools

Tools that check whether an installed VLCCraft works. Each one starts the
player with its own temporary profile, so your settings, history and media
library are not used or changed. None of them contacts a receiver, changes the
network or firewall, or uploads anything.

The Linux package includes this folder as `share/vlccraft/tools`, for example
`/opt/vlccraft/share/vlccraft/tools`. The tools that are compiled from C or C++
need the source tree and are marked below.

## Check everything at once (Linux)

```sh
bash tools/check-vlccraft.sh                 # about three minutes, no window
bash tools/check-vlccraft.sh --full          # adds the long playback scenarios
```

From an installed package: `bash /opt/vlccraft/share/vlccraft/tools/check-vlccraft.sh`.

It finds the installation itself (or pass its folder), runs every check below
that needs nothing from you, and prints one line per check: PASS, FAIL (with
the log to look at), SKIP (with the reason) or INFO. Without `--full` no window
opens. `--full` makes its own test clips and opens the player window for
several minutes; leave the computer alone meanwhile. `--keep-logs` keeps the
logs even when everything passes. It needs Python 3, FFmpeg and, for `--full`,
Node.js 22 or newer.

The other checks need your disc, your own logs or extra hardware, and are run
one by one as described below.

`PREFIX` below is the folder that contains `bin/vlccraft`: `/opt/vlccraft` for
the Arch package, `~/.local/opt/vlccraft` for a user install, or the extracted
`vlccraft` folder.

## Whole player

| Tool | What it checks |
| --- | --- |
| `check-installed-player.py` | The reported version, the required plugins (Qt, FFmpeg, media library), the add-on worker and bundled add-ons, and playback of a generated clip. Add `--gui` to open the Qt window and `--video` to require a working video window. |
| `check-playback-stability.cjs` | Long playback scenarios through the player's remote control: switching between files, seeking, speed changes, fullscreen, upscaling modes, the "upscaling is too slow" question, the window and its buttons, and a disc. |

```sh
python3 tools/check-installed-player.py "$PREFIX/vlccraft" --gui --video
```

`check-installed-player.py` needs Python 3.10 or newer and FFmpeg, unless you
pass your own clip with `--sample`. Use `--expected-version 1.1.0` to require an
exact version and `--diagnostics-dir DIR` to keep the player's output.

```sh
node tools/check-playback-stability.cjs --player "$PREFIX/bin/vlccraft" \
    --clips ~/vlccraft-clips --log stability.log files
```

`check-playback-stability.cjs` needs Node.js 22 or newer. The scenarios are
`files`, `question`, `controls`, `upscale`, `window`, `buttons` and `disc`. The
clip folder must hold the files listed at the top of the script (H.264, HEVC 10-bit,
HDR10, MPEG-2 and 60 fps clips); you can make them with FFmpeg. Run it with
the player closed. On Linux, `window` and `buttons` need a command that resizes
the window or presses buttons (`--window`, `--buttons`); on Windows they are
built in. Run `node tools/check-playback-stability.cjs` without arguments for
every option.

## AirPlay (Linux)

These replace the receiver with a local stand-in, so no TV is needed and
nothing is sent over the network. They need FFmpeg.

| Tool | What it checks |
| --- | --- |
| `airplay/check-audio-stream.sh PREFIX` | Audio reaches the AirPlay sender as stereo PCM at 44.1 kHz, and each kind of receiver refusal gives the right message. |
| `airplay/check-video-stream.sh PREFIX` | Video in MP4, MKV and WebM (H.264, MPEG-2, VP9, MPEG-4) is converted to H.264 with stereo AAC for the video sender. |
| `airplay/check-repeat-playback.sh PREFIX` | A repeated playlist plays three times over one session, with timestamps that keep counting up. |
| `airplay/check-4k-encoder-bitrate.sh PREFIX CLIP` | The hardware (VAAPI) encoder adjusts its bitrate when the receiver falls behind or catches up. `CLIP` is a 54-second 3840×2160 clip at 23.976 fps with audio. |

## DLNA (Linux)

`dlna/check-dlna-stream.sh` replaces the TV with a local stand-in,
`dlna/dlna-test-renderer.py`, that answers the UPnP control calls and fetches
the stream the way a TV does. Nothing is sent over the network. It needs
Python 3 and FFmpeg.

```sh
bash tools/dlna/check-dlna-stream.sh PREFIX
```

| Check | What it checks |
| --- | --- |
| `dlna-tv-remux` | A file the TV can play is sent unchanged, with the DLNA headers, the title, and at playback speed, in the format that suits a live stream best: an HD transport stream, not the small-picture MP4 profile the TV lists first. |
| `dlna-pause-resume` | Pausing and resuming the player pauses and resumes the TV. |
| `dlna-tv-convert` | A file the TV cannot play (VP9 with Opus) is converted to a format the TV listed. |
| `dlna-audio-receiver` | An audio-only receiver gets only the audio. |
| `dlna-minimal-video`, `dlna-minimal-audio` | A device that lists only what every DLNA certified device must play gets MPEG-2 video and LPCM audio. |
| `dlna-decimal-comma` | The MPEG-2 conversion also works when the system language writes decimals with a comma. Skipped when no such locale is installed. |
| `dlna-seek` | Seeking gives the TV a new stream from the new position. |

To see the stand-in in the player's cast menu, start it with your computer's
address: `python3 tools/dlna/dlna-test-renderer.py 49152 /tmp/tv --announce
192.168.1.20`. `--kind audio` makes it an audio-only receiver.

## Blu-ray

| Tool | What it checks |
| --- | --- |
| `bluray/check-disc-episode-names.sh PLAYER DRIVE COUNT` | Linux. Opens the disc in the drive with and without menus and checks that `COUNT` episode names were found automatically. Use an idle drive and an episodic disc that is in the offline episode list. |
| `bluray/check-windows-menu-log.ps1 -Log disc.log` | Windows. Checks a verbose log of one session: Java disc menu, then the UHD film, then quit. Add `-RequireNoDrops` or `-RequireSmoothPlayback` for playback quality. |
| `bluray/check-windows-episodes-log.ps1 -Log queue.log` | Windows. Checks a verbose log from a disc with several episodes: the episode queue, and with `-RequireMenuReturn` the return to the disc menu. |

To make a log on Windows, start the player with
`--file-logging "--logfile=$PWD\disc.log" -vvv`, play the disc once and quit.

## Display

| Tool | What it checks |
| --- | --- |
| `display/check-windows-hdr-log.ps1 -Log hdr.log` | Windows. Checks a verbose log of one playback of the HDR10 test clip: Windows reported an HDR display and the video went out as HDR10. Use `-Expected SDR` on an SDR display. |
| `display/check-wayland-fullscreen-trace.py TRACE` | Linux. Checks a `WAYLAND_DEBUG=client` trace of one video: after leaving fullscreen the video returns to its place in the window. Prints no trace contents. Use `--cycles N` for N fullscreen changes. |

HDR on Windows: close VLCCraft, then in PowerShell, in the folder with the
extracted player and the `VLCCraft-HDR10-test.mp4` clip from the release:

```powershell
.\VLCCraft\vlccraft.exe --qt-compositor=win7 --vout=direct3d11 --d3d11-hdr-mode=auto --play-and-exit --file-logging "--logfile=$PWD\hdr.log" -vvv .\VLCCraft-HDR10-test.mp4 | Out-Null
.\tools\display\check-windows-hdr-log.ps1 -Log .\hdr.log
```

Use a fresh log for each run. For an HDR10 film with audio, add
`-RequireAudio -RequireNoDrops`; add `-RequireGpuInterface` to check that Qt
uses the graphics card. The check reads the log; it does not measure the screen.

## Upscaling (Linux)

| Tool | What it checks |
| --- | --- |
| `upscaling/check-amd-videosr-support.cpp` | Source tree. Whether AMD's AMF runtime on this PC offers VideoSR 1.0 and 1.1, without starting the player. |
| `upscaling/compare-upscaler-quality.py` | Source tree. How close standard scaling, LiveActionSR Balanced and Quality and AMD VideoSR come to the original frames of a film (PSNR, SSIM and sharpness). Uses `upscale-luma-frames.c`. |
| `upscaling/measure-upscaler-timing.c` | Source tree. Measures time spent in decoding, upload and rendering calls during playback (loaded with `LD_PRELOAD`). |
| `upscaling/summarize-upscaler-timing.py` | Summarizes the log the timing probe writes. |

AMD VideoSR support. Build with the AMF 1.5.3 headers; `AMF_LIB` is the folder
that holds `libamfrt64.so.1` from AMD's runtime:

```sh
c++ -std=c++17 -O2 tools/upscaling/check-amd-videosr-support.cpp -ldl -o check-amd-videosr-support
LD_LIBRARY_PATH="$AMF_LIB" timeout 15 ./check-amd-videosr-support 1.0
LD_LIBRARY_PATH="$AMF_LIB" timeout 15 ./check-amd-videosr-support 1.1
```

Picture quality. Use a film at least twice the size you care about (a 4K film
tests 1080p input). Frames stay in a temporary folder unless `--keep` is
given; keep them private.

```sh
cc -O2 -Imodules/video_output/libplacebo tools/upscaling/upscale-luma-frames.c -lplacebo -o upscale-luma-frames
python3 -I tools/upscaling/compare-upscaler-quality.py --video FILM --tool ./upscale-luma-frames \
    --amd ~/.local/lib/vlccraft/videosr/libvlccraft_videosr.so --crf 23
```

Timing. Build against the same libraries as the player and set `LD_PRELOAD`
only for this command. Logging can itself change pacing, so compare runs made
the same way.

```sh
cc -O2 -fPIC -shared tools/upscaling/measure-upscaler-timing.c -Wl,--no-as-needed -lavcodec -lva -lplacebo -ldl -o upscaler-timing.so
LD_PRELOAD="$PWD/upscaler-timing.so" vlccraft --no-one-instance --vout=pl -vv "$MEDIA" 2>player.log
python3 tools/upscaling/summarize-upscaler-timing.py player.log
```

## Add-on authors

`contrib-addons/sdk/tools/check-templates.py` builds each add-on template,
runs its tests, and checks the package as an install would. See the
[authoring tools](../contrib-addons/sdk/authoring-tools.md).
