"""Identify a known clip in a short window of a device's stereo recording.

Example: python3 match_audio.py phone.wav original-step.wav --window 49.8 51.2
Use a second quiet window as a negative control. Coherence describes waveform
agreement; spectral overlap from music or other effects can also create a peak.
Requires ffprobe and ffmpeg. All processing runs on the local QA computer.
"""
import argparse
from array import array
import json
import math
import subprocess
import sys

from spatial_audio import db

RATE = 8000


def dot(a, b):
    if hasattr(math, "sumprod"):
        return math.sumprod(a, b)
    return sum(x*y for x, y in zip(a, b))


def decode(path, stereo_required):
    stream = subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "a:0",
                                      "-show_entries", "stream=channels", "-of", "csv=p=0", path], text=True)
    channels = int(stream.strip())
    if channels not in (1, 2) or (stereo_required and channels != 2):
        raise ValueError(f"{path} has {channels} channels; expected " +
                         ("stereo" if stereo_required else "mono or stereo"))
    raw = subprocess.check_output(["ffmpeg", "-v", "error", "-i", path, "-map", "0:a:0", "-af",
                                   f"highpass=f=350,lowpass=f=3200,aresample={RATE}",
                                   "-c:a", "pcm_f32le", "-f", "f32le", "pipe:1"])
    data = array("f")
    data.frombytes(raw)
    if sys.byteorder == "big":
        data.byteswap()
    return [data[i::channels] for i in range(channels)]


def reference_excerpt(channels, duration):
    mono = channels[0] if len(channels) == 1 else array("f", ((l+r)/2 for l, r in zip(*channels)))
    length = round(duration*RATE)
    if length < 1 or length > len(mono):
        raise ValueError("Reference excerpt must fit inside the clip")
    energy = [0.0]
    for x in mono:
        energy.append(energy[-1] + x*x)
    start = max(range(0, min(len(mono)-length, RATE//2) + 1, 8), key=lambda i:energy[i+length]-energy[i])
    return mono[start:start+length], start


def match(reference, recording, start, end):
    left, right = map(memoryview, recording)
    n = len(reference)
    if not n or len(left) != len(right) or not (0 <= start <= end-n and end <= len(left)):
        raise ValueError("The search window must fit the recording and the full reference excerpt")
    power = dot(reference, reference)
    if not power:
        return None
    powers = [dot(ch[start:start+n], ch[start:start+n]) for ch in (left, right)]
    best = None
    for i in range(start, end-n+1):
        lr = (dot(reference, left[i:i+n]), dot(reference, right[i:i+n]))
        agreement = sum(v*v/(power*p) for v, p in zip(lr, powers) if p > 1e-12) / 2
        if agreement > 0 and (best is None or agreement > best[0]):
            best = (agreement, i, lr)
        if i+n < end:
            for k, ch in enumerate((left, right)):
                powers[k] += ch[i+n]**2 - ch[i]**2
    if best is None:
        return None
    agreement, index, (l, r) = best
    return {"sample": index, "coherence": round(min(1.0, math.sqrt(agreement)), 4),
            "leftMinusRightDb": db((l/r)**2) if l and r else None,
            "gainStereoDb": db((l*l+r*r)/(2*power*power))}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recording")
    parser.add_argument("reference")
    parser.add_argument("--window", nargs=2, action="append", required=True, type=float, metavar=("START", "END"))
    parser.add_argument("--excerpt-seconds", type=float, default=.19)
    args = parser.parse_args()
    try:
        reference, offset = reference_excerpt(decode(args.reference, False), args.excerpt_seconds)
        recording = decode(args.recording, True)
        for start, end in args.window:
            result = match(reference, recording, round(start*RATE), round(end*RATE))
            print(json.dumps({"window": [start, end], "referenceOffsetSeconds": offset/RATE,
                              "analysisRateHz": RATE, "match": result}))
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        parser.exit(2, f"Cannot match clip: {exc}\n")


if __name__ == "__main__":
    main()
