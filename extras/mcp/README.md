# VLCCraft AI & MCP

VLCCraft ships an optional local MCP server. An AI client starts it over standard input and output. Playback commands open a dedicated VLCCraft window on demand. Monitoring can read other recent Windows and Linux playback sessions without taking control of them. No API key, TCP listener, background service installation or browser login is needed.

## Connect

Use Node.js 22 or newer. For the portable Windows release extract the ZIP first. Add the following entry in the MCP client's server configuration, replacing the examples with absolute paths on your machine. Use a trusted client and keep confirmations enabled for actions that modify playback or write files.

```json
{
  "mcpServers": {
    "vlccraft": {
      "command": "node",
      "args": ["C:/Apps/VLCCraft/mcp/server.cjs"],
      "env": {
        "VLCCRAFT_MEDIA_ROOTS": "C:/Video;D:/Music",
        "VLCCRAFT_DISC": "E:"
      }
    }
  }
}
```

The bundled script finds vlccraft.exe one folder above it. For MSIX, use the installed package path if accessible to the client or use the portable copy. A source checkout needs `npm ci --ignore-scripts` in extras/mcp and an absolute `VLCCRAFT_EXE` pointing to a build with the updated rc plugin. Separate local roots with semicolons on Windows or colons on Linux. A Linux optical device can be set to /dev/sr0.

Try asking the client to check `vlccraft_connection`, open a movie by absolute path, list its audio tracks and select the matching track. For discs, `vlccraft_disc` plays a DVD, Blu-ray, Audio CD, Video CD or DVD-Audio from the permitted drive; `{"mode":"direct"}` skips the menus of a DVD or Blu-ray. `vlccraft_bluray` opens menus by default. Pass `{"mode":"movie"}` to play the main title selected by libbluray without menus for this item. Use menus for episode selection or alternate cuts. For navigation use `vlccraft_titles`, `vlccraft_title` with a zero-based value, and `vlccraft_chapters`. Use `vlccraft_key` for disc-menu, nav-up, nav-down, nav-left, nav-right and nav-activate. Available disc information depends on the authored media and local runtime.

## Picture quality and AI upscaling

`vlccraft_quality` returns three lines. `status` is `surface|source size → shown size|upscaled size|engine|state`, where state is `active`, `starting`, `fallback` or `standard` and the middle fields are empty when nothing is upscaled; it is `none` when no video is shown. `mode` is the upscaling mode. `question` is `pending` while the player asks whether to keep an upscaler that is too slow, and `pending, lighter step offered` when that question also has the "Use lighter upscaling" button.

`vlccraft_upscale` sets the mode: `off`, `auto` (the graphics driver upscaler, such as Intel VSR), `balanced` or `quality` (LiveActionSR); `amd` and `nvidia` exist on Linux only. Without a mode it reads the current one. `keep`, `lighter` and `stop` answer the pending question, which also closes it on screen when the next picture is shown. `stop` turns upscaling off for that video. `lighter` lowers the driver upscaler's target to 1.25 times the source, or changes LiveActionSR Quality to Balanced, for that video; it is refused when the question does not offer it. With the player window open, a mode set here is the window's own setting: the answer is `requested: <mode>`, the AI & MCP menu shows it and it is saved for later playback. A player without the window answers `mode: <mode>` and keeps it until it exits. The question exists on Windows.

## Scope

* The client discovers 57 named RC commands and six companion tools. Help, fullscreen and key each consolidate equivalent aliases. The key tool accepts the 114 action names in actions.json. The administrative intf command is intentionally unavailable because it can load new interfaces and open listeners. No shell, raw command strings or arbitrary URLs are accepted.
* Local file tools require a permitted folder. Select trustworthy local media directories. This filter is not a sandbox for codecs, authored disc code, network references embedded in files, GUI actions or changes to files during playback. Leave the drive unset to disable disc launch. For snapshots, recording and writing bookmarks the host must set VLCCRAFT_ALLOW_WRITES=1. These gates apply to MCP tools. GUI users still control the dedicated window.
* Playback requests are serialized. Accepted means the player accepted the command. Query status or stats to verify the result. Media titles and metadata are untrusted data. The client can see paths and titles for the controlled player and may send results to its AI provider. Disconnect with vlccraft_logout or close the controlled window. A later playback request can launch a new player. Disable the server in the client to revoke access.

## Troubleshooting

On Linux point the MCP client at the absolute path to the bundled `server.cjs` and set `VLCCRAFT_EXE` to the absolute location of the installed launcher. Run as the same user as the desktop session. Forward `XDG_RUNTIME_DIR`, `WAYLAND_DISPLAY` or `DISPLAY`, and any required X11 or session bus variables if the host filters them. The runtime directory must be private to the user (mode 0700).

Open **AI & MCP** in the top row for live frame counters, statistics and setup. Ask for `vlccraft_sessions` to get up to 128 recent sessions or `vlccraft_watch` to compare counters over 1–15 seconds. These tools cover standalone players from this build under the same user profile. MSIX isolation can limit visibility. The ring holds numbers only and excludes media paths, titles, credentials and content.

* A PID that disappeared before its final update yields `interrupted`, `closed: true` and `lastState`. Interruptions include forced exits. A reused or inaccessible PID may leave an open row. Quit allows up to 20 seconds for the dedicated player to exit.
* `possibleStall` indicates no statistics updates during the watch and a playing row at least five seconds old. Still menus, buffering and disabled statistics can mimic a hang. `displayedFps` uses the elapsed time between statistics snapshots. Desktop compositor drops are outside the player.
* On Linux, `decoderSurface` identifies the video context delivered to output. System memory can follow a hardware download. `renderer` gives the display module. The HDR source, rendered surface, scaling mode and dimensions come from the active libplacebo display. Physical display signaling requires independent verification. Missing observations are null.
* `frameIntervalUs` samples consecutive video display calls. Audio and video drift measure the corresponding VLC clocks relative to the master. A null drift includes a master clock or no measurable offset. `audioDelayUs` is the configured audio category delay. Audio format and sample rate describe the output stream, including the carrier rate for encoded audio.
* `systemGpu` records the latest device-wide load and VRAM counters for up to two active AMD cards. Video playback samples sysfs once a second, with VRAM rounded down to 64 KiB. Other applications contribute to these figures. Very short sessions or unsupported drivers may have no samples.

Windows stores the rolling file at `%LOCALAPPDATA%/VLCCraft-playback-v1.bin`. Linux uses `$XDG_RUNTIME_DIR/VLCCraft-playback-v2.bin` (0600), normally cleared at logout. To opt out set `VLCCRAFT_NO_DIAGNOSTICS=1` before starting VLCCraft and its MCP host. To erase history, close all players and remove that file.

Windows playback uses automatic passthrough by default. WASAPI checks the selected output for the exact encoded format, including TrueHD. Unsupported formats fall back to local decoding. The dedicated player ignores saved preferences.

## Build and verify

Run `npm ci --ignore-scripts`, `npm test` and `npm run build` in this directory. Ship dist as mcp beside the executable. Set VLCCRAFT_TEST_CLIP to the absolute path of a local HDR video at least five seconds long, VLCCRAFT_MEDIA_ROOTS to its directory and VLCCRAFT_EXE to the executable to include real playback in the tests. Set MCP_BUILD to the bundled server path to test distribution packaging.
