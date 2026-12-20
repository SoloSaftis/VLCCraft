# Hand-off to Linux: Open Disc panel, AI upscaling rules, MCP server

Written 20 December 2026 from the Windows side, last updated at revision
`3514ee8ac60` (merged into `master`). Delete this file when the Linux side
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
above 1080p, how the picture looks (only the log and the late-picture counts
were read), and the Intel VSR menu row on screen. HDR video is still not
upscaled by either engine. When the user chooses to keep a slow upscaler,
the log still prints "GPU upscaling disabled after repeated missed
deadlines" each time the counters trip; that line is then wrong.

## Notes for the MCP server

`extras/mcp/server.cjs` was not changed. It offers the remote-control
commands, the `key` tool with the 114 action names in `actions.json`, and
companion tools such as `bluray`, `sessions`, `watch` and `logout`. The work
above shows four things a client cannot do yet. None of them is built; they
are proposals for whoever takes the MCP server next.

1. **AI upscaling cannot be controlled or read.** The interface sends the
   scale commands as raw hotkey values (`0x00720000` off, `0x00720001`
   Balanced, `0x00720004` driver upscaler, `0x00720005` Quality, and on
   Linux `0x00720006` AMD and `0x00720007` NVIDIA). They have no action
   names, so the `key` tool cannot send them. Proposed: an `upscale` tool
   with `mode` of off, auto, balanced or quality (plus the vendor modes where
   they exist) that sets `vlccraft-video-scale`, and returns the current
   engine and state.
2. **The quality status is not exposed.** The video output publishes
   `vlccraft-hdr-status` ("surface|source → shown|upscaled size|engine|state",
   with state active, starting, fallback or standard). Proposed: a read-only
   `quality` tool that returns it, so a client can tell "fallback" from
   "active" without reading the screen.
3. **The slow-upscaler question is invisible to a client.** A client that
   starts playback cannot see or answer it. Proposed: report a pending
   question in `status` or `quality`, and let the `upscale` tool answer it
   (keep or off). How the question behaves in a player without an interface
   was not tested.
4. **Only Blu-ray discs can be opened.** The `bluray` tool builds a
   `bluray://` location from `VLCCRAFT_DISC`. The Open Disc panel also plays
   DVD, Audio CD, VCD and DVD-Audio. Proposed: a `disc` tool with `format`
   and `mode` (menus or skip), using the same locations as the panel
   (`dvd://`, `dvdsimple://`, `cdda://`, `vcd://`, `dvda://`), still limited
   to the one drive the host allowed.

If any of these is added, update the command count in
`extras/mcp/README.md` and the tests in `extras/mcp/test.cjs`.
