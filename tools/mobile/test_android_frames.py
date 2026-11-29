import unittest

from android_frames import latency_samples, layer_name, summarize


class AndroidFrames(unittest.TestCase):
    def test_window_boundaries_and_pending_fence(self):
        raw = "16666667\n1 1000000 1\n2 11000000 2\n0 9223372036854775807 0\n0 0 0\n"
        self.assertEqual(latency_samples(raw), {1000000, 11000000})
        samples = latency_samples(raw) | {11000000, 41000000}
        result = summarize(samples)
        self.assertEqual(result["frames"], 2)
        self.assertEqual(result["averageFps"], 50)
        self.assertEqual(result["p95FrameMs"], 30)
        self.assertIsNone(summarize(set()))

    def test_selects_game_surface_only(self):
        layer = "beef SurfaceView[com.casecoop.station.multiplayer104/com.unity3d.player.CaseCoopLanActivity](BLAST)#178"
        rows = "Launcher#12\nRequestedLayerState{" + layer + " parentId=99}\n"
        self.assertEqual(layer_name(rows), layer)
        self.assertIsNone(layer_name("SurfaceView[other](BLAST)#17"))


if __name__ == '__main__':
    unittest.main()
