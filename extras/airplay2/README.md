# Optional Linux AirPlay 2 audio sender

This standalone helper accepts interleaved stereo signed 16-bit little-endian PCM at 44,100 Hz on stdin. It uses [cidermill-airplay 0.8.1](https://crates.io/crates/cidermill-airplay/0.8.1) for transient authentication, encrypted control, realtime ALAC audio and NTP timing. The helper is licensed under GPL-3.0-or-later. See [COPYING](COPYING) and the pinned [dependency graph](Cargo.lock). Keep this executable separate from the VLC plugins. Include applicable licenses and corresponding source when distributing a build.

## Build and test

Run inside this directory with stable Rust 1.89 or newer.

```sh
cargo +stable build --release --locked
cargo +stable test --release --locked --offline
```

The offline tests validate endpoint parsing, short reads, packet boundaries, signed samples, stereo alignment, final padding and ALAC encoding. They do not contact a receiver. Receiver compatibility, real-time playback and latency need separate hardware testing.

## Integration

Start `target/release/vlccraft-airplay2 IP PORT` only after the user selects an AirPlay output. Supply the numeric address and advertised port from the selected `_airplay._tcp` service as separate arguments. The helper has no discovery service. An AirPlay advertisement alone does not guarantee compatible transient authentication. Receivers requiring PIN pairing, saved credentials or legacy RAOP are unsupported.

Read the `READY` line from stdout before routing audio. Allow for setup latency and monitor process exit. Keep a bounded queue outside the player audio callback and handle broken pipes. During temporary input gaps the helper sends silence. Close stdin at the end of playback to allow 300 ms for buffered audio, followed by session teardown. Allow for receiver response time. For a seek or output change, discard any stale application-side queue. Failure returns a nonzero exit status and diagnostic on stderr.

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
