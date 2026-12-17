# Linux handoff for VLCCraft 2026.12.17.7

Start from the tag `vlccraft-2026.12.17.7` or a descendant on master. Fetch first, inspect local changes and use a fast-forward only if the Linux checkout permits it. Keep [the unified-player handoff](linux-handoff-2026.12.17.5.md) and [disc setup guide](bluray-playback.md) for the original decoder, Java, metadata, navigation and visualizer work.

## Reproduce the Windows findings on Linux

1. Run the native Qt interface with hardware decoding and enable statistics. Keep the Linux graphics backend. Windows Direct3D changes, the win7 compositor default and the numeric Windows history file are platform specific. Preserve a single music/video launcher.
2. Play a silent 24 fps HDR clip windowed and fullscreen. Alternate a clip, stereo music and a clip, then test repeated playback and a queue ending in vlc://quit. The old renderer could wait an 80 ms redisplay interval after showing the forced preview. The shared scheduler now uses the earlier media deadline and skips redundant preview draws. Quit is deferred until the command item reaches demux. Check presentation times, EOF, rapid seek, pause, shutdown and controls under both Wayland and X11.
3. Test a BD-J disc through the first menu and leave the menu open for at least a minute. The Windows UI became unresponsive even while player status calls worked. Two traces pointed to queued statistics notifications. In src/input/input.c a title-aware demuxer forced updates for every block. Only real title and chapter changes now bypass the normal report interval. Keep the title-end checks on each block. A Qt render-loop override alone failed to fix this.
4. In modules/access/bluray.c Java draw and flush now share the plane lifetime lock with close. Test dirty rectangles, plane reinitialization, rejected overlays, return to menu, pause and direct episode selection. Menu drain can reset the clock after the configured disc cache plus a margin. Check for clipped transitions, timed-out drains, lost frames, A/V drift and audio passthrough fallback. The Windows menu tests used a locally configured Java runtime and compatible drive. Supply your own environment on Linux.
5. Open **AI & MCP** from the top row. Check statistics, setup, keyboard focus, small windows, the seek bar, subtitle positioning, navigation arrows and transparent controls while playing. Windows uses the incrementally updated Qt resources. Build Qt from source on Linux. Do not apply the Windows binary timer workaround.
6. Follow [MCP setup](../extras/mcp/README.md). Package the optional bundle beside the Linux executable and set VLCCRAFT_EXE to that binary. Check the private RC pipe with paths containing spaces and non-ASCII text, playback errors, multiple clients, EOF, Java output, and closing from the player. The adapter never needs a TCP port. The Windows history reader needs a separate privacy-preserving Linux implementation before sessions and watch can cover other Linux processes. Keep the same size cap and opt-out. Do not upload media names or URLs.

## Repeatable checks

```sh
cargo test --locked --manifest-path modules/access/bluray-episodes/Cargo.toml
python3 -m unittest discover -s extras/package/release/tests -p test_linux_runtime.py
(cd extras/mcp && npm ci --ignore-scripts && npm test && npm run build)
```

Run the real MCP integration using the environment variables documented in the MCP guide. Check a local multi-track film with audio and an episode with TrueHD separately from the authored menu. Confirm the chosen audio device, decoder, negotiated display space, late pictures, actual drops and clean process exit. Windows testing covers one physical disc and short clips. Linux playback and Linux GUI integration still need native verification.
