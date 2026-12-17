# Linux handoff for VLCCraft 2026.12.17.9

Use the tag `vlccraft-2026.12.17.9` as the Windows reference. Fetch origin, inspect the Linux working tree and compare both histories before updating. Fast-forward when possible and preserve local changes. The [previous handoff](linux-handoff-2026.12.17.8.md) covers audio negotiation, monitoring and earlier UHD disc results.

## Shared changes to check first

- Build the Qt resources from source. In `modules/gui/qt/player/qml/NavigationBox.qml`, Back and Backspace call `Player.sectionMenu()` when disc navigation owns the keys. This requests the disc menu. Authored sequences can ignore it and it does not track submenu history. Test arrows, centered OK, Return, Backspace, text entry and opening the menu during an episode.
- The Windows Disc menu in `RedesignPlayer.qml` is gated by platform. Check that Linux menus retain their order and keyboard navigation. If adding Linux tray support, use the desktop optical drive service with user permissions. Resolve the current device again before each action. Stop playback on that drive and wait for release, handle an empty tray or removal and report unsupported close operations. Avoid forced unmounts and automatic tray movement on quit.
- The MCP launcher in `extras/mcp/player.cjs` no longer asks Windows to hide the child window. Rebuild with Node 22+ and run the tests in the previous handoff. Compare normal and MCP launches on Wayland and X11. Verify one visible player surface and clean shutdown of the managed player and any disc helpers.

## Presentation and measurements

Windows now leaves the Qt compositor on automatic selection. DirectComposition kept controls and video in one window on the test machine. The D3D11 output reuses larger buffers during a shrink, then trims them on a frame after two seconds. Unsupported source sizing falls back to resizing. Keep these APIs in the Windows backend.

On Linux, trace surface creation, resize events and presentation timing before changing the renderer. Use the same local HDR clip for each run. Exercise 12 actual maximize and restore button presses, continuous resizing, fullscreen toggles, minimize and resume across monitors. Check for stale outlines, duplicate frames, missing controls and HDR changes. Record startup, transitions and steady playback separately. Compare CPU time, GPU load, memory, displayed, late and lost frames and lost audio buffers. Check that allocations settle after resizing.

On Windows the local clip went from nine late frames to one across two comparable 12-action runs, with zero lost frames in both. CPU time increased in that sample. Earlier disc tests with the single window recorded one late and zero lost frames during 240 resize steps, then ten late and one lost during rapid window state changes. Those disc measurements predate buffer reuse. D3D11VA and HDR10 were active. TrueHD 7.1 decoded to stereo.

## Optical drive limits

A later physical disc test was stopped after unusual repeated drive noise. The noise stopped after player and helper exit. The cause is unresolved. Avoid repeated media scans or retries if a drive behaves abnormally. Use local files for renderer stress tests. When hardware testing is appropriate, verify release on exit before operating the tray. Windows accepted eject and the user confirmed opening and closing. Close was requested directly through Windows after the empty drive disappeared from the menu. The menu now remembers the last ejected letter. Its fallback was checked with simulated drive lists. Full disc playback after the last renderer change and Linux parity remain unverified.
