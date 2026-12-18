# Windows handoff from Linux development after 2026.12.17.11

This is a working handoff. No Windows build or new release is implied.
Keep the [previous Windows FIFO safeguards](linux-handoff-2026.12.17.11.md)
when merging. Fetch origin, check local changes and compare both branches
before updating. Keep the Windows D3D11 and Intel path intact.

## Shared code to verify on Windows

* Build the core, Qt, dvdnav, Cast, avcodec and x265 modules together.
  Preserve the numeric Cast quality settings from −1 through 3. The new
  value 4 selects 2160p HEVC. Include canvas, deinterlace, x265, x264
  and an MP3 encoder in the installer. Linux probes HEVC VA-API. Check
  live x265 CPU usage and receiver feedback separately on Windows.
* Check DVD right-click subtitle switching and Off while playing and paused.
  Navigate back to the menu and verify highlights. The Linux two-track
  fixture switched in about 1.25 seconds with caching enabled.
* Test a disc with a video renderer already selected and again with a
  renderer selected from the disc menu. Check multi-title selection,
  playing position, stop, return to local and drive release. Interactive
  menus stay local. Confirm sound and visible motion on the receiver.
* Run the renderer quality and Cast retry tests, Qt preferences and player
  chrome tests, then the [conversion benchmark](playback-benchmarks.md#disc-conversion-for-cast-linux-2026-12-17).
  Use a different output path for each run. Verify real-time delivery,
  correct aspect ratio, frame timestamps and audio sync. Test SDR before
  HDR. No HDR preservation or tone mapping claim has been established.
* Linux shader changes and the separately licensed AMD runtime are covered
  in the [AMD notes](linux-amd-2026-12-17.md). Keep the optional runtime
  out of public packages. Test Windows performance separately.

## Receiver checks

Samsung S90D and Google TV Streamer played a moving Cast test with audio.
The S90D also played an H.264 DVD with stereo audio and a generated 4K
HEVC clip. A 4K H.264 load failed on the same TV. Onkyo TX-RZ70 Cast audio
and Samsung encrypted AirPlay PCM were audible. Onkyo AirPlay setup still
times out on the advertised event channel. The original AirPlay 2 sender is audio only. See the mirroring update below.

The owner subsequently confirmed smooth 4K HEVC with synchronized stereo
audio on both a PAL DVD and a standard Blu-ray. On the same Blu-ray,
AirPlay 2 delivered clear stereo sound to the S90D. The VC-1 decoder
provided 1920×1080 visible pixels inside 1920×1090 coded storage. Keep the
Cast canvas `tight` option when porting. Scaling padding to 3840×2180
caused the VA-API encoder upload to fail. Never treat a receiver's PLAYING
event alone as evidence of picture and sound.

For command-line renderer tests pass `--no-sout-all` to match the selected
tracks in a GUI session. The initial DVD command-line test selected eight
subpicture streams. Disabling them and switching tracks triggered a seek,
and the old Cast session's STOP reply prematurely ended the test player.
Check the replacement session, subtitle overlays and stop behavior when
testing the new code.

## Direct feature and language menus

Rebuild the shared Blu-ray, DVD and Qt plugins together. On one 37-title
disc the library chose a 3 h 10 min version with 13 standalone extras
interleaved. Automatic selection now opened the 2 h 28 min film with 16
chapters and additional subtitle languages. The Linux run took 20.048 s
to activate the title, including 17.012 s opening the library. A further
1.031 s filled 3.059 s of media. Compare cold and warm starts separately.
See [selection rules and test](bluray-playback.md#recognizing-an-edition-with-interleaved-extras).

Check language names, ISO codes, PGS or DVD bitmap labels, forced flags,
audio channel layout and sample rates where stream metadata supplies them.
Test both native and redesigned menus. During Cast, subtitle changes should
leave the current session playing without an implicit seek. Allow queued
video to drain before checking the next subtitle cue. The owner confirmed
two languages and Disable without interruption on Blu-ray. Repeat on a
physical DVD before closing the DVD regression.

The owner confirmed that the automatically chosen version played the film.
The transport stream also exposed two Japanese PGS tracks and a Japanese
Dolby Digital track omitted by the active playlist. The updated demuxer
uses matching clip IDs and PIDs from regional variants for missing entries.
All 29 film clips matched in the captured scan. Check that these tracks
appear with language and format. Surround does not imply a known 5.1 or
7.1 speaker layout. In Episodes check that the main feature is first,
that alternate and bonus entries remain accessible, and that selecting a
sorted row opens the original title index. The test disc has 37 titles.

## Movie bonus labels

Rebuild the Blu-ray plugin and Rust helper together. Both build systems
track the movie index, offline names, Rust matcher and index license.
Test direct and menu playback with short extras. Verify an offline launch
with the network preference disabled and a second launch with online
metadata enabled. Leave the user's preference unchanged after testing.
A missing helper or an ambiguous edition must keep playlist details.

The Linux helper matched 14 featurettes plus Play All in both variants of
a saved 37-playlist scan. A network test using public Dune (1984) catalog
timings returned both named extras. That test used no physical Dune disc.
The updated live Episodes view still needs a fresh player launch.
See [automatic names](bluray-playback.md#automatic-names-and-navigation).

## Bonus variants and AirPlay pilot

The owner confirmed the live playlist names. Episodes now groups named
bonus entries with identical names and displayed runtimes and keeps their
original title indices in a versions menu. Test the active selection and
both regional variants. Different subtitle sets can share the same video.

The Linux AirPlay 2 Video + Audio test delivered synchronized 1080p video and
audio from the standard Blu-ray to the Samsung S90D. The TV advertised
PTP but returned no clock ID. Choosing NTP on the first attempt worked.
The separate sender used hardware H.264 encoding. The native audio-only
sender remains a separate choice. See [setup](../extras/airplay2/README.md#video-and-audio).

The integrated Linux picker lists the protocol and media types for each
receiver. A live discovery check found Cast video and audio on Google TV
and Samsung, Cast audio on Onkyo, AirPlay audio on Samsung and Onkyo,
and AirPlay 2 Video + Audio on Samsung. An isolated renderer test produced
H.264 and AAC. The initial PIN dialog and selection from the new menu
were pending at that stage. See the December 18 update. Never package pairing files.
Windows needs a native dialog and a dedicated helper build before enabling
this option. Keep the Linux media-only input requirement on Windows.

### Receiver picker and stream diagnostics

Linux groups routes by device and waits for discovery to settle on a cold
scan. Verify the native menu and video settings with repeated advertisements
and device removal. Preserve the exact **AirPlay 2 Video + Audio** label.
The upper-right quality panel polls Player.castStats() during playback on
Linux. Google Cast samples HTTP response bytes. AirPlay reports successful
encoded video writes and negotiated audio over a private Unix socket.
Windows needs its own helper IPC before enabling this panel for AirPlay.
Keep 1080p as the default. The optional Linux 4K path uses Vulkan,
LiveActionSR and HEVC. See the [benchmark notes](playback-benchmarks.md).

### December 18 verification update

Use the [Linux stability checklist and run record](linux-stability.md)
to repeat fullscreen, disc and receiver checks. Windows should keep native
caption controls. Check dark fullscreen letterboxing and menu hit testing
on both SDR and HDR desktops after every maximize and restore transition.
Test DVD GoUp inside authored menus and a recognized Blu-ray parent panel
before requesting Top Menu. A disc can mask menu calls.

Linux now reports port maximum and HEVC budget separately. The optional
stats fields after the timestamp are port Mbps, decoder Mbps and connection
state. Unknown limits are zero. Preserve compatibility with shorter records.
AirPlay uses an isolated Linux pairing dialog. Do not ship the test profile.

The VAAPI feedback path ran on Linux only. Windows needs an encoder-specific
rate change implementation and continuity checks before claiming parity.
Repeat the 1,296-frame synthetic test, then verify recovery and sync with
a real receiver. The HEVC target allows headroom below known limits.
Never interpret a device's port specification as measured throughput.

The December 18 Samsung retest accepted the four-cell Qt PIN dialog in
pairing-only mode and reconnected automatically for native UHD playback.
See the [test results](linux-stability.md). The Linux build installs
`vlccraft-airplay-pin` beside the sender. Preserve masked entry, leading
zeros and cancellation when integrating Windows credential storage.

## Linux 1.0.0 published on 18 December

The Linux release tag is [1.0.0](https://github.com/SoloSaftis/VLCCraft/releases/tag/1.0.0).
Read the [release test results](linux-stability.md#linux-100-release-results-18-december-2026)
before merging. Windows has no new artifact in this release.

- Exercise both Blu-ray launch paths with the episode helper installed.
  Check first and last entries, direct playback and Repeat One at title end.
- Recheck the shared Qt controls with mouse and keyboard. Unchanged Cast
  samples no longer trigger a new overlay map. Check a receiver switch,
  removed fields, pause, buffering and seeking on Windows.
- Test the FFmpeg planar audio drain with a short final block. Check
  High10/AC3 startup audio and reordered HEVC/EAC3 passthrough on Cast.
  Preserve the existing Windows GPU output and FIFO safeguards.
- Run the player timer test with the add-on session state implementation
  linked. Keep the Linux-only sender and namespace tests on Linux.
