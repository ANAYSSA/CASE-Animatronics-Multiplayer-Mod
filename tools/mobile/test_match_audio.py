from array import array
import random
import unittest

from match_audio import match


class ClipMatching(unittest.TestCase):
    def test_finds_known_clip_and_channel_gains(self):
        rng = random.Random(41)
        ref = array('f', [rng.uniform(-.2, .2) for _ in range(324)])
        left = array('f', [0]*90 + [v*.5 for v in ref] + [0]*40)
        right = array('f', [0]*90 + [v*.125 for v in ref] + [0]*40)
        result = match(ref, (left, right), 0, len(left))
        self.assertEqual(result['sample'], 90)
        self.assertAlmostEqual(result['coherence'], 1, places=4)
        self.assertAlmostEqual(result['leftMinusRightDb'], 12.041, places=3)

    def test_silent_or_short_recording_supplies_no_match(self):
        ref = array('f', [1, -1] * 20)
        silent = array('f', [0]*50)
        self.assertIsNone(match(ref, (silent, silent), 0, 50))
        with self.assertRaises(ValueError):
            match(ref, (silent, silent), 15, 54)
        with self.assertRaises(ValueError):
            match(ref, (silent, silent), 0, 39)
