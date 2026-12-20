# SPDX-License-Identifier: LGPL-2.1-or-later
"""Hardware test. Run with python3 verify_amd_videosr.py /path/to/libvlccraft_videosr.so."""
from ctypes import CDLL, c_int, c_void_p, c_ubyte
import statistics
import sys
import time
import zlib
import unittest

if __name__ != "__main__":
    raise unittest.SkipTest("requires explicit AMF hardware test invocation")
if len(sys.argv) < 2:
    raise SystemExit(__doc__)
lib = CDLL(sys.argv.pop(1))
benchmark = "--benchmark" in sys.argv
if benchmark:
    sys.argv.remove("--benchmark")
lib.vsr_create.argtypes = [c_int, c_int]
lib.vsr_create.restype = c_void_p
lib.vsr_scale.argtypes = [c_void_p, c_void_p, c_int, c_void_p, c_int]
lib.vsr_destroy.argtypes = [c_void_p]
lib.vsr_destroy.restype = None
# AMD bridges from 1.1.0 take any even size and 10-bit luma. NVIDIA's
# bridge and older AMD bridges stop at 1280x720 and 8-bit.
try:
    lib.vsr_create16.argtypes = [c_int, c_int, c_int]
    lib.vsr_create16.restype = c_void_p
    lib.vsr_probe_all.restype = c_int
    full = True
except AttributeError:
    full = False


class VideoSR(unittest.TestCase):
    def test_probe(self):
        self.assertEqual(lib.vsr_probe(), 0)

    def test_invalid(self):
        for dims in [(0, 576), (720, -1), (721, 576), (720, 575), (2**31-1, 2)]:
            self.assertFalse(lib.vsr_create(*dims))
        self.assertNotEqual(lib.vsr_scale(None, None, 0, None, 0), 0)
        lib.vsr_destroy(None)

    def test_moving_edges(self):
        """Alternate edge positions, polarity and flat fields on one handle."""
        w, h = 1280, 720
        handle = lib.vsr_create(w, h)
        self.assertTrue(handle)
        try:
            output = (c_ubyte * (4*w*h))()
            patterns = [(48, 192, 320), (128, 128, 640), (192, 48, 960),
                        (48, 192, 640), (192, 48, 320), (48, 192, 960)]
            # Slow and fast pans. Compare every frame against the same
            # location approached from the opposite direction.
            patterns.extend((48, 192, 640 + dx) for dx in (1, 2, 3, 4, 12, 20, 28, 36))
            signatures = {}
            overshoot = 0
            for key in patterns + list(reversed(patterns)):
                lo, hi, edge = key
                src = (bytes([lo])*edge + bytes([hi])*(w-edge))*h
                self.assertEqual(lib.vsr_scale(handle, src, w, output, 2*w), 0)
                crc = zlib.crc32(output)
                self.assertEqual(signatures.setdefault(key, crc), crc)
                row = output[2*w*h:2*w*(h+1)]
                # Check both old and new edge positions. A delayed or blended
                # frame would leave an incorrect plateau after a hard cut.
                for x in [320, 640, 960]:
                    if abs(x-edge) >= 8 or lo == hi:
                        expected = lo if x < edge else hi
                        self.assertTrue(all(abs(v-expected) <= 2
                                            for v in row[2*x-8:2*x+8]))
                self.assertAlmostEqual(row[2*edge-8], lo, delta=2)
                self.assertAlmostEqual(row[2*edge+8], hi, delta=2)
                overshoot = max(overshoot, min(lo, hi)-min(row), max(row)-max(lo, hi))
            self.assertEqual(len(set(signatures.values())), len(patterns))
            print(f"Moving-edge maximum halo: {overshoot} luma codes")
            self.assertLessEqual(overshoot, 6)
        finally:
            lib.vsr_destroy(handle)

    @unittest.skipUnless(full, "bridge without large and 10-bit support")
    def test_large_and_deep(self):
        self.assertEqual(lib.vsr_probe_all(), 0)
        for shift in (-1, 0, 6):
            self.assertFalse(lib.vsr_create16(1921, 1080, max(shift, 0)))
        self.assertFalse(lib.vsr_create16(1920, 1080, 7))
        # 10-bit 1080p with a pitch wider than the row, low-aligned samples.
        w, h, pad = 1920, 1080, 16
        handle = lib.vsr_create16(w, h, 6)
        self.assertTrue(handle)
        try:
            from array import array
            row = array("H", [100] * (w//2) + [900] * (w//2) + [0] * (pad//2)).tobytes()
            dst = (c_ubyte * (2*2*w * 2*h))()
            self.assertEqual(lib.vsr_scale(handle, row * h, 2*w + pad, dst, 4*w), 0)
            out = array("H", bytes(dst[h * 4*w:(h+1) * 4*w]))
            self.assertAlmostEqual(out[w//2], 100, delta=16)
            self.assertAlmostEqual(out[3*w//2], 900, delta=16)
            self.assertLessEqual(max(out), 1023)
        finally:
            lib.vsr_destroy(handle)

    @unittest.skipUnless(benchmark, "append --benchmark for hardware timings")
    def test_warm_latency(self):
        """Host to host time, including both transfers. No playback clock."""
        for w, h in [(720, 576), (1280, 720)] + ([(1920, 1080), (2560, 1440)] if full else []):
            handle = lib.vsr_create(w, h)
            self.assertTrue(handle)
            try:
                output = (c_ubyte * (4*w*h))()
                sources = [(bytes([a])*(w//2) + bytes([b])*(w//2))*h
                           for a, b in [(48, 192), (192, 48), (128, 128)]]
                samples = []
                for i in range(132):
                    src = sources[i % len(sources)]
                    start = time.perf_counter_ns()
                    ret = lib.vsr_scale(handle, src, w, output, 2*w)
                    elapsed = time.perf_counter_ns() - start
                    self.assertEqual(ret, 0)
                    if i >= 12:
                        samples.append(elapsed / 1e6)
                print(f"{w}x{h} warm 120 frames, median {statistics.median(samples):.3f} ms, "
                      f"p95 {sorted(samples)[113]:.3f} ms")
            finally:
                lib.vsr_destroy(handle)

    def test_alternating(self):
        for w, h in [(720, 576), (1280, 720), (720, 1280)]:
            handle = lib.vsr_create(w, h)
            self.assertTrue(handle)
            try:
                pitch, stride = w + 8, 2*w + 16
                dst = (c_ubyte * (stride * 2*h))()
                for left, right in [(32, 208), (208, 32)] * 3:
                    row = bytes([left]) * (w//2) + bytes([right]) * (w//2) + bytes(8)
                    src = row * h
                    self.assertNotEqual(lib.vsr_scale(handle, src, w-1, dst, stride), 0)
                    self.assertNotEqual(lib.vsr_scale(handle, src, pitch, dst, 2*w-1), 0)
                    self.assertEqual(lib.vsr_scale(handle, src, pitch, dst, stride), 0)
                    self.assertAlmostEqual(dst[h*stride + w//2], left, delta=32)
                    self.assertAlmostEqual(dst[h*stride + 3*w//2], right, delta=32)
                    for y in range(2*h):
                        self.assertFalse(any(dst[y*stride + 2*w:(y+1)*stride]))
            finally:
                lib.vsr_destroy(handle)


if __name__ == '__main__':
    unittest.main()
