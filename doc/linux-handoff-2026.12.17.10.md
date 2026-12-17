# Linux handoff for VLCCraft 2026.12.17.10

Use the tag `vlccraft-2026.12.17.10` as the Windows reference. Fetch origin and tags, inspect the local working tree and compare both histories before updating. Fast-forward only when safe. Preserve local commits. The [previous handoff](linux-handoff-2026.12.17.9.md) covers window composition, drive controls and shutdown. The [disc guide](bluray-playback.md) covers UDF mounting, menu navigation and episode selection.

## Changes to test first

- Compare `bluray:///dev/sr0` with `bluray:///dev/sr0?play=main` on the same disc. The shortcut bypasses the authored menus for one open. Check the following normal open still has menus. Also test the two modes through MCP with VLCCRAFT_DISC set to the authorized device. Check the selected playlist, language and duration. Test slideshow transitions, sparse menus, episode selection, navigation and shutdown.
- The incremental Windows package uses updated Qt resources with the existing native Qt plugin. Build the complete Qt sources on Linux. Check the original Linux Open Disc dialog, the Ctrl+D shortcut, keyboard focus and any changes to shared main interface behavior. The Windows-only dialog signal has a compatibility path for older plugins.
- Run the tests below from the repository root with Node 22 or newer, a configured Qt build and Vulkan development files.

~~~sh
(cd extras/mcp && npm ci --ignore-scripts && npm test && npm run build)
cc -Imodules/video_output/libplacebo extras/dvd-sr/test_placebo.c -lplacebo -o test-liveaction
./test-liveaction
~~~

## Priorities

1. Read extras/dvd-sr/README.md, doc/bluray-playback.md and extras/mcp/README.md. Build the native Qt player with Vulkan and libplacebo. Verify the actual adapter and hardware decode path. Run the standalone shader test described in the README, Qt player chrome tests and MCP tests.
2. Linux currently implements Balanced via modules/video_output/libplacebo/liveaction.h and display.c. Add Quality using the original 32-channel weights in modules/video_output/liveaction_quality.h. Keep the seven convolutions and output range. Profile Vulkan compute on Radeon, avoid host copies and unbounded queues, preserve explicit shaders and HDR bypass. Keep Intel D3D11/OpenCL code Windows-only. Check vendor and extension support before accelerated paths. Preserve user switches and distinguish requested versus active mode.
3. Match the Windows upper-right badge in libplacebo. Publish five pipe-separated fields in vlccraft-hdr-status. They are HDR description, source → fitted area, intermediate size, actual engine and state. For instance, |1280×720 → 3840×2160|2560×1440|LiveActionSR Quality|active becomes |1280×720 → 3840×2160|||fallback on missed deadlines. Update on resize and engine changes. Also handle starting and standard. Linux currently sends a short legacy fallback string. Use the shared Qt regression tests. The 720p cap applies to source eligibility. The final video area follows the viewport and aspect ratio. Never report a 4K model output from a 1440p intermediate.
4. Test an actual DVD menu and feature separately, Blu-ray menus, back navigation, hardware decoding, audio, HDR, clean shutdown and drive release. Check seek, maximize, restore, fullscreen, resizing and monitor changes. Verify the correct screen and a single window. Preserve protection against network credential prompts at launch.
5. Compare off, Balanced and Quality at the same dimensions. Capture the renderer log alongside MCP counters once per second. Require advancing playback, no late or dropped pictures, no audio loss, and no fallback before calling Quality real time. Report transitions separately and repeat at least two minutes of fixed playback. Record actual active time for each engine. Do not disable the guard to improve results.

## Reproduction

- Inception PAL DVD, title 1/15 after Play, 720×576 at 25 fps with single-rate hardware deinterlacing and audio. The reference Windows video area was 3779×2126 on a 3840×2160 screen.
- Sintel, 1280×720 at 24 fps over HTTPS, https://download.blender.org/durian/trailer/sintel_trailer-720p.mp4
- Big Buck Bunny, fixed 1280×720 at 60 fps over HLS, https://test-streams.mux.dev/x36xhzz/url_0/193039199_mp4_h264_aac_hd_7.m3u8

Windows Intel Arc 140T used the optional Intel XMX OpenCL path with D3D11 sharing. The standalone comparison against the original shader took 9.84–9.97 ms per DVD frame and 22.11–22.52 ms per 720p frame. Peak normalized luma error was below 0.00091. At 60 fps the entire playback pipeline has only 16.67 ms. At 24 fps investigate presentation waits, GPU contention, decode timing and interop with per-stage measurements before attributing misses to a single cause. Windows timings do not predict AMD performance.

## Windows measurements

These are whole-session totals including startup, menus and any standard playback after fallback. The first DVD run preceded the badge-only revision. A second DVD run changed video area despite the intended fixed size. The final DVD run played at 3840×2160 for a 93-second session including menus. Each stream test ran for about 34 seconds. The 24 fps stream tripped the deadline guard and the 60 fps stream tripped the skipped-frame guard. All figures are player telemetry, not a measurement of physical scanout.

| Run | fps | Displayed | Late | Dropped | Audio lost | Fallback |
|---|---:|---:|---:|---:|---:|---|
| DVD with resizing | 25 | 5111 | 13 | 2 | 0 | false |
| DVD viewport changes | 25 | 3509 | 17 | 1 | 0 | true |
| DVD fullscreen requested | 25 | 2178 | 2 | 0 | 0 | false |
| Sintel 720p HTTPS | 24 | 776 | 29 | 2 | 0 | true |
| Big Buck Bunny 720p HLS | 60 | 1922 | 5 | 8 | 0 | true |
