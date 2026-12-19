# Blu-ray playback handoff

## Starting a movie

On Linux and Windows, choose **Disc → Open Disc** for normal navigation. To skip the
opening sequence and menus for one item, choose **Disc → Play Blu-ray Movie**
for the drive. This asks libbluray to select the main title. Use the full
menus for a particular episode, cut or language. The shortcut leaves the
menu preference unchanged.

MCP clients can call `vlccraft_bluray` with `{"mode":"movie"}` or omit the
argument for normal navigation. On Linux compare `bluray:///dev/sr0?play=main`
and `bluray:///dev/sr0` with the same disc. Confirm the playlist, chapters,
language and duration. Check that the next normal open still displays menus.
Measure first picture, menu response after OK, and feature playback separately.

## Linux drive controls

Opening the Disc menu reads kernel metadata for optical drives without
opening the device or scanning titles. Reopen the menu after changing drives.
**Eject** stops active disc playback and waits up to 15 seconds for the
player to stop. VLCCraft checks the drive again and asks UDisks2 via
`busctl` using normal user permissions. If the desktop has mounted the disc,
unmount it before retrying. **Close tray** uses util-linux `eject` with
unmounting disabled. It requires an empty, supported tray and device access.
Neither action runs automatically on exit.

**DVD film mode** takes effect on the next DVD open with VA-API
deinterlacing. It outputs one frame per input frame instead of one per
field. It does not perform inverse telecine.

### Original framing in Blu-ray menus

VLCCraft fits the full source picture inside the window for Blu-ray menus.
The movie crop, aspect ratio, zoom and fit preferences stay in place
while the menu is visible. The video output applies them again when
playback resumes. This includes changes to the settings during a menu.
Direct playback keeps the ordinary video settings.

Top Menu uses the full picture. HDMV menus use the disc's visibility
event. On Java discs a menu can stay logically open after Play, so the
player also checks the interactive graphics plane for visible pixels.
A disc that uses this plane for other graphics may briefly show the full
picture while they are displayed.

### Disc menu navigation

Use the toolbar Disc Menu button or the VLC shortcut (Shift+M on Linux
and Windows, Ctrl+M on macOS). The disc can block the request. Backspace
keeps its normal Qt behavior, including text editing and Back or Cancel
where supported by the focused control.

Use the arrows and OK on the directional pad to navigate authored menus.
Inside a Java top menu, VLCCraft first looks at
the transparency of the active graphics plane. On the tested horizontal
menu with hanging panels, Up closes a short Episodes or Features panel.
Left closes a scrolling language list or only the right-hand commentary
panel. One press sends one directional key. No video content or disc
identifier is needed. This fallback also applies to other controls that
request the same menu action.

There is no generic parent key in libbluray. If Top Menu is blocked and
the visible Java top menu has no recognizable parent panel, the player
keeps the menu in place. With on-screen messages enabled, a brief hint
suggests using the arrows. Select the authored Return item if present.
The explicit Popup command remains available. Outside the Java top menu,
the original menu and popup handling still applies. The C regression test is
`test_modules_demux_bluray_menu` in the autotools test directory.

Run `node --test modules/gui/qt/tests/test_linux_disc.mjs` to exercise the
menu against simulated drives. This test never operates a physical drive.

## Linux verification

Start with a clean checkout of the release tag or a fast-forward of master.
Preserve any unpushed work on the Linux PC. Follow the
[Arch Linux and CachyOS build](../README.md#building-on-arch-linux--cachyos)
with libbluray enabled, a compatible JVM and the BD-J JARs matching libbluray.
Use a disc that the local installation can already read. Check the drive
device and permissions first. For a drive at /dev/sr0, run from the build tree
under Wayland with HDR enabled on the playback display.

```sh
umask 077
logdir=$(mktemp -d) || exit 1
./vlccraft --no-one-instance --hw-dec --audio --bluray-menu \
  --disc-caching=3000 --vout=pl,any -vvvv bluray:///dev/sr0 \
  >"$logdir/player.log" 2>&1
result=$?
printf 'Exit %s, log directory %s\n' "$result" "$logdir"
grep -Ei 'BD-J|truehd|mlpa|vaapi|vdpau|nvdec|placebo|vulkan|picture displayed late|too late to be displayed|dropping frame' "$logdir/player.log"
```

1. Open the Java menu and start the feature. Confirm the actual hardware
   decoder and renderer in the log. Check for fallback to software or SDR.
   Verify PQ and BT.2020 at the renderer and check the physical output separately.
2. Confirm TrueHD 7.1 selection and inspect the active audio sink and channel
   layout. Check explicit AC-3 and language overrides on a second open.
3. Measure menu and feature separately. Compare windowed and fullscreen with
   both displays active. Avoid desktop capture during the baseline. Record
   the GPU, driver, compositor, both rates, playback duration and exit status.
   Count displayed-late pictures, late drops and decoder messages separately.
   Keep normal frame dropping enabled.
4. Test seeking, changing chapters, returning to the menu, closing during
   buffering and reopening the drive. Check for lingering player processes,
   JVM timeouts, exhausted surfaces or hangs. Repeat with a longer title and
   a local HDR file to distinguish disc access from rendering problems.

The shared changes in src/input/es_out.c handle a late-arriving same-language
TrueHD track during Blu-ray startup and fence off packets during drain.
src/input/decoder.c releases queued pictures before joining the decoder.
Exercise both paths on Linux and check ordinary files and playlists too.
The Windows DXGI and Intel D3D11 synchronization code is platform-specific.
Measure the actual Linux presentation path before changing it.

## Windows reference

On Windows 11 with Intel Arc 140T, a 23.976 fps UHD disc and both screens in
HDR, the same episode had zero late pictures and zero drops at both 60/240 Hz
and 240/240 Hz in short windowed tests. A 4K fullscreen run at 240/240 Hz
requested quit 70 seconds after activating the Java menu entry. It had zero
episode timing errors and two displayed-late intro pictures (0 and 2 ms).
The player decoded TrueHD to eight-channel 48 kHz PCM via WASAPI. Exit was
zero and libbluray released the disc, though Java reported Xlet shutdown
timeouts. These samples do not establish full-title reliability or Linux results.

For Linux shutdown tests, reserve the drive exclusively before startup
and through process exit. In verbose logs compare time before `bd_close`,
inside `bd_close` and total demux cleanup with the wall clock from Quit to
process exit. Check for remaining drive handles and Java Xlet timeout
messages. The installed libbluray 1.5.1 Java classes include a 5000 ms
command wait in BDJAppProxy and a 1000 ms thread group wait in
BDJXletContext. These are timeout limits. Keep `bd_close` synchronous so
overlay callbacks cannot outlive their owner and another player cannot
take the device before cleanup finishes.

On December 17, the first UHD run on Linux played a feature and returned
to the Java menu. From the first exit log line, the Java thread group
timed out at about 1.02 s, Xlet STOP at 5.02 s and a title-destruction
callback at 6.02 s. The process exited after 6.92 s. A second run using
nested Xwayland tested blocked Back at the top menu and quit in 6.19 s.
All 6020 ms of measured demux cleanup were in `bd_close`. Both exited
with status zero and released the drive. Timing instrumentation does
not shorten these Java waits.

Use a new private verbose log per run with the Windows platform compositor,
Direct3D 11, automatic HDR, hardware decoding, audio and Blu-ray menus enabled.
Close normally and check the process exit separately. Run from the source root.

```powershell
./extras/package/release/test-windows-bluray.ps1 -Log .\disc.log -RequireNoDrops
```

The check targets Intel P010 and a disc that introduces its TrueHD track
after the Java menu. Use -RequireSmoothPlayback for the stricter check that
also rejects late displays during the intro and requires DXGI pacing evidence.
Keep raw logs private since they can include local paths and media information.

## Multi-episode discs

With menus enabled, open **Play Queue → Episodes**. In menu mode VLCCraft
lists up to 128 relevant playlists of at least one minute. If more qualify,
menu mode retries with a ten-minute minimum. This can include extras or alternate cuts. “On disc” is an ordinal,
not a season episode number. The picker shows MPLS IDs, chapter counts and
running times. Standard playlist marks provide timestamps, so the Chapters
tab uses chapter numbers and start times. Text drawn into a Java menu does
not provide a reliable mapping from names to playlist IDs.

The redesigned player remains loaded during Blu-ray title changes. The
draggable direction pad appears for interactive titles. If a direct playlist
leaves the authored menu unavailable, Disc Menu can restore the previous top-menu playlist and its live overlay.

### Automatic names and navigation

Both direct and menu playback check reviewed local names first. The
optional vlccraft-bluray-episodes helper can process 2–128 playlists in
the background. The bundled movie_extras.tsv matches a normalized disc
name, main playlist and duration, and extra playlist and duration. The
initial offline catalog covers the verified Inception featurettes and
their Play All collection. Additional releases can use the same format.

With **Fetch titles and artwork** set to **From the file and the internet**,
unrecognized movies can use [TheDiscDb](https://github.com/TheDiscDb/data).
An indexed title and optional year select up to six candidate disc files.
GitHub receives requests for those catalog paths, which reveal the candidate
movie and release. Matching playlist numbers and durations stay local.
The matcher requires at least three shared playlists including a long title,
allows one second of rounding, and rejects incompatible timings and
conflicting editions. Only named Extra entries qualify. Unmatched playlists
keep their existing descriptions. Use the helper's `--index-license` option
to see the MIT license for the bundled path index.

For a TV season with online metadata enabled, the helper considers only
playlists of at least ten minutes. It reads a bounded set of local BD-J
menu archives as data. It never executes
their classes. TVmaze receives the series query and show ID. Cinemeta receives
the IMDb ID. If VLCCRAFT_TMDB_TOKEN is configured, TMDB also receives the ID
and season. Disc paths, menu bytes and local filenames stay on the computer.
Disable online metadata to keep only reviewed names and playlist details.

TV lookup requires a recognizable series and season label. It checks the
season catalogs against paired Play Episode actions and episode headings.
Without those menu markers it requires two agreeing sources and a distinct
runtime sequence. It leaves ambiguous matches, alternate cuts and unsupported
discs with playlist details. This is a per-playback lookup. It does not write
to the reviewed file. A connection failure or missing helper cannot block
disc startup. Changing discs or stopping closes the cancellation pipe.

Build the Qt add-on runtime with stable Rust. On Linux install the executable
under the package libexec directory alongside vlc-qt-check. For a development
build point VLC_LIBEXEC_PATH at a trusted directory containing the helper and
the other libexec binaries. On Windows the helper sits beside vlccraft.exe.

The direction pad is visible during interactive Blu-ray menus and short
intro titles. Arrow keys navigate. Return and keypad Enter both select OK.
The shortcuts are scoped to the visible pad. Verify that queue, dialog and
text field controls retain normal keyboard behavior and that directional
keys return to normal playback actions once the pad hides.

### Reviewed names

To display verified episode names offline, save a UTF-8 file without a BOM
named bluray-episodes.tsv in the VLC user data directory (normally
%APPDATA%\vlccraft on Windows). Use four tab-separated fields per line.
The following line illustrates a fictional disc.

~~~text
Example Series Season 1 Disc 1	00800.mpls	2640	S01E01 · The Crossing
~~~

Match the disc metadata title exactly. Use the five-digit playlist filename
and runtime in whole seconds, rounded down. The first match wins. Keep the
label to 256 UTF-8 bytes and each line below 1024 bytes. The reader checks
up to 4096 lines. Review the order against the authored menu or a trusted
episode listing before saving. Reviewed matches take precedence over automatic results.

The optional Python 3.9+ helper previews rows on standard output. Supply the
episode order from your disc menu. Use the actual catalog IDs for the show.
This example uses placeholder IDs.

~~~sh
python3 extras/package/release/bluray-episodes.py --disc "Example Series Season 1 Disc 1" --season 1 --tvmaze 123 --tmdb 456 00800=1:44:00 00801=2:43:30
~~~

Only explicitly requested sources are contacted. TVmaze receives the show ID.
TMDB receives its series ID and season and requires a read token through
VLCCRAFT_TMDB_TOKEN. Never place the token in the command line or mapping.
Omit --tmdb for a TVmaze-only preview. The helper rejects missing or ambiguous
episodes, conflicting names and large runtime differences. Some broadcasters
list scheduled slots. Verify those against another listing and the actual disc
before adding --reviewed-runtime. Review output before appending to your TSV.

[TVmaze](https://www.tvmaze.com/) supplies episode data under CC BY-SA.
This product uses the TMDB API but is not endorsed or certified by TMDB.

### Verification

For a regression check, use a fresh private verbose log for each route.
Select the second entry on a disc with eight-channel TrueHD, invoke Disc
Menu, then start another episode. Run the first command for the queue route
and the second for the authored Java menu. Check process exit separately.

~~~powershell
./extras/package/release/test-windows-bluray-episodes.ps1 -Log ./queue.log -RequireMenuReturn
./extras/package/release/test-windows-bluray-episodes.ps1 -Log ./menu.log -AuthoredMenu -RequireMenuReturn
~~~

For UHD discs with a 1920×1080 Java plane, check pointer selection in all
four quadrants on 3840×2160 video. Keyboard navigation alone does not
exercise coordinate scaling. Check for a single embedded video window across
transitions. On Windows use --qt-compositor=platform --no-qt-video-autoresize
to keep playback embedded and disable sizing to each video track.

## Low-resolution video on Linux and Windows

See [GPU upscaling and AMD test steps](../extras/dvd-sr/README.md). Keep the
disc navigation and HDR paths separate from low-resolution SDR enhancement.
Check the renderer label and log the movie and menu intervals separately.

## Remote playback from Linux

The renderer menu distinguishes video and audio-only services. A receiver
can advertise more than one service. The same device may have different
capabilities on [AirPlay 2 audio and experimental mirroring](../extras/airplay2/README.md)
and Google Cast. Use local playback for interactive disc menus. Casting converts or
remuxes selected media tracks and does not mirror the desktop or Java menus.

With a video Cast or AirPlay mirroring renderer selected, opening a plain DVD or Blu-ray URI
requests direct playback. Selecting the renderer while on a recognized
menu requests the main title, falling back to the longest non-interactive
title. Explicit titles and movies already in progress retain their selection.
Check the chosen title on episodic discs.

Choose **4K UHD (2160p)** to fit the source into a square-pixel UHD frame.
The PC deinterlaces MPEG-2 and scales with the canvas filter. This path
does not run LiveActionSR or AMD VideoSR. On Linux it probes HEVC VA-API
at 3840×2160 and otherwise uses live x265 when available. Stereo MP3
replaces the original soundtrack. If the receiver rejects the load, the
next attempt uses the default conversion profile. The Samsung S90D tested
here rejected 2160p H.264 with error 104 but played a 2160p HEVC clip.

Allow inbound TCP 8010 from the intended Cast receiver on the trusted
network interface. AirPlay audio also needs incoming UDP 8011 and 8012
from the intended audio receiver. Address-based rules follow the assigned
IP address, so review them after DHCP changes. No router port forwarding
is necessary.

The Cast compatibility path recognizes HEVC with TrueHD by UHD width or
Blu-ray transport IDs. It requests H.264 and stereo MP3, with the video
resolution chosen by the configured conversion profile. Audio-only TrueHD
uses an elementary stereo MP3 stream. This loses surround information.
HDR tone mapping and fidelity on the TV have not been verified. Other
combinations retain the ordinary stream selection and fallback policy.

The HTTP sender starts with 256 KiB for video or 16 KiB for audio, then
refills in chunks of at least 64 KiB or 4 KiB respectively, allowing a
short final response at end of stream. Producer pacing thresholds are
4 MiB and 256 KiB. The receiver controls its own playback buffer.

Local tests used five seconds of synthetic HEVC Main10 and six-channel
TrueHD. Medium conversion produced a 1920×1080 H.264 stream with stereo
MP3 and 119 of 120 video frames. Audio-only conversion produced 210 MP3
frames. The HTTP callback was exercised with a local FIFO, including
reconnect, end of stream and blocked-reader shutdown. Retest each real
receiver for startup, sustained playback, colors, audio sync, seek, stop
and return to Local. The previous build needed a termination signal after
a failed Cast attempt, so confirm the device is released before retrying.

## Comparing optical startup and exit

On Linux a second UHD title closed in 0.77 s including 7 ms inside
`bd_close`. The first UHD needed approximately six seconds inside that
call. Both played through menus. A separate session on the second UHD
stalled before demux cleanup after unsuccessful Cast attempts and needed
SIGTERM. Keep that case separate from Java shutdown timing.

On a standard disc with 70 HDMV and 80 BD-J titles, first title selection
took about 38 s from launch, including drive initialization. The first
video buffer filled in 2.46 s. Around 64 s the disc entered an authored
indefinite still. Measure waiting for user input separately. These are
baseline measurements from Linux. No Windows session was run here.

The shared demuxer now logs mount/path, library open, settings/metadata,
playlist scan, total indexing, parser startup and elapsed time per active
playlist. Compare these stages on Windows and Linux, distinguishing cold
from warm starts. Direct playlist labels are sorted from the original
title metadata without rereading each playlist. This removes redundant
work on multi-playlist discs. It does not avoid the initial title scan
or guarantee a shorter startup on a particular drive.

### Linux direct playback pre-roll

The Linux launcher sets `--bluray-hd-caching=3000` for direct HD titles
when no explicit cache option is present. The access module applies this
value only for a recognized 720p, 1080i or 1080p opening playlist. The
module default of zero inherits normal disc caching. Local menus, UHD,
DVDs and unidentified titles retain their existing buffer. To use a longer
buffer on a slow drive, pass `--disc-caching=10000` on the command line.
See the [timing breakdown](playback-benchmarks.md#standard-blu-ray-startup-on-linux).

For Cast, select one subtitle track at a time in VLCCraft. The PC blends
the chosen track into the encoded picture. Already buffered frames keep
their old captions, and the next cue may be delayed until dialogue.
Switching the audio or video stream can start a new receiver session.

### Recognizing an edition with interleaved extras

Direct playback starts with libbluray's recommendation. A longer playlist
can mix the entire film with behind-the-scenes clips. VLCCraft looks for
at least three distinct inserts also listed as separate short titles.
An alternative must have the same chapter count, run for 60–90% of the
longer title, contain none of those inserts and share at least 75% of its
running time in the same clip order. The longest qualifying cut wins.
Equal durations favor more audio and subtitle tracks in the opening clip.
This uses the existing title scan and leaves all titles accessible.

This heuristic cannot identify every edition or commentary track. If the
scan finds more than twelve movie candidates, it keeps the original
selection. Disc menus still follow the authored navigation.

Run the synthetic regression from the repository root with libbluray
development headers installed. No drive or movie files are required.

```sh
cc -std=c11 test/modules/access/bluray_feature.c -o /tmp/vlccraft-feature-test
/tmp/vlccraft-feature-test
```
