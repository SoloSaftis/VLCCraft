# Hand-off to Windows: shared changes from the Linux 1.1.0 work

Written 20 December 2026 from the Linux side. Delete this file when Windows
has built and checked it.

Shared code changed on Linux (build these on Windows):

| File | Change | Windows effect |
|---|---|---|
| `modules/control/cli/player.c` | `ParseFloat` and `seek` parse with `vlc_strtof_c` / `vlc_strtod_c` | `vzoom 0.5` and decimal seeks now work with comma locales on Windows too |
| `modules/gui/qt/player/player_controller.cpp` | menu flags (`isMenu`, `isInteractive`, `hasMenu`) cleared when a new item starts | the disc navigation pad no longer stays over a file opened after a disc menu; check once with a menu disc |
| `modules/gui/qt/maininterface/compositor.cpp` | guarded deferred blur handler | inside `#ifndef _WIN32`, no effect |
| `modules/gui/qt/dialogs/dialogs_provider.cpp`, `RedesignPlayer.qml` | Open Disc panel on Linux with `/dev/srN` drives; `playDisc` takes a drive letter or a Linux drive token | Windows path unchanged (`dvd:///E:/`); look at the panel once |
| `RedesignPlayer.qml` | "Other video" without "(source ≤ 720p)" on every system | text only |
| Version macros | `HAKONE_VERSION*` renamed `VLCCRAFT_VERSION*` (configure, meson, NSIS, MSI, rc files) | rebuild from a clean directory; check the MSI and NSIS version fields |
| Visible names | user agents, add-on store files (`vlccraft-authority.*`, socket names), web links now point to the GitHub repository | the add-on store creates new state files; old `hakone-*` ones are ignored |

Kept on purpose, as before: add-on ids `org.hakone.*`, `x-hakone-*` keys,
the WebAssembly import module `hakone`, the registry `api.hakone.org`, and
the credit lines.

Linux-only, for reference: `libplacebo/display.c` now has the slow-upscaling
question of `AskSlowScale` (same texts, `vlccraft-scale-ask` values), no
source size limit for LiveActionSR (below 8K, within the 16384-pixel render
target), 10-bit sources for LiveActionSR, and automatic mode drops from
Quality to Balanced once before asking. AMD and NVIDIA keep their bridges'
1280×720 limit and ask with two buttons.

Seen on Linux, not changed: `extras/package/release/tests/test_msi.py`
(`test_build_compiles_every_fragment_and_records_the_msi`) expects 7
`candle.exe` calls, while `build-msi.py` now makes 8 since "Build the
Windows MSI with every folder of the package". Update the test or the
script on Windows, where the MSI can be checked.

Added later on 20 December 2026, shared code:

| File | Change | Windows effect |
|---|---|---|
| `modules/codec/avcodec/video.c` | When the video output refuses a hardware decoder after `avcodec_get_hw_frames_parameters()` ran on a frame-threaded context, the decoder asks the core to reload it and continues in software (`VLCDEC_RELOAD`, variable `avcodec-va-refused`). FFmpeg 9 otherwise aborts (`pthread_frame.c`, `hwaccel_threadsafe` assertion) when the software fallback reaches that thread again. Seen on Linux with no usable window; 1.0.1 has the same abort. | The same path exists for D3D11VA/DXVA2 when the output refuses the decoder: check one playback with hardware decoding and one with the output forced to something that cannot take D3D11 surfaces |
