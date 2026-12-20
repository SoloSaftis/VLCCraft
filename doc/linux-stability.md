# VLCCraft Linux stability and release checks

Repeat this checklist on the installed candidate before tagging a build.
Use the [benchmark procedures](playback-benchmarks.md) for file, HLS,
HDR, subtitle, disc, GPU, quality and timing measurements. Use the
[AirPlay setup](../extras/airplay2/README.md) for helper prerequisites.
Keep local media, receiver identifiers, pairing material and logs private.

## First run and disc errors

1. Install the candidate in a disposable profile. Keep existing user settings
   intact. Run the welcome flow once on KDE Plasma and once on GNOME.
2. Choose System and check the welcome window, main window, Media and Audio
   dropdowns, submenus, right-click menu and Messages. Check dark, light and
   default appearance, then change the desktop preference while the player
   stays open. Explicit Day and Night choices should remain unchanged.
3. In windowed mode, verify the title bar and the controls enabled by the
   desktop. Record the compositor and session type. Mark virtual display
   checks separately from physical Wayland checks.
4. With error notifications enabled and no AACS configuration in the test
   profile, try a protected Blu-ray. When the drive reports missing
   configuration, expect one persistent playback help dialog. View errors
   must show both the specific error and the subsequent media error with
   readable text. Close it and reopen Disc → Blu-ray playback help.
5. Repeat with error notifications disabled. Check that history still records
   the failure, manual help remains available and no automatic dialog opens.
   An unrelated input error should follow the normal notification setting.
6. Run the Qt dialog model, onboarding, menu and theme suites. Run the
   installed candidate for at least one hour with repeated playback, seeks,
   disc menu transitions, crop and aspect changes. Record crashes, stalls,
   incorrect titles, memory and descriptor counts. Verify protected playback,
   HDR and receiver audio separately on supported hardware.

## Record each run

Copy this table into the local project board for every candidate. Keep an
explicit pending entry when a display, disc, GPU or receiver is unavailable.

| Field | Record |
| --- | --- |
| Build | Commit, dirty changes, installed prefix, plugin audit, previous known good build |
| Desktop | Distribution, kernel, Qt, KWin, Wayland or X11, theme, scaling, monitor layout and refresh rate |
| Playback | Media type, title or playlist, frame rate, HDR, active decoder, GPU driver, effects and audio route |
| Cast | Protocol, receiver model, firmware, link type, evidence for speed, HEVC budget, requested and applied rates |
| Result | Steps, attempts, failures, first picture and audio time, dropped frames, sync, seek recovery, shutdown time |
| Evidence | Test totals, redacted log excerpts, viewer observations, outstanding checks and owner |

## Automated checks

From the source root set BUILD to the configured out-of-tree build directory
and PREFIX to the installed candidate. Use the same dependencies as the build.
Run the suite with an isolated configuration. Check the exit status and totals
for every command. A failed prerequisite makes that check incomplete.

```bash
set -e
src=$PWD
: "${BUILD:?Set BUILD}" "${PREFIX:?Set PREFIX}"
profile=$(mktemp -d)
export XDG_CONFIG_HOME="$profile/config" XDG_DATA_HOME="$profile/data" XDG_CACHE_HOME="$profile/cache"
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
make -C "$BUILD/modules/gui/qt" qml_test test_video_window_geometry tests/test_viewblockingrectangle.moc test_viewblockingrectangle
make -C "$BUILD/test" test_modules_demux_bluray_menu test_modules_demux_dvdnav_mouse test_modules_stream_out_renderer_quality test_modules_stream_out_chromecast_retry
(cd "$BUILD/modules/gui/qt" && ./test_video_window_geometry && ./test_viewblockingrectangle && ./qml_test -input "$src/modules/gui/qt/tests")
(cd "$BUILD/test" && ./test_modules_demux_bluray_menu && ./test_modules_demux_dvdnav_mouse && ./test_modules_stream_out_renderer_quality && ./test_modules_stream_out_chromecast_retry)
python3 extras/package/test-cast-preflight.py
bash extras/package/arch/runtime.sh audit "$PREFIX"
bash extras/airplay2/test-pipe.sh "$PREFIX"
bash extras/airplay2/test-video.sh "$PREFIX"
git diff --check
```

Use a new shell for desktop checks. The offscreen renderer cannot validate
KDE decorations, pointer routing, HDR output or receiver behavior.

### Native HEVC feedback

On a VAAPI HEVC encoder, make a 54-second synthetic fixture. The December
run repeated the six-second flash and tone fixture in the benchmark notes
nine times. This simpler fixture tests continuity without measuring sync.

```bash
work=$(mktemp -d)
ffmpeg -v error -f lavfi -i color=black:s=3840x2160:r=24000/1001 \
  -f lavfi -i anullsrc=r=48000:cl=5.1 -frames:v 1296 -t 54.054 \
  -c:v libx265 -preset ultrafast -pix_fmt yuv420p -strict experimental \
  -c:a truehd "$work/uhd.mkv"
bash extras/airplay2/test-adaptive.sh "$PREFIX" "$work/uhd.mkv"
```

The mock consumes Matroska locally and reports three slow samples followed
by healthy delivery. Expect 64 → 48 → 52 Mbps, then gradual recovery up to
the starting budget. Require successful decoding, equal packet counts and
40–43 ms presentation intervals. Inspect five-second output byte counts
on detailed footage as well. Encoder targets differ from payload rates.
This test cannot establish sustained TV performance or speaker timing.

## Remote-control stability run

`extras/package/release/playback-remote-stability.cjs` drives the installed
player through its remote control (`--extraintf=rc --rc-stdio`) and checks
the answers. It was written on Windows on 20 December 2026 and has since
been run on Linux too (results below). It needs Node.js 18 or newer and eight test files
with fixed names; run the script without them and it prints what each has to
be. It exits with 0 only when every check passed, and ends with a count of
the error lines in the player's log.

```bash
t=extras/package/release/playback-remote-stability.cjs
run() { node "$t" --player "$PREFIX/bin/vlccraft" --clips "$CLIPS" --log "$profile/$1.log" "${@:2}" "$1"; }
run files
run question
run controls
run window  --window  "$HOME/bin/player-window {pid} {action} {w} {h}"
run buttons --buttons "$HOME/bin/player-buttons {pid} {action} '{name}'"
run disc    --disc bluray:///dev/sr0 --film-size 2160 --capture "$HOME/bin/player-capture {pid} {out}"
run upscale --minutes 15
```

Use an isolated profile: `files`, `question`, `controls` and `window` change
the saved upscaling mode, and `buttons` presses Mute.

| Scenario | What it does | Checks |
| --- | --- | ---: |
| `files` | Seven kinds of file in a row (1080p24, 1920×800, 10-bit, HDR10, 720p, interlaced MPEG-2, 1080p60), then 25 fast seeks, pause and resume, speed 2 and 0.5, 10 frame steps, 6 fullscreen toggles, 9 upscaling mode changes, 8 stop and play cycles, 12 quick item switches, a seek past the end | 18 |
| `upscale` | AI upscaling over time (`--minutes`, default 15): every mode (`auto`, `balanced`, `quality`, on Linux also `amd`) on 720p, 1080p, 10-bit 1080p, 1080p60, 1920×800 and cropped 1080p, fullscreen, sampled every 2 s. A "too slow" question is answered "keep" and counted. On Linux, cropped video with LiveActionSR must play with standard scaling (only AMD VideoSR takes cropped video); `--files` limits the files | 2 per mode + exit |
| `question` | The "too slow" question appears on 1080p60 with upscaling on, goes away when another item opens, comes again for the next playback, and the player leaves cleanly with it open. On a machine where the upscaler keeps up the first check fails and says so; that is a result to record, not a fault | 4 |
| `controls` | Every playback command of the remote control: volume, devices, tracks, information, speed, aspect, crop, zoom, fullscreen, repeat, loop, random, next, previous, goto, pause, frame, seek, stop, play, upscaling, clear | 10 |
| `window` | From outside the player: 8 window sizes (the shown picture size must follow), 30 size changes in a row, maximize and restore, 4 s minimized (time must go on), size changes while paused (position must hold), fullscreen mixed with size changes, sizes with upscaling on, sizes while another item opens | 12 |
| `buttons` | Lists every enabled button of the window through the accessibility interface, presses each twice, closes any menu that opens, and asks the player for an answer after each press. Then a film must play and the buttons must still be there | 6 |
| `disc` | Disc menu, then a file of another shape, then the disc's main film, a seek 10 minutes ahead, the next chapter, then a file again | 7 |

On Linux the `window` and `buttons` scenarios use the helpers in
`extras/package/release/linux/` (written 20 December 2026 for Plasma on
Wayland):

- `player-window-kwin.sh {pid} {action} {w} {h}` changes the window through
  KWin scripting over D-Bus (`qdbus6`).
- `player-buttons-atspi.py {pid} {action} '{name}'` lists and presses the
  enabled buttons through AT-SPI (`python-gobject`, `at-spi2-core`), like
  the Windows helper: hidden buttons count, because the controls hide in
  fullscreen. `dismiss` sends Escape when a pop-up is open.

```bash
h=extras/package/release/linux
run window  --arg --no-qt-privacy-ask --window "$h/player-window-kwin.sh {pid} {action} {w} {h}"
run buttons --arg --no-qt-privacy-ask --buttons "$h/player-buttons-atspi.py {pid} {action} '{name}'"
```

Start the player with `QT_ACCESSIBILITY=1 QT_LINUX_ACCESSIBILITY_ALWAYS_ON=1`.
In a private D-Bus session (the invisible test screen) the accessibility
registry is not activated by systemd; start `/usr/lib/at-spi-bus-launcher
--launch-immediately` and `/usr/lib/at-spi2-registryd` first.
`--no-qt-privacy-ask` keeps the first-start window and its buttons away.

Look at the three captures of the `disc` scenario yourself. The checks prove
that playback goes on; only the pictures show whether anything of the disc
menu is still drawn over the file (the fault fixed in `src/input/decoder.c`
on 20 December 2026).

Results on Windows 11, Intel Arc 140T, revision `3b9650a8157`: files 18 of
18, question 4 of 4, controls 10 of 10, window 12 of 12, buttons 6 of 6 with
14 buttons, disc 7 of 7. Seen in the logs and not fixed: "buffer deadlock
prevented" when a UHD disc starts or is left, and once
"hardware acceleration picture allocation failed" during quick item
switches; playback went on. One disc run failed the chapter check because
the script asked too early; the check now waits for the disc to settle.

Not covered by the script: the look of anything, sound, casting, the
question's buttons (press them by hand or through the MCP tool
`vlccraft_upscale`), and the Episodes entry of
the Playback menu.

### Linux results, 20 December 2026

CachyOS, KDE Plasma, Radeon RX 9070 (Mesa RADV), installed build of the
1.1.0 sources, run on an invisible 3840×2160 KWin screen with a private
profile and no sound device: files 18 of 18, controls 10 of 10, disc 7 of 7
(UHD disc with a disc menu; captures checked: no disc menu graphics and
no disc navigation pad over the following file), question 3 of 4. The
failed question check is a hardware result: LiveActionSR Balanced keeps up
with 1080p60 → 2160p on this card. `window` and `buttons` were not run
(no helpers written for Wayland).

Faults found and fixed during these runs:

- Quitting while a video played crashed on Wayland when the window had not
  been active (deferred blur handler after shutdown, `compositor.cpp`).
  1.0.1 had the same crash.
- `vzoom 0.5` and other decimal remote commands failed with locales that
  use a decimal comma (`cli/player.c` now parses with a dot always).
- LiveActionSR Quality failed silently on sources wider than 2048 pixels:
  its intermediate picture exceeded the 16384-pixel render target limit.
  Such sources now use Balanced (`libplacebo/display.c`).
- The disc navigation pad stayed over a file opened after a disc menu
  (`player_controller.cpp` clears the menu flags on a new item).

The slow-upscaling question on Linux: forced with LiveActionSR Quality on
1080p60, it appeared with the lighter step offered; `keep` and `stop`
answered through the remote control worked, a second answer was refused,
and `stop` left the video at standard scaling ("fallback"). `lighter` was
not reached on this card (it kept up in every run with that clip). The
first seek on the UHD disc takes a few seconds while the 10-second disc
buffer refills; later seeks are immediate.

### Full run on the installed release archive, 20 December 2026

The PC's own installation replaced by the published archive through
`extras/package/arch/install-user.sh` (revision `4614a9c5a9c`), same
hardware and invisible screen as above:

| Part | Result |
| --- | --- |
| MCP session (`vlccraft_*` tools only, 3 rounds of 7 files with AMD VideoSR, LiveActionSR Quality and Balanced, seeks, tracks, zoom, aspect, volume, rate, frame, stop and play, sessions and watch, then the UHD disc film with a 10-minute seek and a chapter, then a file) | 224 of 224 |
| `files` / `controls` / `disc` | 18 of 18 / 10 of 10 / 7 of 7 |
| `question` | 3 of 4 (the GPU keeps up, as above) |
| `playback-soak.sh`, 900 s | 163 of 163 cycles, exit 0; peak RSS 304 MB after 1 minute, 360 MB after 7, 370 MB at the end |

Log errors were the missing sound server of the isolated session, "buffer
deadlock prevented" (51 in `files`, as on Windows) and two VA-API frame
pool retries. HDR10 sources report `fallback` with an AI mode chosen: AI
upscaling skips HDR by design.

The earlier development installation lacked `libexec/vlc/videosr`
(probe and AMD bridge), the private Java runtime and the AirPlay files, so
AMD VideoSR was hidden and the player fell back to Automatic. Install the
archive with `install-user.sh`, which refuses an incomplete archive, rather
than `make install`.

### Final 1.1.0 Linux build, 20 December 2026

The 1.1.0 release build (tested as revision `76f42e38714`; the release is that code plus this note), installed from the archive with
`install-user.sh`, same PC and invisible screen (Vulkan, Mesa 26.3.2-3):
MCP session 224 of 224 (AMD VideoSR active on 720p), `files` 18 of 18,
`controls` 10 of 10, `disc` 7 of 7, `window` 12 of 12 and `buttons` 6 of 6
with the Linux helpers, `question` 3 of 4 (the GPU keeps up), soak 164 of
164 cycles in 903 s (peak RSS 344 MB after 1 minute, 401 MB from 8 minutes
on). The "lighter" answer, checked separately: LiveActionSR Quality on
1080p60 through OpenGL fell behind, the question offered the lighter step,
`lighter` changed it to Balanced and a second answer was refused. No player
crash during the run. Not tested: NVIDIA, Intel.

## Desktop and disc matrix

1. Test the installed launcher in KDE with a fresh profile and the existing
   profile. Check the logo, title, desktop transparency, menu hit targets
   and all window buttons. Test the integrated scrolling title separately
   with `--no-qt-titlebar`. Repeat at 100%, fractional scale and on a second
   display. Verify a small cover-art MP4, a long title, an HDR file and
   normal video with no saved flip, rotation or color adjustment.
2. With an empty player and then a file, repeat maximize, restore, resize
   and move 12 times. Check the menu responds after every transition.
   For a reproducible KWin run use a separate D-Bus session and a private
   runtime directory with `kwin_wayland --virtual --no-lockscreen --width
   1600 --height 900 --socket test-vlccraft`. Target only the isolated
   player PID. Sample geometry after each operation. Expect 1600×900 on
   maximize, the previous rectangle on restore and the requested position
   and dimensions after a move or resize. Record the initial sample plus
   48 transitions. Also drag with a real pointer on the target desktop.
3. Double-click the center of the picture to enter and exit fullscreen.
   Repeat from maximized and restored windows, the disc intro, the
   interactive menu and the main feature. Verify fullscreen state and
   restored geometry, stable playback and no accidental menu activation.
   Reveal each edge independently. Park the pointer at the top and wait
   past the controls timeout. Verify black letterboxing, no grey strip,
   opaque text over translucent bars and working menus. Check light mode.
4. Give only one player access to the optical drive. Check DVD, standard
   Blu-ray and UHD separately. Wait for normal shutdown and drive release
   before swapping. Test menus enabled first. Try arrows, Enter, Backspace,
   the Back control, popup and Top Menu. Record the starting panel and
   destination for each. A root panel can have no parent. Record a blocked
   menu call separately from a missed key. Check DVD GoUp and its fallback.
   Repeat with menus disabled to isolate the feature playback path.
5. Check main-feature selection against the disc menu. Check that bonus
   features appear once, episode labels are meaningful, and language,
   channels, codec and subtitle type appear when available. Switch audio,
   choose two subtitle languages and disable subtitles from the top and
   right-click menus. Repeat during casting. Verify uninterrupted playback,
   readable opening titles, no unexpected seek, no green picture and no
   crash. Repeat seek forward and backward, pause, resume and close.

## Receiver matrix

* Use the player menu without a second command-line sender. Check discovery
  settles to one entry per device with the correct protocol choices.
  For first pairing use a private fresh XDG profile. Verify cancel and retry,
  PIN entry in the Linux dialog, then reconnect with the same profile.
  Never log the code. Confirm saved pairings survive a separate test.
* Compare Samsung AirPlay 2 and Google Cast on the same scene. Also test
  Google TV Cast video and Onkyo Cast and AirPlay audio independently.
  For each, verify audible sound at the receiver. A reported playing state
  alone is insufficient. Test file, DVD, 1080p Blu-ray with both AI modes,
  native UHD with AI off and a 4K episode. Record stereo or surround output.
* Confirm the upper-right panel during connection, steady playback, pause,
  buffering, failure and return to This computer. Compare throughput with
  sender counters. Unknown port speed should remain unknown. For a matched
  S90D with sufficient bandwidth expect an 80 Mbps HEVC limit and a 64 Mbps
  starting target. Record any lower budget and why. Check for a visible
  disconnected state on failure and no stale receiver after switching back.
* Observe at least five minutes of motion and dialogue. Seek across chapters
  in each direction, record reconnects, time until both tracks resume,
  sender PID, stalls and drift. Check a constrained link and recovery.
  Compare against local playback and the synthetic flash and tone reference.
  Preserve the original timings and document any receiver-specific offset.
  Check clean exit, helper shutdown and drive release.

## 2026-12-18 Linux development run

CachyOS, Qt 6.12.1, virtual KWin Wayland 1600×900, Radeon RX 9070 XT,
Mesa 26.3.2. Development build, no release tag.

| Check | Observed result |
| --- | --- |
| Native window | 12 geometry cycles, 49 samples. Center double-click entered and left fullscreen on the 4K file, Gladiator II intro, main menu 00149 and feature 00801. The virtual session used muted or dummy audio. |
| Navigation | Backspace reached libbluray. Gladiator II masked the menu call and a Java panel had no recognized parent. Retest the new parent-first order and physical DVD GoUp. |
| Automated | 1,437 Qt Quick checks, 15 geometry checks, 8 scene graph checks, DVD mouse and Blu-ray panel tests, Cast profile and retry tests, preflight fixtures, audio pipe and four media conversion cases passed. Installed plugin audit counted 447. |
| VAAPI | 64 → 48 → 52 → 56.333 Mbps on synthetic feedback. All 1,296 frames decoded without errors or gaps. |
| Receiver | Previous 100 Mbps Samsung session disconnected with stale timestamps. Fresh four-digit GUI pairing and automatic reconnect passed in the subsequent run below. |
| Desktop | Confirm actual KDE theme transparency and fullscreen black level visually. Repeat on real secondary displays. |

### Regression check for a grey strip above fullscreen video

A successful fullscreen state transition alone misses a displaced video
surface. The original UHD screenshot showed a 44-pixel strip above the
black letterbox after menu controls disappeared. A 1600×900 virtual KDE
run retained a (3, 60) offset. Recomputing decoration margins alone left
(0, 30). Both failing traces must be rejected by the trace checker.

Start from the project root in a fresh Wayland shell. Use a synthetic
clip long enough for three cycles. Disable other video windows and PIP.
The trace can contain private input and clipboard data. Keep it local.
Use a fresh profile and avoid pairing or entering credentials during capture.

```bash
profile=$(mktemp -d)
XDG_CONFIG_HOME="$profile/config" XDG_DATA_HOME="$profile/data" \
XDG_CACHE_HOME="$profile/cache" WAYLAND_DEBUG=client \
  "$PREFIX/bin/vlccraft" -I qt --no-one-instance --no-media-library \
  --no-qt-privacy-ask --qt-titlebar --vout=pl --no-audio "$clip" \
  2>"$profile/wayland.log"
python3 extras/package/test-wayland-fullscreen.py "$profile/wayland.log" --cycles 3
```

Wait for the first picture in a decorated window. Double-click the video
center, wait for the controls to hide, then double-click to restore. Wait
for the decoration to settle. Repeat three times without changing window
size or switching media, then quit normally. Verify that the picture fills
the video area, black bands above and below a centered wide film are equal
to within one pixel, and no title-bar pixels remain. Repeat with a UHD
disc and fractional display scaling. Report both the trace and the visual
result. A correct protocol offset cannot establish display color.

On December 18 the fixed build passed three cycles with the UHD file and
three with Gladiator II playlist 00801. In all six cycles the Wayland
video subsurface moved from (3, 30) to (0, 0) and back. This was an
isolated 1600×900 KWin run. Verify the physical 4K display separately.
The 1,437 QML checks ran before the last native positioning change.
The eight scene graph tests and six compositor cycles covered that change.


### Samsung S90D pairing and native UHD retest, December 18

The TV continued showing a code after the sender had exited. Three setup
attempts failed with M4 error 2, including a test that delayed the prompt.
The owner dismissed the old TV screen. A [pairing-only run](../extras/airplay2/README.md)
with a fresh local profile and four masked Qt cells then succeeded. The TV
did not require a full reset. These changes occurred together, so the test
cannot isolate which one resolved the failure.

The next session verified the saved pairing without prompting, then sent
Gladiator II playlist 00801 as 3840×2160 HEVC using the Linux native VAAPI
test mode. Sender logs recorded two seek continuations with the same helper
process. Ten seconds of input buffered in 11.51 seconds at startup and
9.83 seconds after seeking. The encoder target moved from 64 to 48 Mbps
and recovered through 52, 56.333 and 61.027 to 64 Mbps. The viewer confirmed
synchronized picture and sound and reported slight grain. The encoder
converted 10-bit BT.2020 to 8-bit NV12 at unchanged 3840×2160 resolution.
The Radeon driver advertises HEVC Main 10 encoding. Receiver compatibility,
visible overlay and the cause of the grain remain unverified. Compare a
fixed scene locally and over AirPlay at the same timestamp, with matching
TV picture settings, before applying noise reduction or changing bitrate.

For future builds run the Qt input test in the AirPlay helper build script.
It uses an offscreen clipboard and checks non-digit filtering, leading
zeros, paste, Backspace and replacing a selected digit. Confirm rejection
and cancellation leave no plaintext PIN in logs, files or process arguments.

### Native 10-bit AirPlay comparison, December 18

Use the same UHD chapter, TV picture preset and 64 Mbps target for both
sessions. Toggle only `VLCCRAFT_AIRPLAY_MAIN10` in the native VAAPI test.
Record actual target changes, start time, grain in shadows, gradients,
skin tones, brightness, dialogue sync and seek recovery. Check the TV's
HDR indication separately. Keep the original file and local playback settings.

The six-second 24000/1001 fps marker clip passed through P010 upload and
the sender parser. FFprobe reported HEVC Main 10, 3840×2160, yuv420p10le
and 144 decoded frames. All five local marker offsets were within 0.56 ms.
On Gladiator II playlist 00801 the Samsung session used saved pairing and
the AMD encoder logged Main 10 Level 5.2. The first ten seconds buffered
in 21.37 seconds versus 11.51 seconds in the preceding 8-bit session.
One run per condition cannot isolate drive, pairing or encoder costs.

## Normal optical playback and casting, 2026-12-18

1. Use one drive owner. Compare the current disc label and mount with
   `lsblk -no LABEL,MOUNTPOINT /dev/sr0`. A stale Gladiator II UDF mount
   survived a disc swap and caused invalid playlists. Close the reader
   before unmounting and remounting the correct disc read-only.
2. Select **Disc → Play Blu-ray with menus** or **Play DVD with menus**.
   A scripted Linux equivalent hands the same menu-enabled URI to the GUI,
   for example `vlccraft -vv --bluray-menu bluray:///dev/sr0` or
   `vlccraft -vv dvd:///dev/sr0`. Leave renderer, quality, tracks and
   cache at their normal values. Confirm playlist scan, menu and episode
   detection before selecting Cast. Direct-title launches, forced stream
   output and individual MKVs do not qualify for this test.
3. Confirm Episodes opens disc titles, including language and chapter
   details where available. Select two episodes, then start Google Cast
   from the current episode. Switch to another receiver and back to This
   computer. Verify the old socket and badge clear, the same episode and
   tracks resume, time advances, and the controls remain responsive.
4. For a 20-minute run, start timing after first receiver playback. Log
   source, actual encoded size, profile, target, measured throughput,
   buffering, reconnects, lip sync, and dropped frames. Restart the timer
   after a deliberate pause, device switch or episode change. Check TV HDR
   indication separately. Do not count idle, connecting or paused time.
5. On the TV PC, test local HDMI through the Onkyo to Samsung. Record
   the active output, advertised channels and bitstream support, selected
   soundtrack, receiver's decoded format and CEC controls independently.
   Compare stereo, 5.1 and lossless surround where available.

### Evidence and remaining checks

* The Samsung AirPlay file check used the WDRed S01E01 MKV. The viewer
  confirmed sync and smooth playback. The 64 Mbps session transferred
  continuously for 271 sampled seconds before switching tests. A local
  receiver captured Main 10 PQ, BT.2020 non-constant luminance and stereo
  PCM before AirPlay packetization. Mastering and content light metadata
  were absent in that capture. TV HDR activation remains unverified.
* The first MKV attempt sealed the Matroska header before audio was ready.
  The new native path allows two seconds of mux startup and avoids late
  automatic audio replacement. A GUI loopback retry without pinned audio
  contained both video and PCM. Embedded PGS output remains unsupported
  on this AirPlay path.
* A separate forced Google TV test on the physical UHD disc selected
  00801 then 00800. The receiver reported playback with 64 Mbps Main 10.
  This was a trial above the previous 32 Mbps target. Google publishes
  [HEVC Main and Main10 support](https://developers.google.com/cast/docs/media)
  without a fixed Mbps ceiling. Automatic now uses up to 64 Mbps on the
  Streamer, subject to preflight and adaptation. Lower manual settings
  remain available. Confirm actual display output on the receiver.
* The normal full menu run on GOTUHD_S1_D3_B5 found four playlists,
  applied three names and reached the top menu in 32.7 s. The Episodes
  panel reported four entries. Selection of 00800 was logged. MKVCraft's
  saved Season 1 Disc 3 scan and the mounted playlist durations agree on
  00800, 00801 and 00802 at 3470, 3491 and 3379 seconds respectively.
  The offline helper requires the series, season, disc and all three
  ID/runtime pairs. Other editions retain the catalog and menu matcher.
* Run `extras/airplay2/test-switch.sh "$HOME/.local/opt/vlccraft"` on Linux
  with development headers, FFmpeg, a C compiler and Python. Two loopback
  senders check duplicate selection, teardown order and advancing local
  playback. Restarting H.264 between reference frames caused VAAPI errors.
  Three repeat runs after seeking back to a valid decode point passed.
  The file-only seek excludes disc menus and the Cast demux filter.
* Recheck `extras/package/test-cast-preflight.py`, the renderer quality
  and Chromecast retry tests, `node --test modules/gui/qt/tests/test_linux_disc.mjs`,
  and the Rust test suites under `modules/access/bluray-episodes` and
  `contrib-addons/episodes`. The six portable Episodes worker tests also
  require the staged Wasm package and vlccraft-addon-worker.

### GUI seek regression on Google TV

After selecting episode 7, the normal automatic Google TV path confirmed
3840×2160 P010, VAAPI HEVC Main 10 and an initial 55,019 kbps target.
The viewer confirmed 4K with audio. After seeking, the visible clock and
upper-right metrics stopped updating while the receiver stayed in PLAYING.
The Linux MPRIS Position value still advanced. The sender also reduced its
target while sending continuously, so inspect the live rate as well as
the initial target.

For each retest, open through the disc menu, then select the renderer in
the GUI. Drag forward to dialogue, drag backward and seek twice in quick
succession. Compare the elapsed time, thumb and Cast panel against the TV
and MPRIS Position for at least 10 seconds after each seek. Check paused
seeks remain paused and resumed playback advances. Close and reopen the
panel and return to This computer. Keep seek testing separate from the
uninterrupted 20-minute run. Record expected buffering separately from
freezes. The Linux Qt timer samples the player clock every 500 ms during
a renderer session and skips time correction during a drag or pause.

Run the project's Qt qml_test runner on tst_RedesignPlayerChrome.qml with
QT_QPA_PLATFORM=offscreen and QT_QUICK_BACKEND=software. The generic
qmltestrunner lacks the project's testImages helper. The project runner
passed all 41 checks, including the upper-right overlay without local
video. The renderer manager model also passed 18 checks.

In the second normal run the full scan again applied three titles. The
viewer selected 00802 (episode 9) and Google TV started at 64 Mbps.
Receiver sessions 17 through 20 each reached PLAYING. These logs confirm
receiver recovery only. Check the physical GUI separately. A seek interrupted
the previous monitoring interval at 291 seconds. Neither run qualifies as
an uninterrupted twenty minutes.

The preceding exit after local video and Cast triggered a native fault in
CompositorWayland::windowDestroy. The return path tried to use the platform
module after its surface had unloaded. Serialize teardown and module release,
and always run the base class cleanup. In a private KWin Wayland session
with a generated H.264 file, exit once during playback and twice after
Stop. All three post-fix processes exited cleanly. Repeat with a physical
disc and receiver before closing the issue.

### Open failure after seeking on UHD Google Cast

The viewer reported that the TV continued playing after the seek while the
GUI stopped updating, followed by a crash. Treat this as a failed test.
The 02:38 CET core dump belongs to the earlier shutdown (PID 1185322).
The later episode 9 log (PID 1195635) shows session 20 going idle and
the disc input reporting EOF. No second core was listed at 02:42.
The shutdown fix has not been shown to fix this failure. On the next
reproduction, compare the seek destination to the episode duration,
record whether the GUI responds and correlate receiver time, input EOF,
player PID and exit status. Do not count PLAYING alone as recovery.

Next hardware session (ToDoBoard 002) uses local playback on the TV PC.
Keep casting disconnected during the HDMI baseline. Test PC → Onkyo
TX-RZ70 → Samsung S90D. Record the selected audio track, HDMI output
profile and the receiver's displayed input format. Check CEC detection
and remote playback controls separately from audio and lip sync.

### Bottom playback bar loops (038)

Run the offscreen Qt suites RedesignPlayerChrome, RedesignPlayerLayout,
RedesignCustomizationControls and RedesignCustomizationEditor. Check that
previous stock layouts gain Repeat and A–B once, custom layouts stay intact,
and keyboard navigation still reaches the final palette row.

For a manual regression, queue two short files. Cycle Repeat through all
(queue wraps), one (orange with 1, current file restarts), then off (queue
ends normally). Check that L and the queue button show the same state.
On seekable media click A–B at two different times in increasing order.
Watch two returns to A, click again and verify playback passes B. Check that
changing media clears the segment and unseekable live input disables it.

Linux verification on 2026-12-18 covered 148 Qt cases, installed offscreen
MP4 playback and a separate libVLC test with a 0.5–1.9 s segment on a
synthetic clip. Two returns were observed and playback passed 3.6 s after
reset. Disc, receiver and manual queue checks remain separate tests.

### AirPlay repeat and Cast position (039)

Run `extras/airplay2/test-repeat.sh "$HOME/.local/opt/vlccraft"` and
`extras/airplay2/test-switch.sh "$HOME/.local/opt/vlccraft"` with FFmpeg,
ffprobe and a C compiler available. Both substitute a local sender. The
repeat test uses a three-second clip, requires three EOF events with one
sender, and checks for increasing audio and video timestamps across inputs.
The switch test changes renderers and returns to local playback.

On 2026-12-18 the old TS capture jumped from 3.275 s to 0.400 s each pass.
The installed build passed both scripts, the 447-plugin audit, offscreen
MP4 playback and 148 QML checks. A separate staged 3840×2160 HEVC Main 10
and PCM capture with the six-second HDR fixture reached 70.961 s on both
tracks without a backwards PTS. These checks end at the sender boundary.

For hardware verification, repeat a short video twice on Samsung AirPlay 2,
then follow the disc matrix in 039. On Google Cast and AirPlay compare the
thumb with elapsed time for 60 seconds of uninterrupted playback, pause,
seek both ways, then switch back to the PC. Check that the thumb stays
still when paused, follows playback without alternating positions and
responds to manual seeks, A–B returns and repeat boundaries. Record
receiver, source, codec and observed time jumps. The initial Google Cast
report had steady MPRIS time despite visible thumb oscillation, so checking
the clock alone is insufficient.

## 1.0.0 regression procedure

Run from the checkout on Linux. Use a private XDG profile and a virtual
compositor for input automation. Never inject test events into the owner's
desktop. Set PREFIX to the absolute player prefix and BUILD to the configured
build directory. Use the installed binary from that same revision.

```sh
python3 -m unittest discover -s extras/package/release/tests
node --test modules/gui/qt/tests/test_linux_disc.mjs
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  "$BUILD/modules/gui/qt/qml_test" -input modules/gui/qt/tests
make -C "$BUILD/test" test_modules_demux_bluray_menu test_modules_stream_out_chromecast_retry
"$BUILD/test/test_modules_demux_bluray_menu"
"$BUILD/test/test_modules_stream_out_chromecast_retry"
python3 extras/package/test-cast-playback.py "$PREFIX"
for part in pipe video repeat switch
do
    bash "extras/airplay2/test-$part.sh" "$PREFIX" || exit 1
done
bash extras/package/release/linux/playback-soak.sh "$PREFIX" 7260 >cycles.log
```

The Cast mock requires Linux user and network namespaces, OpenSSL, a compiler,
the matching libVLC headers, FFmpeg and ffprobe. It decodes the actual output
in a private network. The AirPlay tests intercept the sender input. Check
receiver pairing, lip sync, image quality and actual HDMI audio separately.

The soak generates five clips with FFmpeg, reuses one libVLC player and
checks pause, resume, two seek directions, decode counters and bounded stop.
AVC also has two A–B returns and a reset. Each line gives elapsed seconds,
cycle, verdict, file, four positions in microseconds, loop returns, video
frames, audio blocks and peak process RSS in KiB. Require a zero exit, the
requested elapsed time and no FAIL rows. Inspect the peak over time. A
watchdog timeout, crash or stuck window needs investigation even when
decoding continues.

### Disc entry points

Reserve the optical drive exclusively. For an episodic disc with three
known offline labels use the following command, adjusting the device and
expected count. This opens the same disc twice and quits through RC.

```sh
extras/package/release/linux/test-disc-launch.sh "$PREFIX/bin/vlccraft" /dev/sr0 3
```

Require both normal menu playback and the direct movie shortcut to start
the lookup, apply the names and enter an active title. Inspect Episodes in
the GUI for missing first or last entries and duplicate bonuses. Start an
episode through the menu, cycle Repeat to Track, seek near the end and
check the same playlist restarts. Switch Repeat off and check the authored
next title. Set and clear A–B, then confirm playback crosses B. Repeat on
DVD, Blu-ray, UHD and each physical receiver available, recording each
combination separately.

### Interaction checks

Run the whole QML suite. Exercise checkbox clicks and keyboard input,
restore settings after reopening the editor, simulate save failure and
retry, and change per-episode track selection. Verify a real profile
restart separately from tests using an in-memory settings store. For Cast,
change device, switch back to local, seek backward and forward, pause and
buffer. Watch both the elapsed time and the status overlay. An unchanged
sample must leave bindings alone. Removed fields must disappear.

In a private KDE session repeat windowed, maximized and fullscreen
transitions from files and disc menus, including center double-click,
Escape, title drag, edge resize, hide/reveal, menu clicks and Back.
Capture the full top edge after auto-hide and check the letterbox region
for a stale strip. A moving media clock alone cannot prove UI responsiveness.

## Linux 1.0.0 release results, 18 December 2026

The published artifacts of release 1.0.0 (since withdrawn)
and the installed desktop player report revision `9831941c39e`. These are
staged results. The last commit updated documentation and the test linker
path. The local playback and AirPlay runs started before the final Google
Cast startup queue change. Google Cast was exercised again after that change.

| Check | Result |
| --- | --- |
| Core player | All 23 executables passed, including EOF, A–B, timer, seeks, track and lifecycle tests |
| GUI | 1,451 QML, 15 window geometry and 8 blocking rectangle checks passed |
| Packaging unit tests | 118 passed, one skipped |
| Local playback | First run 1,316 cycles in 7,261 s. Updated run 1,318 in 7,265 s. No failed cycles. Updated peak RSS 388,768 KiB |
| AirPlay sender capture | One session per run, over two hours each. No backward timestamps. Updated maximum observed packet gap 114 ms |
| Google Cast isolated receiver | 202 consecutive five-case rounds in 7,203 s. Separate control runs completed 269 and 224 rounds |
| Physical episodic UHD | Both launch paths applied three names. Repeat One restarted the same playlist. Off advanced to the next. Four A–B returns followed by successful clear |
| Private KDE session | File and disc each completed four fullscreen entry/exit cycles and 48 geometry changes |
| Distribution | 448 private plugins, 463 ELF files checked. Clean Arch package install and relocated archive passed CLI, Qt playback, worker, GStreamer and AirPlay repeat checks. Additional packaged playback ran 22 cycles in 124 s |

The installed developer prefix contains 447 plugins. The clean distribution
build has its own plugin inventory and declares 237 host dependencies.
A system VLC installation is unnecessary. The release is architecture and
distribution specific. All four uploaded assets matched local SHA-256
digests and the source archive commit matched the tag.

The sender and mock tests do not measure TV lip sync or prove an actual
receiver will keep a session open. Physical DVD and standard Blu-ray repeat
combined with each receiver remain manual regression cases. The HDMI-CEC
and receiver audio path is reserved for the TV PC.

## Follow-up 041 · 18 December 2026

Development build `3de76a090bd` follows the Linux 1.0.0 release. Test on an
isolated profile. Keep an installed player and its matching core and Qt
plugins together, since the new controller calls `vlc_player_TryLock`.

### Repeatable local checks

Build the Qt plugin and its test targets, including the generated test moc
files. Use a build with Qt Quick Test and the matching libVLC development
headers and libraries. Supply a new path for the matrix logs each time.

```sh
extras/package/release/linux/test-gui-matrix.sh "$BUILD" "$PWD/gui-results"
timeout -k 10 900 extras/package/release/linux/test-kwin-resize.sh "$PLAYER" 25
VLCCRAFT_SOAK_SEED=20261218 extras/package/release/linux/playback-soak.sh "$PREFIX" 4550
```

- The matrix uses the current desktop locale, English and Norwegian Bokmål
  at 100%, 125%, 150% and 200%. It requires the en_US and nb_NO UTF-8
  locales. Check both process exits and Qt totals. Record a command's
  status before running a timestamp command that could replace it.
- The KWin script requires Plasma 6, KWaylandClient, Qt 6, a C++ compiler,
  pkg-config, FFmpeg, Wayland client headers, qdbus6, dbus-run-session,
  dbus-monitor and busctl. It uses a private bus, compositor socket,
  temporary configuration and generated media. A round checks pause and
  play, two seeks, four center double-clicks, and a sequence of 48 move,
  resize, maximize and restore requests. Repeat with QT_SCALE_FACTOR set
  to 1.25, 1.5 and 2. Any missing fullscreen transition, player exit,
  queued-argument warning or explicit sync error fails the run.
- In mixed mode each START line records the seed and fixture. Ten seeded
  commands exercise pause, resume, seeks, rate changes and A–B before a
  clock progression check and stop. Replay from the original seed to
  preserve player history. For an isolated reproduction pass the failing
  iteration's seed and only its fixture to the compiled C helper. The
  command sequence is deterministic, decoder and scheduler timing vary.
  Leave the variable unset for the fixed sequence and memory measurements.

### Issues reproduced and fixed

| Area | Finding and verification |
| --- | --- |
| KDE and Wayland | Rapid resize closed the player with a missing explicit sync release point. Removed manual commits on buffers owned by Qt and the video renderer. Registered the queued scale type. The playing and paused 1600×900 letterbox captures both had visible video from y=117 through y=782 and fully black top 44 rows. |
| Shutdown | Two native tests printed successful totals then exited 139. Keeping KWindowSystem mapped through Qt teardown gave six clean exits per binary. |
| Cast | Optional clock and source-size reads skip a busy player lock. A competing thread returned from 1,000 polls for each lock mode before the owner unlocked. Startup audio queue tests cover FIFO order, packet and byte limits, failed sends, reuse, track change and teardown. They passed sanitizers and caught six deliberate mutations. |
| Controls | Fixed mirrored horizontal slider keys and decimal point entry on a Norwegian desktop. Preserved native decimal commas, units and precision. Checked 180 actual Repeat clicks against the MPRIS state. Added 23 dispatcher tests alongside seven disc and scaling checks. |
| Files and rendering | Snapshot file types on the worker so replacing a file with a directory at the same path updates the view. Corrected standalone SVG preview scaling and the test image reference. Kept pixel thresholds unchanged. |
| Language | GNU gettext ignored selected messages in C.UTF-8. The fallback changes only the message category. French and Arabic fixture catalogs passed, including startup and embedded-player checks. |
| Episode names | The Rust matcher checks conflicting catalog durations, rejects an ambiguous 90-second margin and avoids rescanning uniform schedules for each candidate. Fourteen offline tests passed. |
| Lyrics | Avoid reading an empty optional cache. Reject invalid and overflowing timestamps, stable-sort disordered records once, and use binary search for the active line. Tested empty text, Unicode, simultaneous lines, backwards seeks and 50,000 lines. |
| Test infrastructure | Fixed release builds omitting setup inside assertions, a missing header path, outdated fixture APIs, source paths, build flags, singleton lifetimes and locale-sensitive reference strings. The optional prepared metadata target was linked separately with both macro conventions and two Rust workers. All three runs passed 55 cases each. |

### Measurements and scope

The original and indexed lyric lookups produced identical index checksums
over 20,000 queries. The median of three optimized synthetic runs fell
from 1.16 ms to 0.099 ms at 500 lines and from 92.7 ms to 1.19 ms at
50,000 lines. The isolated Rust matcher rejected the same synthetic
uniform schedule in about 0.6 ms for 20 calls, previously about 1.1 s.
These measure specific functions, not video frame rates or physical disc
load times.

The native checks covered 23 player programs, 25 additional metadata and
input programs, 55 media and rendering programs, and 41 Linux Qt programs.
Use the build tree's mock plugin for the two filter tests. The optional
UNC audio fixture was unavailable. The GPU shadow check used Mesa OpenGL
under Xvfb because the headless software backend cannot draw that effect.
The offscreen OpenGL backend alone did not give a reliable image.

The final QML matrix completed 1,453 checks in each of 12 runs, with
zero failures or skips. The final private prefix passed the 447-plugin
runtime audit, 16 playback and casting checks and 118 packaging tests
with one skip. The adaptive 4K case recorded 1,296 frames and no timestamp
gaps. The wireless checks exercised local sender captures and a loopback
receiver. No television, receiver, real disc or HDMI-CEC hardware was
used for this follow-up.

### Endurance log · 09:45–11:47 UTC

Runs overlapped. The installed 1.0.0 baseline started first. The private
candidate repeated the media and Cast checks after the initial fixes.
The translation and decimal-entry fixes landed later. The final build
was separately verified with the full GUI matrix, KDE, short Cast and
AirPlay tests. The full two hours did not run on the final revision alone.

| Run | Elapsed | Result |
| --- | ---: | --- |
| Baseline playback | 7,263 s | 1,317 passes, peak RSS 333,624 KiB |
| Candidate playback | 6,325 s | 1,146 passes, peak RSS 343,108 KiB, stable from cycle 150 onward |
| Seeded mixed controls | 4,552 s | 1,368 passes, 13,680 command choices, seed 20261218 |
| Baseline Google Cast | 7,205 s | 202 complete five-case rounds |
| Candidate Google Cast | 6,347 s | 178 complete five-case rounds |
| Baseline AirPlay | 7,252 s | One sender session, zero backward timestamps, largest measured packet gap 114 ms |
| Final KDE run | 100 rounds | 25 per scale, 4,800 window requests, 400 double-click transitions |

All endurance runners completed with zero failed cycles. The desktop
tests exercised an isolated KWin compositor and generated files. The
results do not guarantee that all devices or input combinations are free
of stalls. Keep the hardware receiver and HDMI tests separate.

## AMD VideoSR with the Windows rules (1.1.0, revision 0b08cced6c5)

Automatic now uses a verified AMD bridge first and LiveActionSR for video
it cannot take. The bridge takes even-sized video of any size below 8K,
8-bit and 10-bit (P010 surface), cropped or not.

| Check | Result |
|---|---|
| Bridge verifier (DVD, 720p, 1080p, 10-bit 1080p) | passed |
| Bridge host-to-host time, RX 9070 | 720p 1.0 ms, 1080p 2.0 ms, 1440p 4.0 ms (median) |
| MCP session, 1 round and disc | 102 of 102 |
| Automatic on 720p, 1080p, 10-bit 1080p, 1440p60, cropped 1080p | AMD VideoSR active, no slowness question |
| Clean container, package and archive | installed and started |

A bridge installed before this revision keeps working, limited to 8-bit
video up to 1280×720; Automatic then uses LiveActionSR for the rest.

## Upscaling soak and picture quality (1.1.0, revision 0b08cced6c5)

`upscale` scenario, 15 minutes, installed release archive, invisible KWin
screen at 3840×2160 (no sound server, so audio is not covered). Every mode
on 720p, 1080p, 10-bit 1080p, 1080p60, 1920×800 and cropped 1080p:

| Mode | Engine seen | Active samples | Frames lost | Questions |
|---|---|---|---|---|
| auto | AMD VideoSR | 70 of 70 | 2 of 5935 | 0 |
| amd | AMD VideoSR | 60 of 60 | 0 of 5083 | 0 |
| balanced | LiveActionSR Balanced | 50 of 50 (+10 cropped, standard as expected) | 1 of 5087 | 0 |
| quality | LiveActionSR Quality | 50 of 50 (+10 cropped, standard as expected) | 0 of 5085 | 0 |

9 of 9 checks, clean exit, no crash.

Picture quality, `compare_upscalers.py` on the 12 most detailed of 60
frames of a 1080p Blu-ray film, shrunk to 960×540 and doubled again (PSNR
in dB against the original; SSIM in the same order was within 0.003):

| Half-size input | Standard | LiveActionSR Balanced | LiveActionSR Quality | AMD VideoSR |
|---|---|---|---|---|
| uncompressed | 42.67 | 42.24 | 42.22 | 42.56 |
| H.264 CRF 18 | 39.96 | 40.33 | 40.36 | 40.07 |
| H.264 CRF 23 | 38.13 | 38.50 | 38.57 | 38.25 |
| H.264 CRF 28 | 35.91 | 36.19 | 36.26 | 36.00 |

On compressed input, the usual case, LiveActionSR comes closest to the
original, then AMD VideoSR, then standard scaling; all differences are
below 0.5 dB and hard to see. AMD VideoSR gives the softest picture
(detail ratio 0.59 to 0.70 against 0.66 to 0.85 for LiveActionSR) at a
fraction of LiveActionSR's GPU cost. One film only, 540p input: a 4K source
is needed to measure 1080p input.
