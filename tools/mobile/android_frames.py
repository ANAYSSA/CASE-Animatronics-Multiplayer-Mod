"""Measure presented frames on the CASE Unity SurfaceView of one physical USB Android device."""
import argparse
import json
import math
import re
import shlex
import statistics
import subprocess
import time

PACKAGE = "com.casecoop.station.multiplayer104"


def layer_name(text):
    for line in text.splitlines():
        if "SurfaceView[" + PACKAGE + "/" not in line or "(BLAST)" not in line:
            continue
        layer = line.strip().removeprefix("RequestedLayerState{").split(" parentId=", 1)[0]
        if not layer.startswith("Background for "):
            return layer.rstrip("}")
    return None


def latency_samples(text):
    times = set()
    for line in text.splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[1].isdigit():
            actual = int(fields[1])
            if 0 < actual < 2**63 - 1:
                times.add(actual)
    return times


def summarize(presents):
    times = sorted(presents)
    if len(times) < 2:
        return None
    intervals = sorted((end - start) / 1e6 for start, end in zip(times, times[1:]))
    return {
        "frames": len(intervals),
        "seconds": (times[-1] - times[0]) / 1e9,
        "averageFps": 1000 / statistics.mean(intervals),
        "p50FrameMs": statistics.median(intervals),
        "p95FrameMs": intervals[math.ceil(0.95 * len(intervals)) - 1],
        "maxFrameMs": intervals[-1],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--seconds", type=int, default=30)
    args = parser.parse_args()
    if args.seconds < 2:
        parser.error("The capture must cover at least two seconds")

    def shell(*words):
        return subprocess.check_output([args.adb, "-d", "shell", shlex.join(words)], text=True, timeout=12)

    def game_layer():
        return layer_name(shell("dumpsys", "SurfaceFlinger", "--list"))

    pid = shell("pidof", PACKAGE).strip()
    layer = game_layer()
    if not pid or not layer:
        raise SystemExit("Open CASE Co-op on the USB phone first")
    def current():
        return latency_samples(shell("dumpsys", "SurfaceFlinger", "--latency", layer))

    lower = max(current(), default=0)
    presents = set()
    deadline = time.monotonic() + args.seconds
    while time.monotonic() < deadline:
        time.sleep(min(0.5, max(0, deadline - time.monotonic())))
        presents.update(stamp for stamp in current() if stamp > lower)
    if shell("pidof", PACKAGE).strip() != pid or game_layer() != layer:
        raise SystemExit("The app or game surface changed during capture")
    stats = summarize(presents)
    if stats is None:
        raise SystemExit("No game frames presented during capture")
    stats["coverage"] = stats["seconds"] / args.seconds
    memory = shell("dumpsys", "meminfo", PACKAGE)
    for name, key in (("TOTAL PSS", "pssKiB"), ("TOTAL RSS", "rssKiB")):
        match = re.search(r"\b" + name + r":\s*(\d+)", memory)
        if match:
            stats[key] = int(match[1])
    print(json.dumps(stats, indent=2))


if __name__ == "__main__":
    main()
