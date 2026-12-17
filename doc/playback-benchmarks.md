# Playback benchmarks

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
edges alone cannot establish fidelity without a higher-resolution reference.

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
