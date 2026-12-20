# Hand-off to Linux: Open Disc panel, AI upscaling rules, MCP server

Written 20 December 2026 from the Windows side, last updated for the final Windows 1.1.0
build (merged into `master`). Delete this file when the Linux side
has handled it. Three subjects: the Open Disc panel, the new AI upscaling
rules, and notes for the MCP server.
It replaces an earlier version of this hand-off that described the disc's
own menu during playback; that was not what the owner meant.

## What the owner wants

On Windows, **Open Disc** (right-click menu → Open Disc, the **Media** menu,
or Ctrl+D) no longer opens the old Open Media window with its Disc tab. It
opens a small panel inside the player. The owner likes this and wants Linux
to open discs the same way.

![Open Disc panel on Windows](screenshots/open-disc-windows.png)

## How it looks and behaves on Windows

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

## Where the code is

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

## For the Linux side to do

- Show the same panel on Linux instead of the old Open Media window.
- Replace the drive-letter parts for Linux: list optical drives as device
  paths (for example `/dev/sr0`), accept them in `playDisc`, and build the
  locations from the device path. Keep the Linux mount handling that the
  old dialog and the Blu-ray module already rely on.
- Keep **Advanced…** leading to the old window, as on Windows.
- Check the panel with no drive, with an empty drive, and with a DVD, a
  Blu-ray and an audio CD, with the keyboard only, in light and dark themes.

## Not checked on Windows

- I looked at the panel with one Blu-ray drive holding a UHD disc, dark
  theme, on one display. Light theme, no drive, several drives, DVD and
  audio CD were not looked at.
- Refresh, Advanced… and Skip menus were not clicked in this check.

## Other disc changes in this revision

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

## AI upscaling: the owner's new rules

Decided by the owner on 20 December 2026 and built on Windows. Linux still
has the old rules and should follow.

1. **No source size limit.** The driver upscaler (Intel VSR, RTX VSR, AMD
   VideoSR on Windows) takes SDR video of any size and scales it straight to
   its size on the display, not a fixed 2x. LiveActionSR takes any source
   below 8K and still doubles it.
2. **Never switch off unasked.** When an upscaler keeps missing deadlines,
   the player shows one question per playback, titled "AI upscaling is too
   slow", with **Keep upscaling** and **Turn upscaling off**. Until the user
   answers, upscaling stays on. "Turn upscaling off" applies to that video.
3. **10-bit video is upscaled too.** The driver path refused 10-bit
   pictures, which most 1080p HEVC files are, and the quality panel showed
   "fallback". It now takes P010 as well as NV12.
4. **The hardware upscaler is a visible choice.** On Windows with an Intel
   graphics adapter, AI & MCP → Preferred AI mode lists **Intel VSR**. The
   setting value is `video/upscaleMethod=intel`; it sends the same scale
   command as Automatic (`0x00720004`, mode 2).
5. The menu entry "Other video (source ≤ 720p)" reads "Other video" on
   Windows. Linux still shows the old text because its limit is unchanged.
6. **Software-decoded video uses Intel VSR too.** With an Intel adapter the
   Direct3D output asks for NV12 instead of I420 for 8-bit 4:2:0 software
   pictures (`SelectOutputFormat`), so the driver upscaler can take them.
   Before, such video fell to LiveActionSR at about 86% 3D load.
7. **Intel VSR is fed from a copy.** `D3D11_NativeScale` copies the decoder
   surface to a texture of its own before the driver upscales it. Measured
   over three runs each: 3D load 21 to 28% against 56 to 64% for 1080p24,
   and the question appeared in 1 of 6 runs against 4 of 6.
8. **10-bit video is named honestly.** For P010 the Intel driver used its
   video processing engine and no compute at all, so the engine name is
   "Intel video scaling", not "Intel VSR". Whether the picture differs from
   plain scaling was not compared.

Where the Windows code is:

- `modules/video_output/win32/direct3d11.cpp`: the upscaling block in the
  render function (the `small` flag, `declined`, the budget block with the
  question) and `AskSlowScale`, which runs `vlc_dialog_wait_question` on its
  own thread so that rendering never waits for the answer.
- `modules/video_output/win32/d3d11_scaler.cpp`: `D3D11_NativeScale` now
  gets the destination size.
- `modules/video_output/win32/dvd_sr.h`: the size test in `run`, and
  `keepGoing()`, which clears the missed-deadline counters.
- `modules/gui/qt/maininterface/mainctx.cpp`: bit 4 of `videoSRMask` is set
  on Windows when a display adapter has vendor 8086.
- `modules/gui/qt/player/qml/redesign/RedesignPlayer.qml`: `intelAvailable`
  and the `scale-intel` menu row.

What Linux has today, in `modules/video_output/libplacebo/display.c`:

- the request is limited to sources up to 1280 pixels with one side up to
  720 (`w <= 1280 && h <= 1280 && (w <= 720 || h <= 720)`);
- it logs "Disabling %s after repeated missed deadlines" and turns the
  engine off without asking.

For the Linux side to do: remove the size limit for AMD VideoSR, NVIDIA
VideoSR and LiveActionSR in the same way, replace the silent switch-off
with the same question and the same wording, check 10-bit sources, and
change the menu text when the limit is gone.

Measured on Windows, Intel Arc 140T, 4K display, test patterns:

- 720p to 4K with Intel VSR: no late pictures.
- 1080p to 4K with Intel VSR: held some 24 fps runs, fell behind in others
  and at 30 fps, and then showed the question.
- 10-bit 1080p HEVC with Intel VSR: active, 5 to 8 late pictures in about
  10 seconds.
- LiveActionSR Balanced and Quality on 1080p: too slow, showed the question.

Not checked on Windows: RTX VSR and AMD VideoSR with the new sizing, sources
above 1080p, and how the picture looks (only the log, the late-picture
counts and the GPU engine load were read). HDR video is still not upscaled
by either engine. Software-decoded 10-bit video is not upscaled either.
The two log lines that said "GPU upscaling disabled after repeated ..." now
say "GPU upscaling keeps missing deadlines" and "keeps skipping frames",
because the upscaler is no longer switched off there.

## MCP server: three new tools

Built and tested on Windows. The player side is in shared code
(`modules/control/cli/cli.c`), so Linux gets the commands too, but **the
Linux build of this code was not run.**

- Remote control command `quality` and tool `vlccraft_quality`: three
  lines, `status:` (the `vlccraft-hdr-status` string of the video output,
  or `none`), `mode:` and `question:` (`pending` or `none`).
- Remote control command `upscale [mode]` and tool `vlccraft_upscale`:
  `off`, `balanced`, `auto`, `quality`, and on Linux `amd` and `nvidia`,
  written straight to `vlccraft-video-scale` (0, 1, 2, 3, 4, 5). Without an
  argument it prints the mode. `keep` and `stop` answer the "AI upscaling
  is too slow" question.
- Tool `vlccraft_disc` with `format` (dvd, bluray, cdda, vcd, dvda) and
  `mode` (menus, direct), limited to the drive in `VLCCRAFT_DISC`. It builds
  the same locations as the Open Disc panel, and `dvd:///dev/sr0` style
  locations for a Linux device. Only the location building is tested; no
  DVD, CD or VCD was played through it.

How the question is answered remotely: the Direct3D output creates the
integer variable `vlccraft-scale-ask` on the video output object. It is 1
while the question is open; a client writes 2 (keep) or 3 (turn off), the
output takes the answer on the next picture, closes the dialog and sets the
variable back to 0. **When Linux adds the question to
`modules/video_output/libplacebo/display.c`, it should create and serve the
same variable**, and then `quality` and `upscale keep|stop` work unchanged.
Until then `question:` is always `none` on Linux.

Known limits: a remote answer is taken when the next picture is shown, so
while playback is paused the dialog stays on screen. The Intel VSR menu
entry appears whenever an Intel display adapter exists; on a computer where
Direct3D runs on another vendor's adapter it selects that vendor's driver
upscaler instead. The mode set by `upscale` lasts for the current playback. The
interface sends its own AI & MCP setting again when playback starts or
stops, and the menu does not show the remote change.

`extras/mcp/README.md` describes the tools; `extras/mcp/test.cjs` covers
the location building, the tool count and the refusals. The MCP server now
has 57 commands and six companion tools.
