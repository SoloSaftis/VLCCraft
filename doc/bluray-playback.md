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
field. It does not perform inverse telecine. During playback, Backspace
requests the disc menu even when the directional pad is hidden. Disc
authoring can block this request.

### Back in Blu-ray menus

Backspace and the on-screen arrow share the disc-menu action. If the disc
blocks Top Menu while already inside its Java top menu, VLCCraft looks at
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
lists two to 32 relevant playlists of at least ten minutes, in playlist ID
order. This can include extras or alternate cuts. “On disc” is an ordinal,
not a season episode number. The picker shows MPLS IDs, chapter counts and
running times. Standard playlist marks provide timestamps, so the Chapters
tab uses chapter numbers and start times. Text drawn into a Java menu does
not provide a reliable mapping from names to playlist IDs.

The redesigned player remains loaded during Blu-ray title changes. The
draggable direction pad appears for interactive titles. If a direct playlist
leaves the authored menu unavailable, Disc Menu can restore the previous top-menu playlist and its live overlay.

### Automatic names and navigation

When online metadata is enabled, the Blu-ray demuxer starts the optional
vlccraft-bluray-episodes helper once for multiple unresolved long playlists.
It reads a bounded set of local BD-J menu archives as data. It never executes
their classes. TVmaze receives the series query and show ID. Cinemeta receives
the IMDb ID. If VLCCRAFT_TMDB_TOKEN is configured, TMDB also receives the ID
and season. Disc paths, menu bytes and local filenames stay on the computer.
Disable online metadata to keep only reviewed names and playlist details.

The helper requires a recognizable series and season label. It checks the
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
