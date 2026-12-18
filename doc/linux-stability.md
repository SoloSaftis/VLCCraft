# VLCCraft Linux stability and release checks

Repeat this checklist on the installed candidate before tagging a build.
Use the [benchmark procedures](playback-benchmarks.md) for file, HLS,
HDR, subtitle, disc, GPU, quality and timing measurements. Use the
[AirPlay setup](../extras/airplay2/README.md) for helper prerequisites.
Keep local media, receiver identifiers, pairing material and logs private.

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
