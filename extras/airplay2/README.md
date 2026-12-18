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
Zenity, FDK-AAC and GStreamer development packages. Install the base, good,
bad, ugly, libav and optional VA plugins. No daemon is needed.

On first use enter the PIN shown by the TV in the masked Zenity window.
The sender accepts four digits including leading zeros. It stores pairing
credentials under the current user's Doubletake configuration directory.
Cancelling stops setup. A standalone terminal run of upstream Doubletake
does not include this GUI change.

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
transport overhead. The 4K profile uses the selected network budget up to 200 Mbps.
The audio label identifies the negotiated output codec. These are sender
measurements and do not confirm what the display or speakers reproduce.

### Native 4K VAAPI test

For a native 3840×2160 film at 23.976 or 24 fps with audio, use a matching
player plugin and video helper built from this checkout. Start a separate
player with `VLCCRAFT_AIRPLAY_VAAPI_TEST=1 vlccraft --no-one-instance`.
This profile takes precedence over LiveActionSR. It sends HEVC from the
VAAPI encoder directly to the AirPlay packetizer. Stereo PCM shares the
video timeline until conversion to the negotiated AirPlay audio codec.
A 200 Mbps target can cause the encoder to signal HEVC Level 6.2.
Verify decoder support separately from network bandwidth.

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
* **Fallback** uses a 50 Mbps video budget when data is missing or stale.
  Missing echo replies alone never block playback.

The check reserves 20 percent plus 2 Mbps for overhead and audio. A Google
TV Streamer can have a network budget up to 500 Mbps, subject to a separate
40 Mbps HEVC Main-tier encoder cap for Level 5.1. Other 4K profiles allow
up to 200 Mbps. Bandwidth alone does not establish decoder compatibility.
Existing audio passthrough stays intact. Constrained connections can use
lower MP3 or AAC targets, or lossless ALAC for AirPlay audio. The explicit
`VLCCRAFT_AIRPLAY2_PCM` setting takes precedence.
