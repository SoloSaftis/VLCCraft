# Hand-off to Linux: finishing 1.1.0

Written 20 December 2026 from the Windows side. Windows 1.1.0 is the
head of `master`, release `1.1.0-windows`; the release notes name the
exact revision.
The owner wants the Linux version finished to the same level. Delete this
file when the Linux side has handled it.

How to read it: section 1 is the order of work. Sections 2 to 6 are the
tasks, each with what exists, where it is, what Linux has to do and how to
check it. Section 7 lists every variable, value and text that must match
between the two systems. Section 8 says what was and was not tested, so
nothing here is taken as proven when it is not.

Words used: "driver upscaler" is the graphics vendor's own video
upscaler (Intel VSR, RTX VSR, AMD VideoSR). "LiveActionSR" is the player's
own model, in two sizes, Balanced and Quality. "The question" is the
dialog titled "AI upscaling is too slow".

## 1. Order of work

1. Pull `master`. Build it on Linux from a clean build directory (the
   worker rename, section 2, leaves an old binary in a used one).
2. Run the tests listed in section 2 and `npm test` in `extras/mcp`.
   Fix what the Windows work broke before adding anything.
3. Section 3: the Open Disc panel.
4. Section 4: the upscaling rules in the Linux output.
5. Section 5: check the remote control and MCP tools on Linux.
6. Section 6: the disc menu fix, the Episodes entry and the bar tint.
7. Test with AMD and NVIDIA graphics if the hardware is at hand, then make
   the Linux 1.1.0 release. Keep the "not tested" notes in the release
   text for what nobody tried.

Shared files the Windows work changed and Linux has never compiled:

| File | What changed |
|---|---|
| `modules/control/cli/cli.c` | commands `upscale` and `quality`, includes `vlc_playlist.h` and `vlc_vout.h` |
| `modules/gui/qt/maininterface/mainctx.cpp`, `mainctx.hpp` | variable `vlccraft-scale-request`, callback `ScaleRequestCB`, signal `scaleRequested(QString)`; a Windows-only block that reads the first DXGI adapter |
| `modules/gui/qt/player/qml/redesign/RedesignPlayer.qml` | `onScaleRequested`, `driverScaleName`, `intelAvailable`, the `scale-intel` menu row, the Open Disc panel |
| `modules/gui/qt/player/qml/redesign/RedesignPlayerView.qml` | `playbackTint` |
| `modules/access/bluray.c` | debug lines in shared parts; the rest is inside the Windows branch |
| `extras/mcp/server.cjs`, `test.cjs`, `README.md` | tools `quality`, `upscale`, `disc` |
| `src/input/decoder.c` | removes overlay channels with the video decoder (section 6) |
| `modules/gui/qt/menus/qml_menu_wrapper.cpp`, `.hpp` | property `episodesAvailable`, Episodes entry in the Playback menu (section 6) |
| 35 files of the worker rename | section 2 |

## 2. The add-on worker is now `vlccraft-addon-worker`

The program that runs add-on modules in their own sandbox process was
named `hakone-addon-worker`. Every occurrence of that name was replaced:

- the Rust crate: `modules/gui/qt/addons/worker/Cargo.toml` and
  `Cargo.lock`. The crate name is the binary name, so Cargo now writes
  `target/release/vlccraft-addon-worker`;
- the path the player looks for: `modules/gui/qt/addons/addon_manager.cpp`
  (`applicationDirPath()/vlccraft-addon-worker`), and the build-tree
  fallback `VLC_ADDON_WORKER_BUILD_PATH`;
- the build files: `modules/gui/qt/Makefile.am`, `meson.build`,
  `addons/CMakeLists.txt`, `scripts/build-addon-worker.py`;
- the release scripts and their tests: `extras/package/release/package.py`,
  `package-linux.sh`, `build-msi.py`, `addon_runtime_check.py`,
  `tests/test_package.py`, `test_msi.py`, `test_addon_runtime_check.py`,
  `test_addon_toolchain.py`;
- Arch: `extras/package/arch/PKGBUILD`, `runtime.sh`, `README.md`;
- `extras/package/vlccraft-linux.sh`, `test/addon_app_smoke.py`,
  `contrib-addons/sdk/actions/check/action.yml` (also its cache key and
  temporary folder names), `contrib-addons/sdk/templates/check-templates.py`,
  the documentation and `CREDITS.md`.

Kept on purpose, so that add-ons written for Hakone still load. Do not
rename these:

- add-on ids `org.hakone.episodes`, `org.hakone.tvmaze`,
  `org.hakone.thesubtitledb`;
- the `x-hakone-...` manifest keys;
- the environment variables `HAKONE_ADDON_WORKER` and
  `HAKONE_ADDON_PYTHON` that the SDK tests read.

What can go wrong on Linux, and how to check:

- **Two binaries.** A build directory used before the rename still holds
  `hakone-addon-worker`. On Windows the install step copied both into the
  package folder. Build clean, then check that the stage and the finished
  packages contain `vlccraft-addon-worker` and no `hakone-addon-worker`.
- **File patterns.** `PKGBUILD` and `runtime.sh` list the worker by name
  next to the pattern `'vlccraft*'`. The worker now also matches that
  pattern. Read those `find` expressions once and make sure the worker is
  not handled twice or caught by an exclusion meant for another helper.
- **Tests to run:** `python -m pytest extras/package/release/tests`,
  `make check` for the Qt add-on tests (their names start with
  `test_qt_addon_`), `test/addon_app_smoke.py`, and the SDK action's
  `tests/test_worker.py`.
- **In the player:** start with `-vv`; the log must show
  `Add-on helper launch 1: vlccraft-addon-worker`. Then use one bundled
  add-on for real, for example fetch episode names, to see the worker do
  work.

Checked on Windows: full build, package contents, and that log line.
Not checked anywhere: the Linux build and packages, the Python tests, the
MSI script, and an add-on doing real work through the renamed program.

## 3. Open Disc panel

### What the owner wants

On Windows, **Open Disc** (right-click menu → Open Disc, the **Media** menu,
or Ctrl+D) no longer opens the old Open Media window with its Disc tab. It
opens a small panel inside the player. The owner likes this and wants Linux
to open discs the same way.

![Open Disc panel on Windows](screenshots/open-disc-windows.png)

### How it looks and behaves on Windows

- A card in the centre of the player window, over the dimmed idle picture
  or video. It is drawn inside the player, not as a separate window.
- Up to 480 x 330 design pixels, 20 pixels of padding, never wider or
  taller than the player minus 24 pixels. Same surface, combo boxes and
  buttons as the other redesigned dialogs, in light and dark themes.
- From top to bottom:
  1. the heading **Open Disc**;
  2. a format box: DVD, Blu-ray, Audio CD, VCD, DVD-Audio. It starts on the
     format used last time (setting `disc/lastFormat`, default DVD);
  3. a drive box with the optical drives, for example `E:`. With no drive it
     is disabled and reads "No drive found. Insert a disc and refresh.";
  4. **Refresh** (lists the drives again) and **Advanced…** (closes the
     panel and opens the old Open Media window on its Disc tab);
  5. **Cancel**, **Skip menus** and **Play with menus**. Play with menus is
     the highlighted default. For Audio CD, VCD and DVD-Audio, Skip menus is
     hidden and the last button reads **Play**.
- Keyboard focus starts on the format box. The panel is modal; the rest of
  the player is dimmed.
- What the buttons play:
  - Play with menus: `dvd:///E:/` or `bluray:///E:/`;
  - Skip menus: `dvdsimple:///E:/` or `bluray:///E:/?play=main`;
  - the other formats: `cdda:///E:/`, `vcd:///E:/`, `dvda:///E:/`.
- The play buttons are disabled while an eject is pending.

### Where the code is

- `modules/gui/qt/player/qml/redesign/RedesignPlayer.qml`
  - `showDiscDialog()`: the first line sends every system except Windows to
    the old dialog: `if (Qt.platform.os !== "windows") { DialogsProvider.openDiscDialog(); return }`.
    This is the line that keeps Linux on the old window.
  - `DiscControls.Dialog { id: discPicker; objectName: "redesignDiscPicker" … }`:
    the panel itself.
  - `playDisc(letter, kind, skipMenus)` and `discDrives()`: both work with
    Windows drive letters only.
- `modules/gui/qt/dialogs/dialogs_provider.cpp`: `openDiscDialog()` emits
  `showRedesignDisc()` when the redesigned player is connected, otherwise
  it calls `openAdvancedDiscDialog()` (the old window).

### For the Linux side to do

- Show the same panel on Linux instead of the old Open Media window.
- Replace the drive-letter parts for Linux: list optical drives as device
  paths (for example `/dev/sr0`), accept them in `playDisc`, and build the
  locations from the device path. Keep the Linux mount handling that the
  old dialog and the Blu-ray module already rely on.
- Keep **Advanced…** leading to the old window, as on Windows.
- Check the panel with no drive, with an empty drive, and with a DVD, a
  Blu-ray and an audio CD, with the keyboard only, in light and dark themes.

### Not checked on Windows

- I looked at the panel with one Blu-ray drive holding a UHD disc, dark
  theme, on one display. Light theme, no drive, several drives, DVD and
  audio CD were not looked at.
- Refresh, Advanced… and Skip menus were not clicked in this check.

### Other disc changes, no Linux work except a build

These are separate from the panel and need no Linux work except a build:

- The Windows package now includes `libaacs.dll`, built by
  `contrib/src/aacs` with a one-line patch so that Windows stops, as Linux
  does, when the drive reports no active AACS for the disc. No keys are
  included.
- The Windows branch of `retryDiscEdition` in `modules/access/bluray.c` now
  gets the volume name from Windows and no longer drops the helper's row
  when its exit code cannot be read.
- Shared code: `reopenDiscEdition` has one new debug line. **The Linux
  build of this revision was not run.**

## 4. AI upscaling

### 4.1 The rules the owner decided

1. **No source size limit.** A driver upscaler takes video of any size.
   LiveActionSR takes any source below 8K (`width < 7680 && height < 4320`).
2. **Never switch off unasked.** When an upscaler keeps missing deadlines
   the player asks once per playback. Until the user answers, upscaling
   stays on.
3. **Try a lighter step first.** Before asking, an upscaler that can aim
   lower does so by itself. The question then offers a further lighter
   step as a third button where one exists.
4. **10-bit video is upscaled too**, by whichever engine can take it.
5. **HDR video is not upscaled** unless an experimental option is on.
6. **The hardware upscaler is a visible choice** in AI & MCP → Preferred
   AI mode, named after the adapter in use.
7. **Say what really runs.** The quality panel names the engine that is
   active, not the one that was asked for.

### 4.2 How Windows does it

All in `modules/video_output/win32/direct3d11.cpp` unless another file is
named. Read these, they are the model for the Linux code.

**Which engine.** `vlccraft-video-scale` on the libvlc object: 0 off,
1 LiveActionSR Balanced, 2 automatic, 3 LiveActionSR Quality, 4 AMD and
5 NVIDIA (Linux only). On Windows mode 2 is the driver upscaler
(`D3D11_NativeScale` in `d3d11_scaler.cpp`); when the driver has none, or
refuses the picture, mode 2 falls back to LiveActionSR Balanced and logs
"Native video upscaling unavailable, trying LiveActionSR Balanced".

**When it counts as too slow** (`budget()` in `dvd_sr.h`). Two tests, the
same two the Linux output already has:

- skipped frames: three times in a row the gap between two pictures is
  more than 1.5 frame intervals and less than 250 ms, while rendering took
  longer than one interval;
- missed deadlines: in two windows of 25 pictures in a row, 4 or more
  were shown more than 3 ms late.

Either sets `failed`. The log lines are "GPU upscaling keeps skipping
frames" and "GPU upscaling keeps missing deadlines". After any decision
the counters are cleared with `keepGoing()`.

**The steps, in order,** when `failed` is set and no question was asked
yet (`scaleAnswer == ScaleNotAsked`):

1. Driver upscaler at display size, and 1.5 times the source is smaller
   than the display size in both directions (`scaleCanDrop`): set
   `scaleLevel = 1`. The target becomes `source × 6 / 4`. No question.
   Log: "%s misses deadlines, lowering its target to 1.5 times the
   source". The normal scaler does the rest of the way to the display.
2. Otherwise ask. The question gets the third button when a lighter step
   exists: for the driver upscaler when 1.25 times the source is smaller
   than the display size (`scaleCanLighten`), for LiveActionSR Quality
   always, for LiveActionSR Balanced never.
3. Answers:
   - **Keep upscaling:** nothing changes, counters cleared, no further
     question in this playback;
   - **Turn upscaling off:** off for this video; the quality panel shows
     "fallback";
   - **Use lighter upscaling:** driver target `source × 5 / 4`, or
     LiveActionSR Balanced instead of Quality. It applies only to the mode
     the question was asked for (`scaleAskMode`): if the user then picks
     another mode in the menu, that mode starts normally.
4. One question per playback. "Per playback" is the lifetime of the video
   output; a new file gets a new one.

**The dialog.** `AskSlowScale` runs `vlc_dialog_wait_question` on its own
thread, so rendering never waits. Type `VLC_DIALOG_QUESTION_WARNING`.
Cancel button "Keep upscaling" (returns 0), first action "Turn upscaling
off" (1), second action "Use lighter upscaling" (2) or NULL. Escape and
closing the dialog therefore mean keep. The exact texts are in section 7.
The thread is cancelled with `vlc_interrupt_kill` when a remote control
answers or the output closes, and joined in `Close`.

**10-bit and software-decoded video (Windows and Intel only).**
`SelectOutputFormat` asks for NV12 when the source is I420 or YV12, and
for P010 when it is `VLC_CODEC_I420_10L`, so that software-decoded
pictures reach the driver. The 10-bit request is skipped for HDR sources
unless the HDR option is on. For P010 the Intel driver uses its video
scaler and not the AI model, so the engine is named "Intel video scaling".

**HDR.** The block is skipped when the source transfer is PQ or HLG or it
has mastering luminance, unless `--d3d11-hdr-upscale` is given (module
option, default off). With it, LiveActionSR runs on the PQ luma and the
driver scaler takes P010 HDR. Nobody has judged the picture.

**The status string** `vlccraft-hdr-status` on the video output object:
`surface|source → shown size|upscaled size|engine|state`. "Upscaled size"
is the upscaler's real output (2880×1620 after step 1, twice the source
for LiveActionSR). State is `active`, `starting`, `fallback` or
`standard`; the two middle fields are empty unless active.

### 4.3 What Linux has today

`modules/video_output/libplacebo/display.c`, in the render function:

- the size limit: `requested = mode && w && h && w <= 1280 && h <= 1280 &&
  (w <= 720 || h <= 720) && place->width > w && place->height > h`;
- mode 2 is LiveActionSR, not a driver upscaler: Quality for sources at
  30 frames per second or slower (`interval >= 33 ms`), Balanced above;
- modes 4 and 5 are the vendor engines through `vendor_render`; they and
  LiveActionSR all double the picture (`ReportHdr` prints `w*2, h*2`);
- `eligible` also needs: no user shader hook, no Dolby Vision or HDR10+
  mapping active, `!pl_color_space_is_hdr`, I420, YV12 or NV12 (8-bit
  only), no crop, and a full-size luma plane;
- LiveActionSR needs `max_tex_2d_dim >= 4 × width` (Balanced) or
  `8 × width` (Quality);
- the same two slowness tests as Windows, but they end in
  `sys->scale_failed = true` with "Disabling %s after repeated skipped
  frames" or "... missed deadlines". **This is the silent switch-off the
  owner does not want.**

### 4.4 What Linux has to do

1. **Remove the size limit** from `requested`. Keep `place > source` in
   both directions. For LiveActionSR keep "below 8K" and the existing
   texture-size test, which already refuses what the GPU cannot hold. For
   the vendor engines find out what sizes `vendor_render` and the
   libraries behind it accept before promising "any size"; if there is a
   limit, keep it and write it down.
2. **Replace the two `scale_failed = true` lines** in the slowness tests
   with the steps of 4.2. Leave the other uses of `scale_failed` alone:
   they mean the engine is unavailable or failed to render, and those
   stay silent fallbacks with their existing log lines.
3. **Lighter steps on Linux.** No Linux engine has a free target size,
   they all double, so the steps are other engines:
   - Quality → Balanced is the lighter step for LiveActionSR, as on
     Windows;
   - mode 2 picks Quality for film-rate video by itself. Suggested: let it
     drop to Balanced without asking the first time it is too slow (this
     is Linux's version of step 1), and ask only if Balanced is too slow
     as well;
   - for AMD and NVIDIA there is no smaller target today. Either offer
     LiveActionSR Balanced as their lighter step, or show the question
     with two buttons. Decide with the owner; do not show a third button
     that does nothing.
4. **The question.** Same title, texts and button order as section 7,
   through `vlc_dialog_wait_question` on a thread of its own, never from
   the render function. Copy the pattern of `AskSlowScale`: an atomic
   answer state (`ScaleNotAsked, ScaleAsking, ScaleKeep, ScaleOff,
   ScaleLighter`), set to "asking" before the thread starts, and
   `compare_exchange` from "asking" on both the dialog and the remote
   side so that the first answer wins.
5. **Serve `vlccraft-scale-ask`** exactly as in section 7, so the remote
   control and the MCP tools work unchanged.
6. **10-bit.** `eligible` takes only 8-bit formats. Check whether the
   LiveActionSR hook and `vendor_render` can take a 10-bit luma plane
   (`VLC_CODEC_I420_10L`, `VLC_CODEC_P010`); most 1080p HEVC files are
   10-bit SDR. If an engine cannot, leave it out and say so.
7. **HDR.** Keep `!pl_color_space_is_hdr`. If the owner wants the
   experiment on Linux too, add an option of the same kind and keep it off
   by default.
8. **Status string.** Keep the format. If an engine's output is no longer
   always twice the source, print the real size.
9. **Menu text.** `RedesignPlayer.qml`, row `video-upscale`: Windows
   shows "Other video", Linux "Other video (source ≤ 720p)". Remove the
   Linux text when the limit is gone.
10. **Log lines.** Use the Windows wording so that one set of search words
    works on both: "%s misses deadlines, asking whether to keep it".

Check on Linux, with `-vv`: a 720p and a 1080p file at 24 and at 60
frames per second in each mode; each button of the question; that
"Turn upscaling off" lasts only for that file; that the question comes
once per file; a 10-bit file; an HDR file (must stay untouched); seeking
and pausing during upscaling (must not bring up the question).

### 4.5 Measured on Windows

Intel Arc 140T, 4K display, test patterns, about 15 to 25 seconds each.
Late-picture counts vary a lot between runs; read them as "held" or "did
not hold".

| Source and mode | What happened |
|---|---|
| 720p24, driver | held at 3840×2160, 1 late picture |
| 1080p24, driver | usually held at 3840×2160; one run in four dropped to 2880×1620 |
| 1080p30, driver | dropped to 2880×1620, no question |
| 1080p60, driver | dropped, then asked; "lighter" gave 2400×1350 |
| 1080p24, LiveActionSR Quality | too slow, asked; "lighter" gave Balanced |
| 1080p60, LiveActionSR Balanced | too slow, asked with two buttons |
| 1080p24 10-bit, software decoded | Intel video scaling, 2 to 3 late |
| 1080p HDR10, option off | not upscaled |
| 1080p HDR10, option on | LiveActionSR Balanced active (too slow), or Intel video scaling active |

Compute-engine load of the Intel model at 1080p → 4K was 75 to 92% before
the steps existed. That is why step 1 was added.

### 4.6 The menu and who owns the setting (shared code)

- The settings: `video/upscaleEnabled`, `video/upscaleMethod` (`auto`,
  `intel`, `amd`, `nvidia`, `balanced`, `quality`),
  `video/dvdNeural2x` (DVDs) and `video/lowResNeural2x` (other video).
- `RedesignPlayer.qml` computes `scaleCommand` from them and sends it as
  a hotkey whenever it changes: `0x00720000` off, `…01` Balanced, `…04`
  automatic, `…05` Quality, `…06` AMD, `…07` NVIDIA. `scaleKey` in
  `src/libvlc.c` turns the hotkey into `vlccraft-video-scale`. `intel`
  and `auto` both send `…04`.
- The command is sent again when playback starts or stops. That is why a
  remote control must not write `vlccraft-video-scale` itself: the window
  would overwrite it. So `MainCtx` creates the string variable
  `vlccraft-scale-request` on the libvlc object; `upscale <mode>` writes
  the mode name there; `ScaleRequestCB` emits `scaleRequested(mode)` on
  the interface thread; `onScaleRequested` in `RedesignPlayer.qml` sets
  the same properties as the menu and saves them.
- Details of `onScaleRequested`: `off` calls `setUpscaleEnabled(false)`;
  any mode turns upscaling on and switches on the DVD switch when a DVD is
  playing, otherwise the video switch; `auto` leaves a saved `intel`
  alone because both mean the same.
- **For Linux to check:** `amd` and `nvidia` are saved as asked, but
  `scaleCommand` uses them only when the probe found that engine
  (`amdAvailable`, `nvidiaAvailable`, bits 1 and 2 of
  `MainCtx.videoSRMask`); otherwise it sends automatic. Decide whether a
  request for a missing engine should be refused instead, and if so do it
  in `onScaleRequested`.
- Windows names the driver entry from the first DXGI adapter: bit 4 Intel,
  8 NVIDIA, 16 AMD of `videoSRMask`, shown as "Intel VSR", "RTX VSR" or
  "AMD VideoSR"; the saved method stays `intel`. Bits 1 and 2 belong to
  the Linux probe (`MainCtx::probeVideoSR`), which is unchanged.

### 4.7 Intel graphics on Linux

Nothing here was tried; it is a list of what to find out, in the order
that costs least.

Windows reaches Intel's model through the Direct3D 11 video processor
(the driver's own extension). Linux has no such entry in the player today:
mode 2 on Linux is LiveActionSR, and the menu shows no driver upscaler for
Intel there (`videoSRMask` bit 4 is set on Windows only).

1. **LiveActionSR on Intel is the path that exists.** It is a Vulkan
   shader and should run on Intel's Mesa driver (ANV). The Windows numbers
   are the warning: on an Arc 140T, Balanced was too slow for 1080p and
   Quality far too slow, while 720p and below is where it fits. So after
   task 1 of 4.4 expect the question often on Intel at 1080p. Measure
   720p and 1080p at 24 and 60 frames per second on the Intel machine and
   write the numbers into this file.
2. **Find out whether Intel's driver scaler can be used.** Two places to
   look, neither verified:
   - VA-API video processing of the iHD driver (`intel-media-driver`):
     `vainfo` must list `VAEntrypointVideoProc`; its scaling has a
     high-quality mode. This is a conventional scaler like "Intel video
     scaling" on Windows, not the AI model. The player already has VA-API
     filters in `modules/hw/vaapi/`; check what they offer before writing
     anything new.
   - Intel VPL: newer headers have an AI super resolution setting for
     video processing. Check in the installed VPL headers and runtime
     whether it exists and whether the Linux runtime accepts it on the
     target GPU. If it does not, stop there and say so.
3. **Only if step 2 finds something that works:** add it as mode 2's
   engine for Intel on Linux, give it the names of section 7 ("Intel VSR"
   for the AI model, "Intel video scaling" for the plain scaler), set bit
   4 of `videoSRMask` on Linux when it is usable, and give it the same
   steps and question as 4.2. A free target size makes the 1.5 and 1.25
   steps possible, as on Windows.
4. **If step 2 finds nothing:** leave the menu as it is, keep LiveActionSR
   as the only engine on Intel, and tell the owner; do not show an
   "Intel VSR" entry that is LiveActionSR underneath.

## 5. Remote control and MCP server

The player side is in `modules/control/cli/cli.c`, which Linux has never
compiled in this form.

- `quality` prints three lines: `status: <vlccraft-hdr-status or none>`,
  `mode: <name>`, `question: none | pending | pending, lighter step
  offered`.
- `upscale` without argument prints `mode: <name>`.
- `upscale <off|balanced|auto|quality|amd|nvidia>`: with the window open
  it answers `requested: <mode>`, without it (`-I dummy`, no
  `vlccraft-scale-request`) it writes `vlccraft-video-scale` and answers
  `mode: <mode>`. `amd` and `nvidia` are refused outside Linux
  ("Unknown upscaling mode").
- `upscale <keep|lighter|stop>` answers the question. Errors: "No
  upscaling question is waiting for an answer", and for `lighter` on a
  two-button question "This question offers no lighter upscaling step".
- The mode names are the array `scale_modes`; its index is the value of
  `vlccraft-video-scale`. Do not reorder it.
- In the pipe protocol (`--rc-stdio`) the command and its argument are
  separated by a **tab**. With a space the whole line is taken as the
  command name and the reply is an error with no text.

The MCP server (`extras/mcp`): tools `vlccraft_quality`,
`vlccraft_upscale` (`mode` is one of the nine words above, optional) and
`vlccraft_disc` (`format`: dvd, bluray, cdda, vcd, dvda; `mode`: menus,
direct; only the drive named in `VLCCRAFT_DISC`). 57 commands and six
companion tools, 63 in all. `discURL` builds `dvd:///E:/` style locations
for a drive letter and `dvd:///dev/sr0` style for a Linux device; direct
mode is `dvdsimple:` for DVD and `?play=main` for Blu-ray.

For Linux to do:

1. `npm ci && npm test` in `extras/mcp`. One test is skipped on Windows
   because it is Linux only; it must pass.
2. With a disc in the drive: `VLCCRAFT_DISC=/dev/sr0`, then
   `vlccraft_disc` once per format you have. On Windows only the location
   building was tested, no DVD, CD or VCD was played through the tool.
3. `vlccraft_upscale` with each mode; look at the AI & MCP menu after
   each; quit and start the player; the mode must still be set.
4. After 4.4: bring up the question, read `vlccraft_quality`, answer with
   each of the three words in separate runs.
5. The packaged MCP files (`mcp/server.cjs`, `NOTICES.txt`, `README.md`)
   come from `npm run build` (folder `dist`). On Windows no build rule
   copies them; the package kept a stale `server.cjs` until they were
   copied by hand. Check how the Linux packages get them, and that the
   packaged `server.cjs` contains the word `lighter`.

Known limits, the same on both systems: a remote answer is taken when the
next picture is rendered, so while playback is paused the dialog stays on
screen. A mode request sent before the player view has loaded is lost.
Reading the mode straight after a request can show the old one for a
moment, because the window applies it on its own thread.

## 6. Smaller changes in shared code

**Disc menu graphics stayed on screen after the disc (core, all systems).**
Play a Blu-ray with menus, then open a file: the menu's buttons stayed
drawn over the new video, or in its black bars when the shape differed.
Cause: the Blu-ray module is closed after its video decoder, so its
`ES_OUT_VOUT_DEL_OVERLAY` finds no decoder and does nothing, and the video
output, which is kept for the next item, keeps the overlay channel. Fix in
`src/input/decoder.c`: the decoder remembers the channels it registered in
`vlc_input_decoder_AddVoutOverlay` (`video.overlays`, up to 8) and
unregisters them before it returns the video output
(`input_resource_PutVout`). Tested on Windows with one UHD disc: menu →
file, file → main film → file. **Linux very likely had the same fault;
check it the same way with a Blu-ray that has a menu.**

**Episodes in the Playback menu (shared code).** When the Episodes panel
is available (`view.discEpisodes` or the bundled Episodes add-on panel is
shown), the top Playback menu starts with **Episodes** and a separator.
It opens the same panel as the control bar's Episodes button
(`view.togglePanel`). `QmlMenuBar::popupPlaybackMenu` inserts the action
and emits `customActionTriggered("episodes")`; `RedesignPlayer.qml` sets
`episodesAvailable` and handles the id. Tested on Windows with three files
named `Test.Show.S01E01` to `E03` (entry present, opens the list) and with
a single film (entry absent). Not tested with a disc's episode list.

**The bars over the video.**

`playbackTint` in `RedesignPlayerView.qml` is the darkness of the top and
bottom bars while something plays. It was 0.58 on Linux and 0.78 elsewhere.
The owner found the Windows bars not transparent enough, so it is now 0.58
everywhere except macOS (0.78). Linux is unchanged; just look once that the
bars still read well over a bright and over a dark picture.

## 7. Values and texts that must match

**`vlccraft-video-scale`** (integer, libvlc object): 0 off, 1 Balanced,
2 automatic, 3 Quality, 4 AMD, 5 NVIDIA.

**`vlccraft-scale-request`** (string, libvlc object, created by the Qt
interface): `off`, `balanced`, `auto`, `quality`, `amd`, `nvidia`.

**`vlccraft-scale-ask`** (integer, video output object, created by the
video output when it opens and destroyed when it closes):

| Value | Written by | Meaning |
|---|---|---|
| 0 | output | no question |
| 1 | output | question open, two buttons |
| 5 | output | question open, with "Use lighter upscaling" |
| 2 | remote control | keep |
| 3 | remote control | turn off |
| 4 | remote control | lighter; valid only after a 5 |

The output reads the variable once per rendered picture while the question
is open. On 2, 3 or a valid 4 it takes the answer if none was given yet,
closes the dialog and writes 0. On a 4 that was not offered it writes 1
back. When the dialog is answered on screen it also writes 0.

**`vlccraft-hdr-status`** (string, video output object):
`surface|source → shown size|upscaled size|engine|state`. Engine names in
use: "Intel VSR", "Intel video scaling", "RTX VSR", "AMD VideoSR",
"NVIDIA VideoSR", "LiveActionSR Balanced", "LiveActionSR Quality".

**The question:**

- title: `AI upscaling is too slow`
- text, two buttons: `The graphics processor cannot upscale this video in
  time, so pictures are late or lost and playback may stutter. You can
  keep upscaling or turn it off for this video.`
- text, three buttons: `The graphics processor cannot upscale this video
  in time, so pictures are late or lost and playback may stutter. You can
  keep upscaling, use a lighter upscaling step or turn it off for this
  video.`
- buttons: `Keep upscaling` (cancel), `Turn upscaling off` (first
  action), `Use lighter upscaling` (second action).

Copy the strings from `AskSlowScale` rather than from this file, so the
translations are shared.

## 8. What was and was not tested

Tested on one Windows 11 PC with an Intel Arc 140T and a 4K display:
everything in the table of 4.5; each button of the question; a playback
stability run through the remote control (seven file types in a row, 25
fast seeks, pause, speed changes, frame stepping, fullscreen toggles,
mode changes, stop and play loops, quick item switches, leaving with the
question open, disc and file in turn): no crash, no Direct3D error, clean
exit each time; remote
`keep`, `stop` and `lighter`; a mode request through the MCP server and
that it was saved; the worker rename as far as section 2 says; the bar
tint by measuring a screen capture; the Open Disc panel as far as section
3 says. An independent review of the last code changes found no crash or
race; its logic findings were fixed before the build.

Not tested:

- anything on Linux: the build of the shared code, the rename, the
  packages;
- NVIDIA and AMD graphics, on either system;
- sources above 1080p;
- how the upscaled picture looks. Only logs, late-picture counts and GPU
  load were read;
- HDR upscaling by eye;
- `vlccraft_disc` with a real DVD, Audio CD or Video CD;
- an add-on doing real work through the renamed worker;
- the MSIX installer. It is signed with a throw-away test certificate
  that must not be added to the Trusted Root store of a real computer;
  test it in Windows Sandbox or a virtual machine.

**Run the same stability script on Linux.** It is now in the repository
as `extras/package/release/playback-remote-stability.cjs`, with six
scenarios (files, question, controls, window, buttons, disc);
[linux-stability.md](linux-stability.md), section "Remote-control
stability run", says how to run it, what each scenario checks, which two
need a small helper on Linux, and what Windows scored. Add the Linux
results to that section.

Seen and not fixed: the log line "main error: buffer deadlock prevented"
appears when a UHD disc starts or is left (six times in the disc run), and
"hardware acceleration picture allocation failed" once during quick item
switching. Playback went on in each case.

Not built:

- remembering the lighter step for the next video of the same kind;
- a menu entry for HDR upscaling; it is a command-line option only.
