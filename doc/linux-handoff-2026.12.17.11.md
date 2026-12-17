# Linux handoff for VLCCraft 2026.12.17.11

Windows code commit `2a032d251b0` builds on `cb0b4ed152d` (.10). The [previous handoff](linux-handoff-2026.12.17.10.md) still covers disc playback, MCP, the badge contract and Linux test commands. This update supersedes its Windows stream results. Linux work was already underway locally and was unpublished at handoff.

## Integrate without losing Linux progress

1. Inspect the local changes before updating. These checks leave the working tree in place.

~~~sh
git status --short --branch
git fetch origin --tags
git log --oneline --left-right HEAD...origin/master
git diff --stat vlccraft-2026.12.17.10..vlccraft-2026.12.17.11
git diff vlccraft-2026.12.17.10..vlccraft-2026.12.17.11 -- include/vlc_picture_fifo.h src/misc/picture_fifo.c src/video_output/video_output.c extras/dvd-sr
~~~

2. Preserve local commits, edits and untracked files. If the Linux tree is busy, inspect the tag with git show and continue the current task. Once changes are safely recorded, fast-forward when possible or merge origin/master into the Linux work branch if histories diverge. Resolve overlapping edits deliberately. Avoid resets, forced pushes and replacing whole shared files.
3. The three shared C files above add a Windows-only FIFO peek and a scoped picture reference around display preparation. Preserve these guards. Check for overlap with any Linux scheduling changes. The libplacebo renderer, Qt, MCP, model weights and disc paths are unchanged by this delta.

## Windows results to compare

Intel Arc 140T, D3D11VA, audio, both displays active, 2560×1600 laptop panel with a 2560×1440 fitted image. Each session lasted about 32 seconds including roughly six seconds of ordinary scaling during startup. The logs confirmed Intel XMX Quality active and no subsequent fallback. Both exited cleanly. These short MCP measurements do not establish sustained performance or physical scanout timing.

| Source | fps | Displayed | Late | Dropped | Audio lost |
|---|---:|---:|---:|---:|---:|
| [Big Buck Bunny fixed 720p HLS](https://test-streams.mux.dev/x36xhzz/url_0/193039199_mp4_h264_aac_hd_7.m3u8) | 60 | 1884 | 0 | 0 | 0 |
| [Sintel 720p HTTPS](https://download.blender.org/durian/trailer/sintel_trailer-720p.mp4) | 24 | 755 | 0 | 0 | 0 |

The standalone 720p Intel model took 10.41–12.69 ms per frame across two texture views. Mean absolute normalized luma error was 0.00010909 and peak 0.00090116 against the D3D11 reference. These figures exclude the full playback pipeline.

## What to transfer to AMD Vulkan

- Review the current Linux implementation first. Keep completed work. Use [the model notes](../extras/dvd-sr/README.md) and the original seven layers and 32 channels for Quality. Verify actual Radeon hardware decoding, GPU-local image sharing, shader selection and output dimensions. Preserve SDR eligibility, HDR bypass and explicit shader priority.
- Windows reuses weights across adjacent pixels and processes 40-row bands with six pending border rows. Two 56-row scratch buffers use 8.75 MiB at 720p. Validate tiny final bands, padded decoder textures and edge pixels against a reference. Profile Radeon subgroup widths and capabilities before choosing tile sizes.
- At 60 fps the whole pipeline has 16.67 ms. The major remaining Windows bottleneck after kernel optimization was waiting for decoder and renderer work during interop. Windows isolates compute on the same adapter and uses fenced copies of up to eight future NV12 pictures above 50 fps. These input/output pairs cost about 123 MiB extra at 720p. Profile Vulkan synchronization and memory before choosing a queue depth. Never reorder the decoder FIFO. Match each result to its picture, drain stale work on discontinuities and bound shutdown.
- Test alternating textured and flat frames through every slot, then reverse their order and repeat. Check seek, resize, pause, exit and device changes. Log active Quality duration separately from startup, fallback and shutdown. Keep the deadline guard enabled. Compare off, Balanced and Quality on both streams. Run at least two minutes on the long HLS source and the full short trailer. Record late, dropped and audio losses alongside renderer logs. Document remaining Linux gaps and the tested GPU and driver.
