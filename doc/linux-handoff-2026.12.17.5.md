# Linux handoff for the Windows 2026.12.17.5 changes

Use `master` at commit `65151043055` or later. The `vlccraft-2026.12.17.5` tag predates the unified Windows default. Fetch first, inspect local edits, then fast-forward only when safe. No Windows DLL, signing certificate, Java runtime or proprietary disc access provider belongs in the Linux build.

## Shared work

- `9405c797459` adds optional per-disc episode metadata and navigation. Follow [the Blu-ray playback guide](bluray-playback.md) for helper locations, disc fixtures, privacy controls, rate limits and Java shutdown. Test Arrow and Enter from first play and again after returning from an episode.
- `34963f6648d` fixes edge controls and guards the delayed cover resize timer against a destroyed player. Build Qt from source. The Windows incremental release disables that one timer callback instead. Test a music track, switch to a movie, then close during track reset. Also exercise a playlist ending in `vlc://quit`.
- `bf112d2c891` separates the [Linux launcher](../extras/package/release/linux/) from [Windows playback](../extras/package/release/windows/). Keep the native Linux Qt backend. The ten effects still share `modules/gui/qt/shaders/MusicScene.frag`. Test all ten with stereo PCM, then cover art, pause, minimize and resume. The low-cost software fallback has different visuals.
- `65151043055` unifies Windows playback. Keep a single VLCCraft launcher on Linux for music, movies and Blu-ray. Use Linux graphics backends and leave the Windows `win7` compositor flag out of Linux launch commands.

## Checks on Linux

Run these from the source root. Use the existing configured Qt test target for the redesigned player tests.

```sh
cargo test --locked --manifest-path modules/access/bluray-episodes/Cargo.toml
python3 -m unittest discover -s extras/package/release/tests -p test_linux_runtime.py
```

In one player session, queue an HDR movie, stereo music and another movie. Confirm that the visualizer starts when the audio-only track begins, stops on video, and leaves hardware decoding, HDR and audio working on the second movie. Repeat with a Blu-ray menu and verify Arrow and Enter still navigate. Record any dropped frames at each transition separately from steady playback.

Test Wayland and X11 separately. Verify GPU decode through the Linux driver, HDR output through the compositor and display, audio track selection and actual receiver output separately. Compare startup, steady playback, seeking and fullscreen changes. Record late presentations separately from discarded pictures. Confirm windowed and maximized playback both enter fullscreen by double-clicking the video. Exiting should restore the previous state.

## Windows comparison

With both displays active, the native profile used Intel D3D11VA, P010, a 10-bit PQ display and WASAPI. Short Encanto and Joker runs reported zero late drops and zero decoder drops. Respectively four and one frames were presented late. The stricter log check requires a fresh metadata submission after the last surface update. The logs showed the original submission and repeated PQ configuration, so that check remains open. Fullscreen transitions can still drop frames. No disc retest was performed for this incremental release.

The separate Windows music shortcut was removed. A short single-process Windows run switched from Encanto to stereo music with the GPU interface active. It logged five late presentations, zero drops and a clean exit. The reverse transition and disc playback still need testing. DirectComposition dropped more frames during transitions and could not report the containing display. If a Windows-only alternative becomes necessary, benchmark a native WinUI or Win32 playback surface against the same clips and transitions before replacing any shared Qt code. Keep the native video output, audio analysis and disc logic independent of that experiment.
