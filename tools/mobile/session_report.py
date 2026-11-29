"""Summarize one handset's CASE metrics stream from one run (ADB or Xcode console)."""
import argparse
import json
import math
from collections import defaultdict
from pathlib import Path


def role_summary(windows):
    seconds = sum(row["durationSec"] for row in windows)
    frames = sum(row["frames"] for row in windows)
    tx = rx = duration = 0
    for previous, current in zip(windows, windows[1:]):
        before, after = previous["transport"], current["transport"]
        sent = after["txBytes"] - before["txBytes"]
        received = after["rxBytes"] - before["rxBytes"]
        # The counters aggregate live peers. Compare samples from a stable
        # roster only, and exclude the first sample across a session reset.
        if (sent < 0 or received < 0 or current["worldRevision"] < previous["worldRevision"]
                or current["_sequence"] != previous["_sequence"] + 1
                or set(previous.get("playerStory", {})) != set(current.get("playerStory", {}))):
            continue
        tx += sent
        rx += received
        duration += current["durationSec"]
    return {
        "windows": len(windows),
        "seconds": seconds,
        "fps": frames / seconds,
        "storyMismatchWindows": sum(row["story"] != row["hostStory"] for row in windows),
        "trafficWindowSeconds": duration,
        "txBytesPerSecond": tx / duration if duration else None,
        "rxBytesPerSecond": rx / duration if duration else None,
    }


def metric_records(lines):
    """Yield JSON samples or an empty string for a missing part in one process log."""
    pending = None
    parts = []
    for line in lines:
        line = line.rstrip("\r\n")
        _, whole, payload = line.partition("CASE metrics ")
        if whole:
            if pending:
                yield ""
                pending, parts = None, []
            yield payload
            continue
        _, found, fragment = line.partition("CASE metrics-part ")
        if not found:
            continue
        try:
            sample, index, payload = fragment.split(" ", 2)
            part, count = map(int, index.split("/"))
            if not sample.isdecimal() or not 1 <= part <= count <= 64:
                raise ValueError
        except ValueError:
            yield ""
            pending, parts = None, []
            continue
        key = (sample, count)
        if pending != key:
            if pending:
                yield ""
            pending, parts = key, []
        # Track missing/interleaved chunks until the sample's end, then discard.
        if part == len(parts) + 1:
            parts.append(payload)
        if part == count:
            yield "".join(parts) if len(parts) == count else ""
            pending, parts = None, []
    if pending:
        yield ""


def summarize(lines):
    roles = defaultdict(list)
    invalid = 0
    sequence = 0
    for raw in metric_records(lines):
        sequence += 1
        try:
            row = json.loads(raw)
            if (row["role"] not in ("host", "guest") or not math.isfinite(row["durationSec"])
                    or row["durationSec"] <= 0):
                raise ValueError("invalid sampling window")
            for key in ("frames", "story", "hostStory", "worldRevision"):
                if type(row[key]) is not int:
                    raise ValueError("invalid game counter")
            for key in ("txBytes", "rxBytes"):
                if type(row["transport"][key]) is not int or row["transport"][key] < 0:
                    raise ValueError("invalid traffic counter")
            row["_sequence"] = sequence
            roles[row["role"]].append(row)
        except (KeyError, TypeError, ValueError):
            invalid += 1
    return {"invalidSamples": invalid, "roles": {
        role: role_summary(windows) for role, windows in roles.items()
    }}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    with args.log.open(errors="replace") as stream:
        print(json.dumps(summarize(stream), indent=2))
