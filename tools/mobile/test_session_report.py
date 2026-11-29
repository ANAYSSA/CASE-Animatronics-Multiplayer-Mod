import json
import unittest

from session_report import metric_records, summarize


class SessionReport(unittest.TestCase):
    def test_separates_roles_and_excludes_truncated_samples(self):
        def line(role, duration, frames, tx):
            data = dict(role=role, story=2, hostStory=2, durationSec=duration,
                        frames=frames, networkTickHz=10, worldRevision=tx,
                        transport=dict(txBytes=tx, rxBytes=tx * 2))
            return "CASE metrics " + json.dumps(data)

        result = summarize([line("guest", 5, 150, 10), "CASE metrics {",
                            line("host", 5, 150, 10), line("host", 2, 40, 110)])
        self.assertEqual(result["invalidSamples"], 1)
        host = result["roles"]["host"]
        self.assertAlmostEqual(host["fps"], 190 / 7)
        self.assertEqual(host["txBytesPerSecond"], 50)
        self.assertIsNone(result["roles"]["guest"]["txBytesPerSecond"])

    def test_reassembles_logcat_fragments_and_reports_an_incomplete_record(self):
        lines = ["CASE metrics-part 31 1/2 {", "other output", "CASE metrics-part 31 2/2 }",
                 "CASE metrics-part 32 1/3 a", "CASE metrics-part 32 3/3 c", "CASE metrics {}"]
        self.assertEqual(list(metric_records(lines)), ["{}", "", "{}"])

    def test_handles_transport_reset_and_visible_mismatch(self):
        def line(revision, tx, story):
            return "CASE metrics " + json.dumps(dict(
                role="guest", durationSec=5, frames=100, worldRevision=revision,
                story=story, hostStory=3, station=dict(mismatches=0),
                transport=dict(txBytes=tx, rxBytes=0)))
        role = summarize([line(20, 700, 2), line(1, 10, 3)])["roles"]["guest"]
        self.assertIsNone(role["txBytesPerSecond"])
        self.assertEqual(role["storyMismatchWindows"], 1)
