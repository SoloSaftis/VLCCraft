# VLCCraft AI & MCP

VLCCraft ships an optional local MCP server. An AI client starts it over standard input and output. Playback commands open a dedicated VLCCraft window on demand. Monitoring can read other recent Windows playback sessions without taking control of them. No API key, TCP listener, background service installation or browser login is needed.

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

Try asking the client to check `vlccraft_connection`, open a movie by absolute path, list its audio tracks and select the matching track. For discs, `vlccraft_bluray` opens menus by default. Pass `{"mode":"movie"}` to play the main title selected by libbluray without menus for this item. Use menus for episode selection or alternate cuts. For navigation use `vlccraft_titles`, `vlccraft_title` with a zero-based value, and `vlccraft_chapters`. Use `vlccraft_key` for disc-menu, nav-up, nav-down, nav-left, nav-right and nav-activate. Available disc information depends on the authored media and local runtime.

## Scope

* The client discovers 55 named RC commands and five companion tools. Help, fullscreen and key each consolidate equivalent aliases. The key tool accepts the 114 action names in actions.json. The administrative intf command is intentionally unavailable because it can load new interfaces and open listeners. No shell, raw command strings or arbitrary URLs are accepted.
* Local file tools require a permitted folder. Select trustworthy local media directories. This filter is not a sandbox for codecs, authored disc code, network references embedded in files, GUI actions or changes to files during playback. Leave the drive unset to disable disc launch. For snapshots, recording and writing bookmarks the host must set VLCCRAFT_ALLOW_WRITES=1. These gates apply to MCP tools. GUI users still control the dedicated window.
* Playback requests are serialized. Accepted means the player accepted the command. Query status or stats to verify the result. Media titles and metadata are untrusted data. The client can see paths and titles for the controlled player and may send results to its AI provider. Disconnect with vlccraft_logout or close the controlled window. A later playback request can launch a new player. Disable the server in the client to revoke access.

## Troubleshooting

Open **AI & MCP** in the top row for live frame counters, statistics and setup. Ask for `vlccraft_sessions` to get up to 128 recent Windows sessions or `vlccraft_watch` to compare counters over 1–15 seconds. These tools cover standalone Windows players from this build under the same user profile. MSIX isolation can limit visibility. Playback changes, timestamps, PID, state, errors, video frames, audio buffers and demux faults are numeric. The ring contains no media paths, titles, credentials or content. If Windows confirms that the recorded PID is gone before a final update, sessions reports interrupted with closed set to true and retains lastState. This does not prove a crash. Inaccessible or reused PIDs can leave an open row. Quit waits up to 20 seconds for the dedicated player to exit. The session tools cannot measure desktop compositor drops.

The rolling file is %LOCALAPPDATA%/VLCCraft-playback-v1.bin. To opt out set VLCCRAFT_NO_DIAGNOSTICS=1 before starting VLCCraft and its MCP host. To clear the history, close all players and remove that file. A history from an older build is unavailable. Linux can query the managed player with stats. Windows history tools report an unsupported-platform error there.

Windows playback uses automatic passthrough by default. WASAPI checks the selected output for the exact encoded format, including TrueHD. Unsupported formats fall back to local decoding. The dedicated player ignores saved preferences.

## Build and verify

Run `npm ci --ignore-scripts`, `npm test` and `npm run build` in this directory. Ship dist as mcp beside the executable. Set VLCCRAFT_TEST_CLIP to the absolute path of a local HDR video at least five seconds long, VLCCRAFT_MEDIA_ROOTS to its directory and VLCCRAFT_EXE to the executable to include real playback in the tests. Set MCP_BUILD to the bundled server path to test distribution packaging.
