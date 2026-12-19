# Hand-off to Linux: the Open Disc panel

Written 20 December 2026 from the Windows side, at revision `d9a1592d584`
(merged into `master`). Delete this file when the Linux side has handled it.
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
