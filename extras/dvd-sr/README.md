# Low-resolution video playback

Use **AI & MCP → DVD video upscaling** or **Upscale other video (source ≤ 720p)**. Both start off. The Disc menu shares the DVD setting. Existing on/off preferences survive upgrades. DVD film mode is separate and takes effect on the next open on Windows.

Windows uses one method for both source switches. **Automatic GPU upscaling** tries Intel VSR, RTX VSR or AMD AMF VideoSR on the active video adapter with compatible NV12 input. AMD needs an AMF-enabled build and runtime. If native processing is unavailable, the Direct3D compute shader uses LiveActionSR Balanced. Choose **LiveActionSR Balanced** or **LiveActionSR Quality** to use the selected network directly on Windows. Quality uses 32 channels versus 16 for Balanced and can exceed the frame budget, especially for 720p. The badge reports standard scaling if the deadline guard trips. Linux libplacebo supports both original models on compute-capable GPUs. Automatic chooses Quality at frame intervals of 33 ms or longer and Balanced for faster or unknown rates. Explicit Quality never substitutes Balanced. A failed hook or sustained overload returns to standard scaling and the badge marks fallback. Switching modes permits a retry. Custom shaders take priority.

Only one enhancement engine processes a frame. The original synthetic model is retired. LiveActionSR runs seven convolutions and reconstructs four luma samples per source pixel. Chroma uses normal scaling. Decoded luma can differ from the training color matrix and range. Playback quality reports the engine and intermediate dimensions. On Windows and Linux the badge shows source and fitted video area even when enhanced scaling falls back to standard scaling. A 1280×720 source can pass through a 2560×1440 LiveActionSR step and fill a 3840×2160 display. The fitted area can be smaller in a window or when aspect ratios differ. The Screen row describes the monitor, not the model output.

The controls target enlarged SDR video below 8K, including portrait, local files and streams. NVIDIA VideoSR on Linux stops at 1280×720. Menus, HDR and unsupported formats retain normal playback. On Linux, LiveActionSR requires uncropped 8-bit or 10-bit I420, YV12, NV12 or P010 and compute support; the AMD VideoSR bridge also takes cropped video of any size. On Windows ordinary scaling continues during background shader compilation. At least four frames over 3 ms late in each of two consecutive 25-frame windows disable enhancement until reset. On Windows the guard also detects three consecutive timestamp gaps over 1.5 frame intervals when rendering takes longer than one frame. Gaps of 250 ms or more reset the count. These checks measure render timing and source intervals, not final scanout.

## Enable AMD VideoSR on Linux

This optional integration uses the Vulkan HQScaler from the
[AMD Linux AMF runtime](https://github.com/GPUOpen-LibrariesAndSDKs/AMF/wiki/Driver-Linux).
The RX 9070 XT test used AMF 26.20.618-1 with 1.5.3 headers and Mesa RADV.
Supply an extracted licensed runtime and matching headers. The installer
needs a C++17 compiler, Python 3 and GNU coreutils with mv --exchange for
updates. Run from the repository root as the player user.

    AMF_INCLUDE=/path/to/usr/include \
    AMF_LIB=/path/to/opt/amf/lib/x86_64-linux-gnu \
        bash extras/dvd-sr/install-amd-videosr.sh

The installer builds the bridge, tests alternating 8-bit frames up to
2560×1440 and 10-bit 1080p frames, and writes a verified copy under
`~/.local/lib/vlccraft/videosr`. The application package excludes the
runtime. Restart the player. **Automatic** then uses AMD VideoSR for every
video it can take and LiveActionSR for the rest, as Windows does with the
driver upscalers. **AI & MCP → Preferred AI mode → AMD VideoSR 1.0** uses
AMD VideoSR only. Enlarge the picture to see the active engine. To disable
the integration, quit the player and move the videosr directory outside
that path.

The bridge processes luma at twice the source dimensions with neutral
chroma. Libplacebo scales the original chroma, applies any crop, composites
subtitles and fits the image to the output. Host copies are included in
playback timings: on an RX 9070 a 1080p frame takes about 2 ms and a 1440p
frame about 4 ms. The bridge takes even-sized SDR video of any size below
8K with host-accessible 8-bit or 10-bit (I420 10-bit or P010) luma, cropped
or not. Leave direct VA surface import off. In Automatic, a video the
bridge cannot take uses LiveActionSR; in AMD-only mode, unsupported frames,
runtime failure or repeated missed deadlines retain standard scaling.
Switch modes to retry. Bridges installed before 1.1.0 stay limited to
8-bit video up to 1280×720 until the installer runs again. No AMD driver
libraries are linked into the main executable.

To check whether AMD's runtime on this PC offers VideoSR without starting
the player, build and run
[`tools/upscaling/check-amd-videosr-support.cpp`](../../tools/README.md#upscaling-linux).
The same folder has tools that compare picture quality of the Linux upscalers
and measure their timing.

## Intel acceleration on Windows

With Khronos OpenCL headers available at build time, Quality probes the D3D11 device for Intel subgroup matrix support. OpenCL is loaded dynamically from System32. Unsupported hardware or driver initialization failures retain the Direct3D Quality shader. Look for "LiveActionSR Quality Intel XMX active" in the log and verify that no subsequent fallback occurred.

On the Intel matrix path, full 720p frames (including portrait) start with ordinary scaling while the renderer and controls settle. The badge reports preparation. Quality can activate six seconds after the video output is created, or later if compilation is still running. Short clips can finish before activation. The delay does not apply to DVD resolution. Record the active interval separately from preparation and any fallback.

For hardware-decoded NV12 above 50 fps, the Windows renderer can prepare up to eight future pictures on an independent D3D11 device on the same Intel adapter. At 60 fps, filling the queue takes about 133 ms during startup. Eight 720p input and float output pairs use about 123 MiB before driver overhead. The decoder keeps its normal presentation order. Each result is matched to the held picture before use. Missing or mismatched predictions drain the queue and run the same Quality network synchronously. The deadline guard remains enabled. Check for "Quality lookahead enabled" and then the active Quality badge in the log.

The kernels process 40 rows at a time. Each successive layer trails by one row so the next band's border is available without recomputing pixels. Two buffers retain 56 rows each, reducing 1280×720 feature storage from 112.5 MiB to 8.75 MiB. Kernel arguments stay bound across bands. The optional OpenCL priority hint applies only to the model queue.

The matrix kernels keep all seven layers and the original 32-channel weights. They use half precision for the matrix inputs and float accumulation. Half conversion can change rounding. The shared surfaces remain on the GPU. Input must be NV12 or planar 8-bit luma with an even height and a visible width divisible by 16. Check both 720×576 with 736-pixel decoder allocation and 1280×720. Measure actual playback separately from standalone throughput. The timing guard remains enabled.

## Weights

[PianoNic LiveActionSR Balanced](https://huggingface.co/PianoNic/LiveActionSR-2x/blob/323758788f666034f36e1d7e6628db7816e31ef3/balanced.json) and [Quality](https://huggingface.co/PianoNic/LiveActionSR-2x/blob/323758788f666034f36e1d7e6628db7816e31ef3/quality.json) are MIT licensed. See LICENSE.LiveActionSR and NOTICE.md. To regenerate the shared constants, download those files and run `python3 extras/dvd-sr/convert.py balanced.json` and `python3 extras/dvd-sr/convert.py quality.json` from the repository root. The converter verifies SHA-256 before writing. Playback needs no Python or model downloads.

## Direct surface import on Linux

On a Linux build with libva and libplacebo 7, set VLCCRAFT_VA_DMABUF=1
for one player launch to test direct VA surface import. Look for
`VA-API DMA-BUF import active` and check for later fallback. If a driver
rejects export or a layout is unsupported after negotiation, the renderer
tries VAImage upload. Leave the variable unset to use normal conversion.
