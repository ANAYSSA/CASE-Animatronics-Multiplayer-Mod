import math
import struct
import unittest
import wave
from io import BytesIO

from spatial_audio import levels, summarize


def recording(channels, frames):
    data = BytesIO()
    with wave.open(data, "wb") as stream:
        stream.setparams((channels, 2, 1000, 0, "NONE", ""))
        stream.writeframes(b"".join(struct.pack("<" + "h" * channels, *frame) for frame in frames))
    data.seek(0)
    return wave.open(data, "rb")


class StereoMeasurement(unittest.TestCase):
    def test_window_and_background_subtraction(self):
        # Orthogonal ambient and event over these two samples makes the powers add.
        frames = [(100, 100), (100, 100), (2100, 1100), (-1900, -900),
                  (1100, 2100), (-900, -1900)]
        with recording(2, frames) as wav:
            idle = levels(wav, 0, .002)
            left = summarize(levels(wav, .002, .004), idle)
            right = summarize(levels(wav, .004, .006), idle)
        expected = 20 * math.log10(2)
        self.assertAlmostEqual(left["leftMinusRightDb"], expected, places=2)
        self.assertAlmostEqual(right["leftMinusRightDb"], -expected, places=2)

    def test_silence_or_only_ambient_is_inconclusive(self):
        with recording(2, [(0, 0), (0, 0), (100, 100), (100, 100)]) as wav:
            silent = levels(wav, 0, .002)
            ambient = levels(wav, .002, .004)
        self.assertIsNone(summarize(silent, silent)["eventDbfs"])
        self.assertIsNone(summarize(ambient, ambient)["leftMinusRightDb"])

    def test_reject_mono_and_partial_window(self):
        with recording(1, [(20,), (20,)]) as mono, recording(2, [(20, 30), (20, 30)]) as stereo:
            with self.assertRaises(ValueError):
                levels(mono, 0, .002)
            for start, end in [(0, .003), (.001, .001), (-1, .001), (float("nan"), .001)]:
                with self.assertRaises(ValueError):
                    levels(stereo, start, end)
