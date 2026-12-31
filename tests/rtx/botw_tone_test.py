"""Packed Vulkan samples from the BOTW tone probe."""
import math
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/lab'))
from botw_tone import compare, rgb, report


class ToneProbe(unittest.TestCase):
    def test_channels(self):
        self.assertEqual(rgb(0), (0, 0, 0))
        self.assertEqual(rgb(15 << 6 | 16 << 17 | 17 << 27), (1, 2, 4))
        self.assertEqual(rgb(1 | 1 << 11 | 1 << 22), (2**-20, 2**-20, 2**-19))
        self.assertEqual(rgb(31 << 6)[0], math.inf)
        self.assertTrue(math.isnan(rgb(1023 << 22)[2]))

    def test_fire(self):
        color = (1023, 429, 0)
        self.assertEqual(compare((6.9375, .6875, .1484375), color), (159, 278.1))
        self.assertEqual(compare((47, .59375, .12109375), color), (159, 452))
        self.assertEqual(compare((10, 10, 10), (0, 0, 0)), (0, 0))
        self.assertEqual(compare((10, 10, 10), (1023,)*3), (1000, 1000))

    def test_truncated(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / 'tone.bin'
            p.write_bytes(struct.pack('<10I', 1, 1, 1, 122, 4, 4, 122, 4, 4, 64))
            with self.assertRaisesRegex(ValueError, 'Incomplete'):
                report(p, None, 1)


if __name__ == '__main__':
    unittest.main()
