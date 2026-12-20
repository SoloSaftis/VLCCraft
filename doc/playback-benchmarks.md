# Playback benchmarks

See the [Linux stability checklist](linux-stability.md) for the desktop, disc, casting and release matrix.

Run the same media on both builds. Keep the performance guard enabled.
A useful comparison records the actual renderer mode throughout playback,
including any interval after a fallback. See the
[December 2026 Radeon measurements](linux-amd-2026-12-17.md) for an example.

## Before the run

* Record the Git commit, installed build, OS, GPU and driver, decoder,
  compositor, output size and refresh rate, HDR state, audio device and
  power profile. Identify nested displays and concurrent workloads.
* Use an isolated test profile for file tests. Record all effects, zoom,
  deinterlacing and AI source settings. Check **Video settings → Flip →
  None** and zero rotation with readable text. A saved horizontal flip can
  reverse both menu and movie before AI starts. Check the active filter
  chain as well as the preset. A stored transform type alone is inactive.
* Close competing players for baseline runs. Keep audio decoding enabled.
  Repeat each condition at least twice, alternating conditions. Separate
  cold starts, warm cache runs and deliberate stress tests.
* For image comparisons, capture the same source frame at identical output
  size with AI off and on. Check lettering, moving edges and fine texture.
  Keep disc captures, verbose logs, personal paths and device identifiers
  private. Commit only sanitized summaries.

## Linux file and HLS procedure

Use Bash from the repository root with Node.js 22+, Python 3, a C compiler
and the development libraries matching the installed player. Confirm that
the chosen launcher starts the build under test and retains its PID.
The following creates a fresh settings directory, preserving desktop and
audio access. It selects Quality for eligible videos and leaves the VA
surface import experiment off.

```bash
umask 077
bench=$(mktemp -d)
mkdir -p "$bench/config/vlccraft"
printf '%s\n' '[video]' 'upscaleEnabled=true' 'upscaleMethod=quality' \
  'lowResNeural2x=true' 'dvdNeural2x=true' 'dvdFilmRate=true' \
  >"$bench/config/vlccraft/vlc-qt-interface.conf"
cc -O2 -fPIC -shared extras/dvd-sr/linux_timing.c -Wl,--no-as-needed \
  -lavcodec -lva -lplacebo -ldl -o "$bench/timing.so"
media=https://test-streams.mux.dev/x36xhzz/url_0/193039199_mp4_h264_aac_hd_7.m3u8
```

For each run set a unique name and use the same desktop resolution.
The example starts fullscreen. To reproduce a window-to-fullscreen
transition, remove the fullscreen flag and double-click after the first
render, recording the transition time. The December runs used that transition.

```bash
run="$bench/network-1"
sample_player() {
  node -e 'const rows = require("./extras/mcp/history.cjs").history()
    const row = rows.filter(r => r.pid === Number(process.argv[1]))
      .sort((a,b) => b.startedMs - a.startedMs)[0]
    if (row) console.log(JSON.stringify(row))' "$1"
}
env -u VLCCRAFT_VA_DMABUF XDG_CONFIG_HOME="$bench/config" LD_PRELOAD="$bench/timing.so" \
  "$HOME/.local/bin/vlccraft" --no-one-instance --fullscreen --play-and-exit \
  --stop-time=130 --aout=pipewire --gain=0 -vv "$media" >"$run.log" 2>&1 &
pid=$!
while kill -0 "$pid" 2>/dev/null; do
  sample_player "$pid"
  sleep 0.95
done >"$run.jsonl"
wait "$pid"; result=$?
sample_player "$pid" >>"$run.jsonl"
printf 'exit %s\n' "$result"
python3 extras/dvd-sr/analyze_timing.py "$run.log" "$run.jsonl"
grep -aE 'Renderer status|Disabling LiveActionSR' "$run.log"
```

Run these snippets in a dedicated shell and exit it after testing. A missing
session, a stale last sample or an abnormal exit requires investigation.
For a short file change the stop time to match its duration. Use a separate
run for pause, seek, fullscreen, restore, context menu and exit. Check
that the renderer resumes and that the process exits.

For the network comparison, pin the 1280×720 60 fps rendition above.
Cache the same playlist and first 18 segments in a private directory,
preserving relative paths. Record SHA-256 hashes and verify before replay.
Serve only that directory with `python3 -m http.server 8765 --bind 127.0.0.1
--directory "$cache"` in a separate terminal. Set `media` to the matching
loopback playlist URL and repeat under a new run name. Verify HTTP requests
cover the same segment range without errors. Stop the server afterwards.
If the upstream rendition changes, establish a new baseline.

## Physical discs

1. Reserve the drive for one player from startup through exit. Use local
   output. Record drive open, title enumeration, initial buffering, first
   visible menu and feature start separately. Exclude time awaiting input.
2. Confirm readable text and correct arrow highlights. Try Enter, pointer
   activation and Back. Check fullscreen controls hide while idle.
3. Test AI on a feature. Menus use standard scaling. For a 720×576 DVD
   at 4K, verify the Quality intermediate is 1440×1152 when active.
   Switch AI off and on. Confirm orientation, aspect ratio, audio sync
   and motion through both transitions. Separate software decoding from
   VA-API runs and record deinterlacing.
4. Exit normally and measure time to device release. Log any Java shutdown
   timeouts or forced stops separately. See [Blu-ray checks](bluray-playback.md)
   for the Windows test command. Test casting separately from local playback.

## Report each run

| Build and source | Output and mode | Active seconds | Displayed | Late | Dropped | Audio lost | Fallback time | Exit |
| --- | --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Record one row per run | Include actual mode | | | | | | | |

Report whole-session counters and deltas within each continuous playing
interval. Count a Quality pass only if Quality stayed active for the full
measured interval. Record any fallback with counters before and after.
Target zero late frames, drops and audio losses. Report every outlier.

The [timing probe](../extras/dvd-sr/README.md#linux-playback-timing)
reports median, p95 and maximum host microseconds. Compare decode waits,
surface sync, upload, rendering, submit and presentation gaps separately.
Asynchronous calls overlap. A long submit-to-swap gap can include tracing
or scheduling. These numbers alone cannot identify GPU execution time.

## Compare AMD VideoSR with LiveActionSR on Linux

First run the [AMD bridge tests](../extras/dvd-sr/README.md#enable-amd-videosr-on-linux).
In separate test profiles select `upscaleMethod=quality` and
`upscaleMethod=amd` in the video settings above. Keep the master switch
and the relevant source enabled. Verify the actual engine in each sampled
row. An unavailable helper can leave the preference on Automatic.
Count fallback intervals separately. For direct comparisons disable the
optional timing probe on both sides and keep numeric history enabled.

Use the same 30 seconds of a 720p24 file, a moving PAL 720×576 25 fps
title and a cached 720p60 playlist. Start windowed and enlarge approximately
two seconds into playback. Compare the same fitted video rectangle. Sample
a matched scene by looping a frame from the same timestamp on both players
and excluding controls and letterbox bars. Differences in brightness or
edges alone cannot establish fidelity without a higher-resolution reference:
for that, use the [picture-quality comparison](../extras/dvd-sr/README.md#picture-quality-on-real-video).
For stability over time run the `upscale` scenario of the
[remote-control stability run](linux-stability.md#remote-control-stability-run).

For energy measurements identify the Radeon card through its PCI address.
Sample `gpu_busy_percent`, `hwmon/hwmon*/freq1_input` (sclk, Hz) and
`hwmon/hwmon*/power1_average` (PPT, µW) under its sysfs device directory.
Record timestamps, sampling cadence and overlap with active playback.
Report medians alongside clock rates. These sensors include the compositor
and other GPU workloads. Busy percentage alone can be misleading when
the clock rate changes.

## MP4 adjustment regression

On radeonsi, run `bash extras/dvd-sr/test_vaapi_adjust.sh` with the installed
launcher on PATH. The test creates a private nested display and a synthetic
portrait HEVC clip. Check windowed and fullscreen motion with Adjust active.
A changing playback counter can accompany a frozen picture. For a music MP4
with intentionally static H.264 artwork, compare the center color and
variance with software decode instead of requiring motion. Retest after
changing VA-API uploads or the filter chain.

## Disc conversion for Cast, Linux, 2026-12-17

Test the encoder separately from network delivery. Generate 20 seconds of
moving PAL video with anamorphic pixels, then convert to a temporary file.
The intent is 500 input frames at 25 fps. Run from an empty directory.

~~~sh
ffmpeg -f lavfi -i testsrc2=size=720x576:rate=50:duration=20 \
  -vf 'interlace=scan=tff,setsar=64/45' -flags +ilme+ildct -top 1 \
  -c:v mpeg2video -b:v 6M -f mpegts wide.ts
time vlccraft --no-one-instance -I dummy --no-media-library --no-hw-dec \
  --no-audio --play-and-exit --sout '#transcode{vcodec=hevc,venc=avcodec{codec=hevc_vaapi,keyint=50,bframes=0},vb=18000000,vfilter=canvas{width=3840,height=2160,aspect=16:9,tight},deinterlace,deinterlace-module=deinterlace{mode=yadif}}:std{access=file,mux=avformat{mux=matroska,options={live=1},reset-ts},dst=wide.mkv}' wide.ts
ffprobe -v error -count_packets -select_streams v:0 -show_streams wide.mkv
ffprobe -v error -select_streams v:0 -show_entries packet=pts_time,dts_time -of csv wide.mkv
~~~

For software encoding replace the encoder and bitrate fields with
`venc=x265{live-uhd}`. Keep YADIF and the canvas. Verify square pixels,
16:9 display aspect, 3840×2160 progressive video, advancing timestamps and
visible motion. Check 4:3 separately for pillarboxing. Use a fresh output
name for every run. Divide the packet count by elapsed seconds.

On the RX 9070 XT, two HEVC VA-API runs sustained 92.0 and 89.6 fps at
about one CPU core. Both yielded 499 packets after deinterlacing, spaced
40 ms apart. Software x265 took 7.694 seconds for 499 packets and repeated
the first 40 ms timestamp. The H.264 ultrafast comparison reached 116.9
fps in the median of three runs, but the S90D rejected 4K H.264 in this
Cast session. Encoder throughput alone cannot establish TV compatibility.
Confirm moving picture and audible sound on the receiver, then stop and
check the optical drive is free before swapping discs.

## Standard Blu-ray startup on Linux

Use the same disc and drive and leave the TV on the same receiver.
Run one player at a time. Enable verbose logs and compare direct feature
playback separately from BD-J menus. Never include user input time or
authored stills in the direct feature measurement. Record these points
from the libbluray messages and the first stream buffering completion.

| Stage | Direct 4K Cast repeat, ms |
|---|---:|
| Library open | 16,628 |
| Title index including 1,678 ms main-title scan | 2,627 |
| Navigation and parser initialization | 343 |
| Total open | 19,600 |
| First read of 61,440 bytes | 129 |
| First active title from open | 19,730 |
| Buffer 3,059 ms of media | 893 |

This VC-1 disc exposed 37 candidates and 16 chapters on the selected
playlist. The repeat reused the initial TS parser and playlist entry.
The previous direct run reached the same title in 19,476 ms. This pair
does not show a measurable reduction in total open time. The library open
dominates. The earlier 38-second menu-path result is a different workload.

Compare `--disc-caching=3000` with `--disc-caching=10000` using the same
source. The first three-second run took 812 ms to prefill versus 3,065 ms
for the ten-second run. The latter failed later on a padded VC-1 frame.
The owner confirmed synchronized playback with three seconds. Test longer
stretches and chapter transitions before changing UHD or local DVD caching.

### Samsung AirPlay mirroring and scaling headroom, December 17

The Samsung S90D received the 1080p feature with synchronized audio in the
Doubletake media-input test. The sender selected hardware H.264 at 4,147
kbps. Sampling the largest active TCP flow to the TV with Linux ss once
per second for 12 seconds showed 4.17 Mbps on average and a maximum
one-second sample of 4.48 Mbps. This excludes UDP audio and link overhead.
It measures a single scene. It does not measure the negotiated Ethernet
speed or establish worst-case traffic. Plan for a 100 Mbps TV connection
until measured and keep receiver limits independent from link speed.

A separate GPU experiment used a 1280×720 SDR test clip, 150 frames at
25 fps, with the LiveActionSR shader from the player loaded through FFmpeg
libplacebo on RADV. Output was 1920×1080 H.264, veryfast, zerolatency,
six encoder threads, 8 Mbps, stereo AAC in MPEG-TS. Elapsed times for six
seconds of content were 0.744 s without the custom hook, 0.794 s Balanced
and 1.187 s Quality. These are single local runs during playback. They
exclude Doubletake re-encoding, receiver latency and network delivery.
The live 1080p-to-1080p AirPlay session used no AI scaling. Test a DVD
or 720p SDR clip next, checking lip sync and drops for several minutes
before enabling any automatic remote enhancement.

## 2026-12-17 · Samsung S90D AirPlay 2

Standard Blu-ray, Inception, 1920×1080 progressive BT.709 at 23.98 fps.
Use the [4K helper settings](../extras/airplay2/README.md#4k-hevc-with-liveactionsr)
and select the main feature with menus disabled. Test the same scene twice
with 24 fps output and the two LiveActionSR settings. Keep the drive exclusive.

| Mode | Sender output | Viewer report |
| --- | --- | --- |
| Balanced | 3840×2160 HEVC, 24 fps target | Smooth, synced |
| Quality | 3840×2160 HEVC, 24 fps target | Sharper, still smooth |

The test used x265 software encoding. During Quality playback the video
target varied from 5.93 to 12 Mbps in the initial sample. These numbers
describe rate control, not LAN speed. The intermediate AAC and PCM audio
formats do not determine the negotiated AirPlay codec. The two shader
exports matched the original test shaders byte for byte. Both packaged
helper modes were checked locally on 150 frames for square-pixel 3840×2160
and stereo PCM before the final encoder.

The Quality run processed 9,545 frames in 401 seconds (0.996× playback
speed including startup). A wired network disconnect ended the session
after 6 min 39 s of media. The sender reported an unreachable network
during an audio write. Seamless recovery after link loss remains unverified.

### DVD playback through the installed picker

The Inception DVD main title supplied 720×576 MPEG-2 at 25 fps with a
64:45 pixel aspect ratio (16:9 display) and 48 kHz AC-3 surround audio.
Selecting **Samsung S90D → AirPlay 2 Video + Audio** started LiveActionSR
Quality with square-pixel 3840×2160 HEVC Main at 25 fps, an initial video
target of 12 Mbps and stereo downmix. The viewer confirmed good picture
and sound. No Google Cast comparison was recorded during this run.

### UHD Blu-ray sender check

Gladiator II, playlist 00801 with 18 chapters, opened in 14.6 seconds
to title selection. Local video was 3840×2160 HDR10 at 24000/1001 fps.
For this run the isolated video helper requested HEVC at 3840×2160 and
24 fps directly, without the LiveActionSR filter. The encoder target
varied between 9 and 12 Mbps during the first minute. The intermediate
H.264 stream was 8-bit. This test does not establish HDR passthrough.

### UHD lip sync checks on 2026-12-18

The viewer reported steady late dialogue on the Samsung over AirPlay 2
and correct lip sync on the PC with the same 7.1 TrueHD track. Setting
both AirPlay timing targets to 350 ms did not resolve the lag.

For an isolated check, generate a six-second 3840×2160 HEVC Main 10
clip at 24000/1001 fps. Flash white for two frames at frames 24, 48,
72, 96 and 120. Start an 80 ms 880 Hz tone at each flash in a 48 kHz
5.1 TrueHD track. Compare the first bright picture against the first
audible sample at each stage, preserving timestamps.

* The H.264/AAC intermediate measured 0.43–0.51 ms of audio lag using
  FFmpeg blackdetect and silencedetect at −35 dB.
* The local Doubletake HEVC encoder and PCM reader measured 0.15–0.76 ms
  of lag. Decode the HEVC access units in order, match the five rising
  luminance edges to their presentation timestamps and compare against
  the PCM tone onsets on the shared media clock.

This covers a short file and excludes final audio encoding, transport,
receiver buffering and physical playback. Repeat with a live disc before
choosing a receiver correction. No global timing adjustment was applied.
