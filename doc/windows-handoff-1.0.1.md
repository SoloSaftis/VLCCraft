# Windows handoff after Linux 1.0.1

Start with the [Linux 1.0.1 tag](https://github.com/SoloSaftis/VLCCraft/releases/tag/1.0.1).
Fetch the tag and master, check the laptop's working tree and compare its
commits before merging. Keep the [previous Windows guidance](windows-handoff-2026.12.17.12.md)
for D3D11, Intel, HDR and FIFO handling. This release ships Linux binaries only.

## Rebuild together

- Rebuild the core and Qt plugin together. The controller now calls the
  exported vlc_player_TryLock for optional Cast time and source-size
  samples. Verify the Windows export and import library. A busy poll should
  recover on the next tick without moving the seek thumb during a drag.
- Rebuild the Rust episode helper from the checked-in lockfile and include
  the executable in the installer. Check both menu and direct opens,
  ambiguous durations, and first and last episode labels.
- Check that Meson, configure.ac and the installer agree on 1.0.1 for
  this revision. Keep the LibVLC ABI version separate. Retain the Windows
  MSIX and regular installer checks before publishing Windows artifacts.

## Verify on the laptop

1. Run the Qt lyric timeline, slider, folder model and dialog tests.
   Test absent lyrics, malformed timestamps, backward seeks and replacing
   a file with a directory under the same name. Check decimal point and
   comma entry for speed, subtitle and audio delays.
2. Run the QML suite at 100%, 125%, 150% and 200%. Check icon clarity,
   keyboard direction in mirrored layouts, fullscreen transitions and
   a return to windowed playback while paused. Run the GPU blur test on
   D3D11. The Wayland and KWindowSystem fixes are Linux specific.
3. Exercise Cast audio startup, packet limits, repeat, A–B, seeking and
   returning to the PC. Check the selected episode survives the switch.
   Confirm real-device playback independently of the Linux loopback results.
4. Recheck the existing Windows HDR and HDMI path with actual hardware.
   The Onkyo HDMI-CEC test remains open.

See [Linux stability results](linux-stability.md#follow-up-041--18-december-2026)
for the test scope and performance measurements. Keep crash logs local
and record the tested Windows revision, GPU driver and display scale.
