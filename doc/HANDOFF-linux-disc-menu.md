# Hand-off to Linux: opened disc and disc menu on Windows

Written 20 December 2026 from the Windows side, at revision `d9a1592d584`
(branch `windows-1.1.0`, merged into `master`). Delete this file when the
Linux side has handled it.

## What changed

1. **libaacs is now part of the Windows package.** `contrib/src/aacs` builds
   libaacs 0.11.1 as `libaacs.dll` with libgcrypt linked in, and
   `extras/package/win32/package.mak` installs it beside `vlccraft.exe`. No
   keys are included. Linux is unchanged: it still uses the system libaacs.
2. **libaacs patch, Windows only in effect.**
   `contrib/src/aacs/0001-mmc-stop-on-Windows-too-when-AACS-is-not-active.patch`
   removes an `#ifndef _WIN32` in `mmc_open()`. Stock libaacs on Windows went
   on to a bus encryption handshake on a drive that reports no active AACS
   for the disc (a UHD drive with a UHD disc) and failed the whole disc.
   With the patch Windows stops there, which is what Linux always did.
3. **Edition matcher on Windows** (`modules/access/bluray.c`, the `_WIN32`
   branch of `retryDiscEdition`):
   - a disc in a drive has no `udf_volume_id`; the volume name now comes from
     `GetVolumeInformationW`;
   - the helper's exit code cannot be read once its pipe has closed, so a
     missing exit code no longer drops the row. The row still counts only if
     it opens the disc.
4. **Shared code that Linux also compiles:** `reopenDiscEdition` has one new
   debug line, `Edition row did not open the disc (AACS error %d)`. Nothing
   else in the Linux path changed. **The Linux build of this revision was not
   run.** Please build it and run the disc tests.

## How an opened disc looks on Windows now

Checked with one UHD Blu-ray (series disc, BD-J menu) in a Pioneer
BDR-S12JX, Windows 11, Intel Arc GPU, Direct3D 11 output, HDR display.
The owner is happy with this look and wants Linux to match it.

- The window title is the disc title from the key database row, for
  example `<Title> Season 1 Disc 3 - VLCCraft Media Player`.
- The disc's own top menu opens first. The menu graphics are drawn over the
  running background video, anchored to the top left of the picture. On
  this disc the menu plane is 1920x1080 and the video is 3840x2160.
- The quality badge in the top right corner shows `2160p · HDR10`.
- The control bar has, left to right in the centre: Disc Menu, Previous
  Chapter, Backward 10s, Previous, Pause, Next, Forward 10s, Next Chapter.
  On the right: Mute, Volume, Cast to a Device, Show the other episodes of
  this series, Play queue, Fullscreen.
- The menu bar has a **Disc** entry with **Disc keys…**.
- Log lines from the menu on Windows, for comparison with Linux:
  - `libbluray debug: Verified local Blu-ray edition and reopened disc`
  - `libbluray debug: BD-J graphics plane 1: 1920x1080`
  - `libbluray debug: Blu-ray framing: original (title 86, Java plane 1, menu 1)`
  - `libbluray warning: the video output did not take the menu graphics`
  - `libbluray debug: menu graphics plane 1 sent to the video output`
  - `libbluray debug: Blu-ray framing: user (title 86, Java plane 0, menu 1)`
- Without the menu (`--no-bluray-menu`) the main title starts directly with
  HEVC video and TrueHD audio, hardware decoding through D3D11VA, and no
  late pictures in a 12 second run.

## For the Linux side to do

- Build this revision and open the same kind of disc (UHD, BD-J menu,
  database row from another pressing).
- Compare the menu placement and size, the title, the badge and the
  control bar with the list above, and change Linux where it differs.
- Say whether `the video output did not take the menu graphics` also
  appears on Linux, and whether the menu plane is scaled to the video there.

## Not checked on Windows

- Selecting entries in the disc menu with mouse and keyboard.
- Other discs, DVDs, BD+ discs and other drives, including a drive that
  supports bus encryption for the loaded disc.
- The Disc keys dialog was open on top of the playing disc in one run; it
  is not known whether the player or the user opened it.
