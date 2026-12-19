# Optional Linux AirPlay 2 audio sender

This standalone helper accepts interleaved stereo signed 16-bit little-endian PCM at 44,100 Hz on stdin. It uses [cidermill-airplay 0.8.1](https://crates.io/crates/cidermill-airplay/0.8.1) for transient authentication, encrypted control, realtime stereo PCM audio and NTP timing. The helper is licensed under GPL-3.0-or-later. See [COPYING](COPYING) and the pinned [dependency graph](Cargo.lock). Keep this executable separate from the VLC plugins. Include applicable licenses and corresponding source when distributing a build.

## Build and test

Run inside this directory with stable Rust 1.89 or newer.

```sh
cargo +stable build --release --locked
cargo +stable test --release --locked --offline
```

The offline tests validate endpoint parsing, short reads, packet boundaries, signed samples, stereo alignment, final padding, timing request filtering, event acknowledgements, ALAC encoding and a sealed LPCM packet round trip. They do not contact a receiver. Receiver compatibility, real-time playback and latency need separate hardware testing.

## Integration

Start `target/release/vlccraft-airplay2 IP PORT` only after the user selects an AirPlay output. Supply the numeric address and advertised port from the selected `_airplay._tcp` service as separate arguments. The helper has no discovery service. An AirPlay advertisement alone does not guarantee compatible transient authentication. Receivers requiring PIN pairing, saved credentials or legacy RAOP are unsupported.

Read the `READY` line from stdout before routing audio. Allow for setup latency and monitor process exit. Keep a bounded queue outside the player audio callback and handle broken pipes. During temporary input gaps the helper sends silence. Close stdin at the end of playback to allow 1.9 seconds for buffered audio, followed by session teardown. Allow for receiver response time. For a seek or output change, discard any stale application-side queue. Failure returns a nonzero exit status and diagnostic on stderr.

This is stereo audio output only. The receiver adds latency. There is no video mirroring, synchronized local video, surround passthrough or remote volume control.

## VLCCraft on Linux

Build the Linux stream output and Avahi plugins, then install the optional
helper alongside the plugin directory under the same application prefix.

```sh
install -Dm755 target/release/vlccraft-airplay2 "$prefix/lib/vlc/vlccraft-airplay2"
./test-pipe.sh "$prefix"
```

The pipe test uses a disposable helper, a generated 48 kHz mono tone and
a loopback address. It checks stereo resampling and rejects a failed
handshake without contacting any receiver. Run it on an isolated test prefix.

After restarting VLCCraft, open the renderer menu. Look for **AirPlay 2**
and the **audio only** label. Discovery requires Avahi, the stream plugin,
the executable and an advertised audio capability. The sender starts only
when an audio track is routed to that output. Select Local to return.
AirPlay 2 audio-only mode requires a receiver that accepts transient authentication.

## VLCCraft on Windows

The Windows build has the same two outputs and the same menu entries. The
stream output plugin and `vlccraft-airplay2.exe` are built with the player
and the helper installs beside `vlccraft.exe`. Receivers are found by the
mDNS renderer discovery that also finds Google Cast devices, with the same
capability checks as the Avahi discovery on Linux. An entry appears only when
its sender program is present.

The player talks to a sender through two private named pipes, one for each
direction, in place of the Unix socket pair. Windows Firewall asks once
whether the sender may receive on private networks. Receivers answer on UDP
ports 8011 to 8013, so setup times out until this is allowed.

Video and audio follow the rules of the Linux launcher, with the selected
movie as the only input. A 3840x2160 film at 24 frames per second goes to a
receiver with a verified HEVC Main 10 profile as native 4K: the player
encodes HEVC once on the GPU and the sender only frames it. Everything else
uses the standard path, H.264 at 1920x1080 and 30 frames per second.

The native path uses the Media Foundation HEVC encoder of the graphics
driver (`hevc_mf`) where Linux uses VAAPI. A patch to FFmpeg lets it take
P010 for Main 10 and follow a changing bit rate, and the player writes the
colour description of the source into the stream so that HDR stays HDR.
Without a GPU HEVC encoder the standard path is used.

Before opening the receiver the player checks the speed of the network
adapter that routes to it and sends three echo requests as a loss check,
as `cast-preflight` does on Linux. The receiver profiles are built in: the
Samsung S90D and the Google TV Streamer. The public specification tables
that the Linux helper downloads for other models are not read on Windows,
so other receivers get the standard path. LiveActionSR casting needs Linux
Vulkan and is not offered on Windows.
[build-video-win32.sh](build-video-win32.sh) cross-builds the sender from the
same checksum-verified Doubletake 0.7.0 source, with
[doubletake-windows.patch](doubletake-windows.patch) applied after the Linux
patch. It takes the unpacked VLCCraft folder and the unpacked official
GStreamer 1.24 MinGW runtime and development packages:

```sh
extras/airplay2/build-video-win32.sh "$package" "$gstreamer_runtime" "$gstreamer_devel"
```

The result is the `airplay` folder in the package: the sender, the pairing
dialog [pin-dialog-win32.cpp](pin-dialog-win32.cpp) in the design of the
Linux one, and only the GStreamer
libraries and plugins that the sender loads, about 40 MB. The player points
the sender at these plugins and at a plugin registry of its own, so another
GStreamer on the computer is neither used nor changed. Statistics for the
panel arrive as lines on the standard output of the sender. Pairings are kept
in `.config\\doubletake\\credentials.json` in the user profile folder.
[WINDOWS-NOTICE.txt](WINDOWS-NOTICE.txt) lists the bundled components and
their licences and is installed with them.

Set `VLCCRAFT_AIRPLAY_LOG` to a file path before starting the player to
keep the messages of either sender, which otherwise have no console.

## Session diagnostics

The plugin gives setup eight seconds in total and limits a blocked PCM write to four seconds. The helper allows three seconds per control request and five seconds for RECORD. RECORD and FLUSH announce matching RTP start positions. The sender acknowledges encrypted event notifications while streaming. If the advertised TCP event port times out or refuses a connection, it retries that same port while attempting audio setup. Some receivers require this channel before answering RECORD. Authentication errors still end setup.

For each session the helper binds UDP 8011 for timing and UDP 8012 for retransmission control on the local IP used for the receiver. Only one sender can bind these ports on that address at a time. It handles requests from the selected receiver IP only. A successful timing response logs once. If audio setup fails, check the two UDP ports for a local conflict and check whether the firewall blocks inbound packets from that receiver. The helper does not change firewall settings.

The six-byte stdout response is a single line. Only `READY` means the sender can accept audio. `CONN!`, `AUTH!`, `BIND!`, `SETUP` and `AUDIO` identify failures connecting, authenticating, opening the local UDP sockets, starting the media session and establishing the realtime audio stream, respectively.


The sender declares 66,150 frames (1.5 seconds) of synchronization latency. It logs the first non-silent datagram and totals at drain time. Successful UDP sends only establish that the sender handed packets to the local network stack. They cannot confirm audible output. After the audio queue drains, the helper reports unsuccessful teardown responses and allows 250 ms for the final best-effort session close.

Encrypted 44.1 kHz stereo LPCM is the default. For an ALAC compatibility
test use `VLCCRAFT_AIRPLAY2_PCM=0`. Both paths use authenticated control
and encrypted audio. On December 17 the owner confirmed audible LPCM
on the Samsung S90D. The Onkyo TX-RZ70 accepted the initial setup but
its advertised event listener did not connect and RECORD timed out.
Use the Onkyo Google Cast audio entry on that network.

## Video and audio

On Linux select **AirPlay 2 Video + Audio** in the renderer
menu. This entry requires both advertised screen and audio capabilities
and the optional sender. The separate AirPlay 2 audio entry can also
appear on receivers without video. Sharing uses only the selected media.
The sender has no desktop or system audio capture input in this mode.

[build-video.sh](build-video.sh) takes a writable VLCCraft install prefix.
It downloads and checksum-verifies [Doubletake 0.7.0](https://github.com/omarroth/doubletake/releases/tag/v0.7.0),
applies the local dialog and timing patch, runs the dialog tests and
installs the helper with its licenses. Use Go 1.25+, make, patch, curl,
Zenity, Qt 6 Widgets and Test, a C++17 compiler, FDK-AAC and GStreamer development packages. Install the base, good,
bad, ugly, libav and optional VA plugins. No daemon is needed.

Enter the current TV code in the four masked Qt cells. Paste and leading
zeros work. Click a digit to replace it, press Backspace to correct it or
Escape to cancel. Pair activates only after all four digits are present.
Zenity handles passwords and serves as a fallback on older installations.
Pairing keys are saved privately under the user's Doubletake configuration.

To isolate pairing from disc startup, run the installed sender with an
explicit receiver address. This requests a fresh pairing even if a saved
one exists. Use a separate XDG configuration directory for regression tests.
No movie, microphone or desktop capture is needed.

```bash
VLCCRAFT_AIRPLAY_DIALOG=1 "$prefix/lib/vlc/vlccraft-doubletake" \
  -pair-only -target "$receiver" -port 7000 -video-source - </dev/null
```

Check for saved credentials and a clean exit. Reconnect normally with the
same profile. If the receiver still shows a code after the sender has quit,
dismiss it on the TV before trying again. Do not reset all paired devices.
Never paste pairing codes into logs or include keys in a build.

The S90D advertised PTP but omitted its clock ID. The launcher defaults
to NTP. Set VLCCRAFT_AIRPLAY_TIMING=auto to restore upstream negotiation.
UDP 8011–8013 are used for timing, control and media. The installer changes
no firewall rules. The S90D test worked with only 8011 and 8012 permitted
inbound from that receiver.

The player pipes selected video and stereo audio as H.264/AAC MPEG-TS.
Doubletake encodes a 1080p H.264 stream by default. For music without a
video track select **AirPlay 2 Audio Only**. Both modes convert decoded
tracks, so a compatible source container is unnecessary. Decoders, working
tracks and a compatible receiver are still required. HDR passthrough and
disc subtitles are outside the video path.

### 4K HEVC with LiveActionSR

Build the optional video helper with a C compiler and libplacebo development
headers. The build generates both shader files from the player weights.
On a Vulkan system with FFmpeg and its libplacebo filter, start a separate
player with a known HEVC-capable receiver using

```sh
VLCCRAFT_AIRPLAY_SR=quality VLCCRAFT_AIRPLAY_FPS=24 vlccraft --no-one-instance
```

Select the receiver and **AirPlay 2 Video + Audio**. Choose `balanced` for
lower GPU cost or leave the mode unset for 1080p. Supported target frame
rates are 24, 25 and 30. Set 25 for PAL DVDs. This setting applies to every
video receiver selected in that process. Keep it off for incompatible TVs.
The extra raw frames stay on the PC. Only encoded media goes over the LAN.

The player reads sender statistics on a local datagram socket. Throughput
counts encoded video payload bytes written per second, excluding audio and
transport overhead. The status panel separates throughput from the encoder target and known hardware limits.
The audio label identifies the negotiated output codec. These are sender
measurements and do not confirm what the display or speakers reproduce.

### Automatic native 4K on Linux

With matching plugins and helper installed, native 3840×2160 film at
23.976 or 24 fps can use direct HEVC Main 10. The first stream must
identify the video and the receiver profile must indicate Main 10.
The VAAPI probe opens a 4K P010 encoder before committing. Unknown
receivers, audio-first inputs or a failed probe keep the standard path.
The helper feeds encoded HEVC and stereo PCM to the packetizer.
Bit depth alone cannot establish HDR display mode.

For an isolated A/B test, set `VLCCRAFT_AIRPLAY_VAAPI_TEST=1` with
`VLCCRAFT_AIRPLAY_MAIN10=0` or `1`. Never use those overrides in a
normal disc detection or automatic quality test.

For a seek test, note the sender PID and connection, skip forward to dialogue
and then back. Verify the same connection stays open, both tracks resume
and the sender log shows `Continuing AirPlay session after seek` without
another pairing or a timestamp error. Check lip sync on the receiver.

### Linux receiver checks

Before Google Cast, DLNA or either AirPlay output opens, the Linux package
runs `lib/vlc/cast-preflight` once for the selected address. The log reports
the basis of the network budget. Audio-only output also runs this check.

* **Measured** uses a one-second iPerf3 upload to a cooperating receiver.
  Only enable it for a receiver you control running an iPerf3 server on
  the default port. Install iPerf3 on the PC and set
  `VLCCRAFT_IPERF3_RECEIVERS` to a comma-separated list of receiver IPs.
* **Estimated** uses the recent Linux TCP congestion window and round-trip
  time for that address. It can underestimate short or application-limited
  transfers. Estimated capacity is capped at 100 Mbps.
* **Fallback** assumes a 100 Mbps network when data is missing or stale.
  Missing echo replies alone never block playback.

The network estimate reserves 20 percent plus 2 Mbps for overhead and audio.
For HEVC, cap the target at 80 percent of the known decoder budget.
For example, an S90D with sufficient bandwidth starts at 64 Mbps.
The native VAAPI path lowers the target by 25 percent after two slow
delivery windows and probes upward after ten healthy windows. AirPlay
uses delivered frame rate. Google Cast uses HTTP delivery with a queued
backlog. The encoder drains pending frames and starts a new keyframe
without reopening the receiver connection. Pauses, seeks, disc read
stalls and a disconnected receiver can still interrupt playback.
The sender reports connection failures in the player until output closes.

On Linux the helper matches advertised names locally against cached
[Samsung model groups](https://developer.samsung.com/smarttv/develop/specifications/tv-model-groups.html)
and [2024 UHD decoder tables](https://developer.samsung.com/smarttv/develop/specifications/media-specifications/2024-tv-video-specifications.html),
[Google Cast codec support](https://developers.google.com/cast/docs/media)
and [Google TV Streamer Ethernet specifications](https://store.google.com/gb/product/google_tv_streamer_specs?hl=en-GB).
It also checks Onkyo TX-RZ70 product information when available.
These pages describe device capabilities and do not certify AirPlay speeds.
The Streamer has a 1,000 Mbps Ethernet interface and a 500 Mbps network
budget ceiling. The Google TV Streamer target is at most 64 Mbps and is reduced by the
network budget. Its decoder bitrate limit is unknown. Do not infer one
from the advertised HEVC level.
Port speed is a specification, not a measurement of a Wi-Fi link.

Only fixed public pages are downloaded. No receiver address, name or media
title is included in those requests. Pages are cached for a week. Set
`VLCCRAFT_CAST_OFFLINE=1` to use only cached pages and local checks.
Unknown models use the network budget alone. Audio and HD use separate
profiles. Passthrough stays intact.
