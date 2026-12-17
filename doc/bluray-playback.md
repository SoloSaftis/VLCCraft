# Blu-ray playback handoff

## Linux verification

Start with a clean checkout of the release tag or a fast-forward of master.
Preserve any unpushed work on the Linux PC. Follow the
[Arch Linux and CachyOS build](../README.md#building-on-arch-linux--cachyos)
with libbluray enabled, a compatible JVM and the BD-J JARs matching libbluray.
Use a disc that the local installation can already read. Check the drive
device and permissions first. For a drive at /dev/sr0, run from the build tree
under Wayland with HDR enabled on the playback display.

```sh
umask 077
logdir=$(mktemp -d) || exit 1
./vlccraft --no-one-instance --hw-dec --audio --bluray-menu \
  --disc-caching=3000 --vout=pl,any -vvvv bluray:///dev/sr0 \
  >"$logdir/player.log" 2>&1
result=$?
printf 'Exit %s, log directory %s\n' "$result" "$logdir"
grep -Ei 'BD-J|truehd|mlpa|vaapi|vdpau|nvdec|placebo|vulkan|picture displayed late|too late to be displayed|dropping frame' "$logdir/player.log"
```

1. Open the Java menu and start the feature. Confirm the actual hardware
   decoder and renderer in the log. Check for fallback to software or SDR.
   Verify PQ and BT.2020 at the renderer and check the physical output separately.
2. Confirm TrueHD 7.1 selection and inspect the active audio sink and channel
   layout. Check explicit AC-3 and language overrides on a second open.
3. Measure menu and feature separately. Compare windowed and fullscreen with
   both displays active. Avoid desktop capture during the baseline. Record
   the GPU, driver, compositor, both rates, playback duration and exit status.
   Count displayed-late pictures, late drops and decoder messages separately.
   Keep normal frame dropping enabled.
4. Test seeking, changing chapters, returning to the menu, closing during
   buffering and reopening the drive. Check for lingering player processes,
   JVM timeouts, exhausted surfaces or hangs. Repeat with a longer title and
   a local HDR file to distinguish disc access from rendering problems.

The shared changes in src/input/es_out.c handle a late-arriving same-language
TrueHD track during Blu-ray startup and fence off packets during drain.
src/input/decoder.c releases queued pictures before joining the decoder.
Exercise both paths on Linux and check ordinary files and playlists too.
The Windows DXGI and Intel D3D11 synchronization code is platform-specific.
Measure the actual Linux presentation path before changing it.

## Windows reference

On Windows 11 with Intel Arc 140T, a 23.976 fps UHD disc and both screens in
HDR, the same episode had zero late pictures and zero drops at both 60/240 Hz
and 240/240 Hz in short windowed tests. A 4K fullscreen run at 240/240 Hz
requested quit 70 seconds after activating the Java menu entry. It had zero
episode timing errors and two displayed-late intro pictures (0 and 2 ms).
The player decoded TrueHD to eight-channel 48 kHz PCM via WASAPI. Exit was
zero and libbluray released the disc, though Java reported Xlet shutdown
timeouts. These samples do not establish full-title reliability or Linux results.

Use a new private verbose log per run with the Windows platform compositor,
Direct3D 11, automatic HDR, hardware decoding, audio and Blu-ray menus enabled.
Close normally and check the process exit separately. Run from the source root.

```powershell
./extras/package/release/test-windows-bluray.ps1 -Log .\disc.log -RequireNoDrops
```

The check targets Intel P010 and a disc that introduces its TrueHD track
after the Java menu. Use -RequireSmoothPlayback for the stricter check that
also rejects late displays during the intro and requires DXGI pacing evidence.
Keep raw logs private since they can include local paths and media information.
