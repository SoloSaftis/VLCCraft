# SPDX-License-Identifier: LGPL-2.1-or-later
"""Hardware test. Run with python3 verify_amd_videosr.py /path/to/libvlccraft_videosr.so."""
from ctypes import CDLL, c_int, c_void_p, c_ubyte
import sys
import unittest

if __name__ != "__main__":
    raise unittest.SkipTest("requires explicit AMF hardware test invocation")
if len(sys.argv) < 2:
    raise SystemExit(__doc__)
lib = CDLL(sys.argv.pop(1))
lib.vsr_create.argtypes = [c_int, c_int]
lib.vsr_create.restype = c_void_p
lib.vsr_scale.argtypes = [c_void_p, c_void_p, c_int, c_void_p, c_int]
lib.vsr_destroy.argtypes = [c_void_p]
lib.vsr_destroy.restype = None


class VideoSR(unittest.TestCase):
    def test_probe(self):
        self.assertEqual(lib.vsr_probe(), 0)

    def test_invalid(self):
        for dims in [(0, 576), (720, -1), (721, 576), (720, 575), (2**31-1, 2)]:
            self.assertFalse(lib.vsr_create(*dims))
        self.assertNotEqual(lib.vsr_scale(None, None, 0, None, 0), 0)
        lib.vsr_destroy(None)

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
