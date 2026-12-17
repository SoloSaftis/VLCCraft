# Linux handoff for VLCCraft 2026.12.17.8

Fetch origin and inspect local changes before updating. Use a fast-forward from master when possible. Preserve any diverging Linux commits. The release tag is `vlccraft-2026.12.17.8`. Start with the [previous handoff](linux-handoff-2026.12.17.7.md) for the shared renderer, menu freezes, disc shutdown, Java setup and Linux test matrix.

## Audio and Blu-ray

The Windows changes are in `modules/audio_output/mmdevice.{c,h}` and `wasapi.c`. The default now permits HD formats. Explicit disabled and AC3/DTS-only choices remain available. WASAPI checks the exact encoded format on the selected endpoint before opening the exclusive stream. Preserve the source rate before changing the internal transport clock. A 48 kHz TrueHD track previously reported 768 kHz in the content field. The [Windows IEC 61937 format description](https://learn.microsoft.com/en-us/windows/win32/coreaudio/representing-formats-for-iec-61937-transmissions) distinguishes the payload from the carrier.

On Linux, inspect the negotiated formats on the active audio backend and sink. Respect user policy. Test the menu and episode independently because the menu used DTS 5.1 and the episode used TrueHD 7.1. Check a stereo sink, a receiver that supports TrueHD, exclusive access failure and switching outputs mid-session. Verify decoded channel layout, audible continuity, A/V sync and receiver indication. A selected TrueHD track alone cannot confirm passthrough. Keep Windows-specific constants out of the Linux audio path.

Two Windows UHD disc runs completed with D3D11VA and HDR10 observed in the logged run. All three available endpoints rejected TrueHD. Playback decoded eight channels and mixed to stereo. Four 10-second episode windows displayed 957 frames in total with zero new late pictures, drops or lost audio buffers. Each run had two late pictures before episode playback. Both sessions closed cleanly. Receiver passthrough, full-length playback and Linux behavior remain unverified.

## Shared Qt and MCP checks

- Build Qt from source. The AI & MCP tab in `RedesignPlayer.qml` now uses the native menu bar custom actions. Test View → AI & MCP → Help in both directions, hover switching, Escape, statistics toggling, setup and Interface profile actions. The menu shows a snapshot on opening. The statistics overlay provides live updates.
- Rebuild the [MCP server](../extras/mcp/README.md) with Node 22 or newer. Run `npm ci --ignore-scripts`, `npm test` and `npm run build` in `extras/mcp`. Repeat the tests with MCP_BUILD pointing at the bundled server and the documented executable, media root and test clip variables.
- Quit and logout wait up to 20 seconds for the dedicated child to exit. Check immediate client disconnect, abnormal exit and a second unrelated player. On Windows the history reader marks a missing process as interrupted and retains its last state. Permission errors and stale timestamps alone do not prove exit. PID reuse remains a limitation.
- Linux can poll the managed player with stats. Cross-process sessions and watch still require a Linux history implementation. Preserve the existing privacy limits and opt-out. Test paused playback and still menus separately from stalled playback.
