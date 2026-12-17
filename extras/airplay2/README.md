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
Use Google Cast with a video-capable target for movies. AirPlay audio is
experimental and requires a receiver that accepts transient authentication.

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

## Experimental video and audio

On Linux select **AirPlay mirroring · Video + audio** in the renderer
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
Doubletake encodes the media for a 1080p AirPlay mirroring canvas. HDR,
subtitles, 4K and local AI upscaling are outside this path. The owner
confirmed synchronized Blu-ray playback on Samsung using the equivalent
[video.sh](video.sh) pipeline with a paired, patched sender. The integrated
renderer passed [test-video.sh](test-video.sh) with a local sink. A fresh
interactive test through the picker remains necessary.
