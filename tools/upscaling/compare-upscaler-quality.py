# SPDX-License-Identifier: LGPL-2.1-or-later
"""Compare the Linux upscalers on real video against a higher-resolution reference.

python3 -I tools/upscaling/compare-upscaler-quality.py --video FILM --tool ./upscale-luma-frames
    [--amd ~/.local/lib/vlccraft/videosr/libvlccraft_videosr.so]
    [--frames 12] [--keep DIR]

Takes luma frames spread over the film, shrinks each to half size (area
average, like a lower-resolution master), doubles it again with every
engine and compares the result with the original frame:

  PSNR   higher is closer to the original (dB)
  SSIM   higher is closer in structure (1 = identical)
  (with --crf the half-size frames are also H.264 compressed first)
  detail mean gradient of the result divided by that of the original:
         below 1 is softer, above 1 sharper than the original

Engines: standard (libplacebo's ordinary scaler, what the player shows
without AI), LiveActionSR Balanced and Quality (upscale-luma-frames.c, the
player's shaders) and AMD VideoSR (the bridge the player loads), all on
luma only. Use a source at least twice the size you care about: a 4K
film tests 1080p input, a 1080p film tests 540p input. Frames stay in a
temporary folder unless --keep is given; keep them private.
"""
import argparse
import ctypes
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np


def run(args, **kw):
    return subprocess.run(args, check=True, capture_output=True, **kw)


def probe(video):
    out = run(['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries',
               'stream=width,height:format=duration', '-of', 'json', str(video)]).stdout
    info = json.loads(out)
    s = info['streams'][0]
    return s['width'], s['height'], float(info['format']['duration'])


def grab(video, t, w, h):
    """One luma plane, bytes unchanged (limited range)."""
    raw = run(['ffmpeg', '-v', 'error', '-ss', f'{t:.3f}', '-i', str(video), '-frames:v', '1',
               '-vf', 'extractplanes=y', '-f', 'rawvideo', '-pix_fmt', 'gray', '-']).stdout
    return np.frombuffer(raw, np.uint8)[:w*h].reshape(h, w) if len(raw) >= w*h else None


def shrink(frames, w, h):
    raw = run(['ffmpeg', '-v', 'error', '-f', 'rawvideo', '-pix_fmt', 'gray', '-s', f'{w}x{h}',
               '-i', '-', '-vf', f'scale={w//2}:{h//2}:flags=area', '-f', 'rawvideo',
               '-pix_fmt', 'gray', '-'], input=b''.join(f.tobytes() for f in frames)).stdout
    return np.frombuffer(raw, np.uint8).reshape(len(frames), h//2, w//2)


def compress(low, crf):
    """H.264 round trip of the half-size frames, like a low-resolution stream."""
    n, h, w = low.shape
    with tempfile.TemporaryDirectory() as d:
        mp4 = Path(d, 'low.mp4')
        run(['ffmpeg', '-v', 'error', '-f', 'rawvideo', '-pix_fmt', 'gray', '-s', f'{w}x{h}', '-r', '24',
             '-i', '-', '-c:v', 'libx264', '-preset', 'medium', '-crf', str(crf), '-pix_fmt', 'gray',
             str(mp4)], input=low.tobytes())
        raw = run(['ffmpeg', '-v', 'error', '-i', str(mp4), '-vf', 'extractplanes=y',
                   '-f', 'rawvideo', '-pix_fmt', 'gray', '-']).stdout
    return np.frombuffer(raw, np.uint8).reshape(n, h, w)


def placebo(tool, mode, low, tmp):
    src, dst = tmp / f'low.y', tmp / f'{mode}.y'
    src.write_bytes(low.tobytes())
    n, h, w = low.shape
    run([str(tool), mode, str(w), str(h), str(src), str(dst)])
    return np.frombuffer(dst.read_bytes(), np.uint8).reshape(n, 2*h, 2*w)


def amd(library, low):
    lib = ctypes.CDLL(str(library))
    lib.vsr_create.argtypes = [ctypes.c_int, ctypes.c_int]
    lib.vsr_create.restype = ctypes.c_void_p
    lib.vsr_scale.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_int]
    lib.vsr_destroy.argtypes = [ctypes.c_void_p]
    n, h, w = low.shape
    handle = lib.vsr_create(w, h)
    if not handle:
        raise SystemExit(f'AMD VideoSR refused {w}x{h} (an older bridge stops at 1280x720)')
    out = np.empty((n, 2*h, 2*w), np.uint8)
    try:
        for i in range(n):
            frame = np.ascontiguousarray(low[i])
            if lib.vsr_scale(handle, frame.ctypes.data, w, out[i].ctypes.data, 2*w):
                raise SystemExit('AMD VideoSR failed on a frame')
    finally:
        lib.vsr_destroy(handle)
    return out


def psnr(a, b):
    mse = np.mean((a.astype(np.float64) - b) ** 2)
    return 99.0 if mse == 0 else 10 * np.log10(255 ** 2 / mse)


def ssim(ref, out):
    """ffmpeg's SSIM over all frames ("All:")."""
    n, h, w = ref.shape
    with tempfile.TemporaryDirectory() as d:
        a, b = Path(d, 'a.y'), Path(d, 'b.y')
        a.write_bytes(ref.tobytes()); b.write_bytes(out.tobytes())
        fmt = ['-f', 'rawvideo', '-pix_fmt', 'gray', '-s', f'{w}x{h}']
        err = subprocess.run(['ffmpeg', '-hide_banner', *fmt, '-i', str(b), *fmt, '-i', str(a),
                              '-lavfi', 'ssim', '-f', 'null', '-'], capture_output=True, text=True).stderr
    m = re.search(r'All:([0-9.]+)', err)
    return float(m.group(1)) if m else float('nan')


def detail(a):
    a = a.astype(np.float32)
    return np.mean(np.abs(np.diff(a, axis=1))) + np.mean(np.abs(np.diff(a, axis=2)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--video', required=True, type=Path)
    ap.add_argument('--tool', required=True, type=Path, help='built upscale-luma-frames')
    ap.add_argument('--amd', type=Path, help='libvlccraft_videosr.so')
    ap.add_argument('--frames', type=int, default=12)
    ap.add_argument('--crf', type=int, help='also compress the half-size frames with H.264 at this CRF (e.g. 23)')
    ap.add_argument('--keep', type=Path, help='keep frames and results as PNG here (private)')
    ap.add_argument('--json', action='store_true', help='print the results as JSON')
    a = ap.parse_args()
    a.tool = a.tool.resolve()

    W, H, duration = probe(a.video)
    w, h = W - W % 4, H - H % 4  # half size must stay even for AMD
    # Sample five times as many positions and keep the most detailed frames:
    # dark, faded and out-of-focus pictures look alike after any scaler.
    candidates = []
    for i in range(a.frames * 5):
        f = grab(a.video, duration * (0.05 + 0.9 * i / (a.frames * 5)), W, H)
        if f is not None:
            f = np.ascontiguousarray(f[:h, :w])
            candidates.append((detail(f[None]), f))
    candidates.sort(key=lambda c: -c[0])
    frames = [f for _, f in candidates[:a.frames]]
    if len(frames) < 2:
        raise SystemExit('not enough frames')
    ref = np.stack(frames)
    low = shrink(frames, w, h)
    if a.crf is not None:
        # Encoded as gray (4:0:0) so the luma levels stay exact.
        low = compress(low, a.crf)

    results = {}
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        engines = {m: placebo(a.tool, m, low, tmp) for m in ('standard', 'balanced', 'quality')}
    if a.amd:
        engines['amd'] = amd(a.amd, low)
    names = {'standard': 'Standard scaling', 'balanced': 'LiveActionSR Balanced',
             'quality': 'LiveActionSR Quality', 'amd': 'AMD VideoSR'}
    ref_detail = detail(ref)
    for key, out in engines.items():
        results[key] = {
            'engine': names[key],
            'psnr': round(float(np.mean([psnr(r, o) for r, o in zip(ref, out)])), 2),
            'ssim': round(ssim(ref, out), 4),
            'detail': round(float(detail(out) / ref_detail), 3),
        }
    if a.keep:
        a.keep.mkdir(parents=True, exist_ok=True)
        for key, out in [('original', ref)] + list(engines.items()):
            n, hh, ww = out.shape
            run(['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'gray', '-s', f'{ww}x{hh}',
                 '-i', '-', str(a.keep / f'{key}-%02d.png')], input=out.tobytes())

    summary = {'source': f'{W}x{H}', 'crf': a.crf, 'input': f'{w//2}x{h//2}', 'output': f'{w}x{h}',
               'frames': len(frames), 'sampled': len(candidates), 'results': list(results.values())}
    if a.json:
        print(json.dumps(summary, indent=1))
        return
    print(f"{len(frames)} most detailed of {len(candidates)} frames, {w//2}x{h//2} -> {w}x{h}, compared with the {W}x{H} original" + (f", input H.264 CRF {a.crf}" if a.crf is not None else ""))
    print(f"{'Engine':24} {'PSNR dB':>8} {'SSIM':>7} {'detail':>7}")
    for r in results.values():
        print(f"{r['engine']:24} {r['psnr']:8.2f} {r['ssim']:7.4f} {r['detail']:7.3f}")


if __name__ == '__main__':
    sys.exit(main())
