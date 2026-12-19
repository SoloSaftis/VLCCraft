# Windows handoff after Linux 1.1.0

This follows the [1.0.1 handoff](windows-handoff-1.0.1.md). Everything
below landed on Linux after the 1.0.1 tag. Fetch master, compare it with
the laptop's working tree before merging, and keep the earlier guidance
for D3D11, Intel, HDR and FIFO handling. Release 1.1.0 ships Linux binaries only.

Items are marked **Port** (Linux-only code that Windows needs its own
version of), **Check** (shared code that should already build on Windows
but has only been run on Linux) or **Linux only** (nothing to do).

## 1. Blu-ray disc keys dialog (new)

**Disc → Disc keys…** lets the user choose a local `KEYDB.cfg` or download
a language edition, and saves the choice in the `bluray-keydb` option.
No keys are shipped with the player.

### Shared code. Check on Windows

- `modules/access/bluray.c` adds the `bluray-keydb` file option and passes
  it to `bd_open_disc` through the new `openDiscPath` helper. An empty
  value keeps the libaacs default search. Confirm the Windows libbluray
  and libaacs builds accept a path with non-ASCII characters and spaces.
- AACS failures now use the dialog title `Blu-ray AACS (KEYDB.cfg)` for
  missing configuration, no matching processing key, no host certificate
  and a revoked certificate. The title is deliberately not translated.
  `Dialogs.qml` compares against that exact string and opens the Disc keys
  dialog with the error text instead of the ordinary notice. It respects
  the error-notification setting. Other Blu-ray errors keep `Blu-ray error`.
- `DialogsProvider::discKeysDialog` in `dialogs_provider.cpp` is plain Qt
  Widgets. It stores downloads under
  `QStandardPaths::AppLocalDataLocation` + `/DiscKeys/<code>/KEYDB.cfg`
  with a `QLockFile`, and refuses a symlinked root. Check the resulting
  folder on Windows, including a profile path with non-ASCII characters.
- The Disc menu gets a `disc-keys` entry in `RedesignPlayer.qml`
  (`discActions`). Check that the Disc menu and this entry are shown on
  Windows and that the entry opens the dialog.

### Port: replace the Python downloader

The dialog runs the embedded script `:/disc/keydb_update.py` with
`python3 -I -c <source> <root> <code>`. Windows usually has no `python3`
on the path, so the button ends at "Python 3 is required to download a
database".

**Recommended: rewrite the download in C++ with Qt Network.** Qt is
already linked and uses the Windows TLS stack, so nothing new ships. The
archive holds one stored or deflated entry, which the bundled zlib can
unpack. Use the same code on Linux afterwards so the dialog no longer
needs Python on either system.

Not recommended: trying `py -3` or `python` only helps users who already
installed Python, and a private Python adds roughly 15 to 30 MB to the
installer for two short scripts.

Whatever replaces it must keep these rules from `keydb_update.py`:

- HTTPS only, host `fvonline-db.bplaced.net`, path
  `/export/keydb_<code>.zip`, one of the 16 listed language codes.
- At most 64 MiB of archive and 256 MiB of data. Exactly one entry named
  `keydb.cfg`, stored or deflated, a regular file, not encrypted.
- The header must carry a creation date. At least 1000 key rows. No NUL
  bytes, no line over 256 KiB.
- Never replace a newer or larger existing file. Write to a temporary file
  in the same folder, flush it, then rename over the target.
- Progress is printed as byte counts, the last line is `installed` or
  `current`. Exit codes: 2 network, 3 validation, 4 file system.
- `os.replace` over an open file fails on Windows. Test an update while
  the player has the database open.

### Port: retrying a disc by edition

When libaacs reports "no processing key" and a database is configured,
Linux runs `libexec/vlc/vlccraft-disc-match.py` (source:
`extras/package/arch/bluray-match.py`). It looks for rows whose title
equals the disc's volume label, proves each candidate by decrypting two
real units from the largest clip with libaacs, and hands exactly one
verified row back so the disc can be reopened. It never edits the user's
database.

This whole path is inside `#ifdef BLURAY_CAN_MOUNT`, which is Linux only,
so on Windows the retry is silently skipped. It depends on:

- `memfd_create` and `/proc/self/fd/<n>` for a private, unnamed result
  file, in both the C code and the script,
- `/usr/bin/python3` through `vlc_spawn`,
- `libaacs.so.0` loaded with `ctypes`,
- `signal.alarm` for the 25 second limit,
- a mounted disc root. Linux mounts the disc read-only for this.

**Recommended: a small native helper in Rust**, built and shipped like
the existing Blu-ray episode helper, installed at the Windows
`VLC_PKG_LIBEXEC_DIR`. Keep it a separate process. It loads libaacs and
must be killable on a timeout without taking the player down.

It needs a drive-letter root, `libaacs.dll`, a result handoff that other
processes cannot read or replace (for example an inherited anonymous
pipe, or a file created with delete-on-close and no sharing), and its own
timeout. Keep the safety rules: an exact disc ID in the database always
wins, no partial title matches, at most 32 candidates, and a candidate
counts only after real decryption succeeds.

### Tests

- `modules/gui/qt/tests/test_keydb_update.py` and
  `extras/package/arch/test_bluray_match.py`: 5 tests each, pass on Linux.
  The second uses Linux-only calls and needs a Windows counterpart.
- `modules/gui/qt/tests/test_linux_disc.mjs` gained the `disc-keys` menu
  entry and the AACS notice routing. It needs Node. It was **not run** on
  the development build because Node was not installed on the build machine.
- By hand: no database, a wrong database, a correct one, download, update
  with nothing newer, cancel mid-download, and a read-only profile folder.

## 2. Changes since the 1.0.1 tag that were not pushed before

These commits are now on master as well.

- **Disc menus keep their original framing** (`bluray.c`, `dvdnav.c`,
  `src/input/resource.c`, `libplacebo/display.c`). **Check.** Crop, aspect,
  zoom and fit are suspended while a menu is visible and return on
  playback. The libplacebo part is exercised on Linux only. Verify the
  D3D11 output does the same, including a settings change during a menu.
- **Backspace no longer requests the disc menu** (`NavigationBox.qml`).
  **Check.** Use the toolbar Disc Menu button or the existing shortcut
  (Shift+M). Backspace keeps its normal Qt meaning, including text
  editing and Back or Cancel.
- **New action `KEY_VIDEO_SCALE_NVIDIA`** (`vlc_actions.h`) for the
  experimental NVIDIA upscaler. **Check** that the Windows hotkey tables
  and preferences still build and list it sensibly.
- **Bundled Java for Blu-ray menus.** **Linux only.** The Arch package
  carries a private OpenJDK 21. Windows still needs a separate 64-bit JVM.
- **Audio readouts** (`audio_device_model.*`, `audio_output_profile.hpp`,
  `pipewire.c`, `spdif.c`). **Port.** The track menu shows source, PCM
  profile and receiver details. The data comes from `pw-dump`, `pactl` and
  `cec-ctl`, all Linux tools. Windows needs a WASAPI source or must hide
  the fields. The Onkyo network status (`onkyo_status.hpp`) is plain
  networking. **Check** it on Windows. See [HDMI setup](hdmi-audio.md).
- **Follow the desktop appearance** (`color_scheme_model.*`,
  `systempalette.cpp`, menu and onboarding files). **Check.** "System"
  should follow the Windows light or dark setting live, in the welcome
  window, menus, submenus and Messages. Explicit Day and Night stay fixed.
- **Persistent Blu-ray playback help and readable error details**
  (`dialogmodel.*`, `dialogs_provider.*`, `messages.cpp`). **Check.**
  Follow steps 4 and 5 in [linux-stability.md](linux-stability.md).
- **Vendor upscaler checks at install time.** **Linux only.**

## 3. Smaller fixes in 1.1.0

- `vlc_playlist_SetPlaybackRepeat` sets `repeat-disc-title` on the player
  (already on master). It now skips that write in the playlist unit test,
  where the player is a stand-in made of uninitialised memory. The shipped
  player is unchanged. `test_src_playlist` crashed without this.
- Test sources: a missing `QElapsedTimer` include, a `unique_ptr` owner for
  the media library in `test_ml_model.cpp`, and eleven add-on tests renamed
  from `HAKONE_` to `VLCCRAFT_` guard names. **Check** these compile with
  MSVC or the MinGW toolchain used for Windows.
- The Arch package now installs the application icon and names it in the
  menu entry. **Linux only.** The Windows executable already carries its
  icon.

## 4. Test status on Linux

These numbers are from the local development build that 1.1.0 is based
on (build 21), not from the release build. Of 427 Meson tests, 404 passed, 18 failed and 9 were skipped. None of the
failing tests exercise the disc keys code. Do not treat this as a clean
baseline:

- About ten add-on tests fail because this configuration is built with
  `-Daddon-runtime=disabled`, so the bundled add-ons they load are absent.
- `test_src_player_next_prev` timed out under load and passed three times
  out of three on its own.
- Not investigated: `test_qt_addon_native_metadata_owner`,
  `test_qt_github_releases`, `test_qt_thumbnail_cache`,
  `test_src_config_migrate`, `test_src_misc_instance_forward`,
  `test_libvlc_media`, `test_modules_video_output_opengl_es2_backdrop`,
  `addon_validate_examples`.

Run the same suite on Windows and compare by test name, not by count.

## 5. Linux build notes worth knowing

- These notes are about local development builds. Configure with the dependency folder on `pkg_config_path`. Without it
  Meson silently drops every Wayland plugin and the build still succeeds.
  Expect "Verified 425 plugins" from `extras/package/vlccraft-linux.sh`.
- That script needs `AMF_INCLUDE` when the AMF headers are not in
  `/usr/include`.
- The add-on worker, the Blu-ray episode helper, the MCP server and the
  three reference add-ons are not produced by the development
  configuration. The 1.1.0 release build compiles all of them from source.
