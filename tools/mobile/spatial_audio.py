"""Compare isolated spatial events with a nearby idle window in a device's stereo game mix.

Use a stereo 16-bit PCM WAV. For QuickTime exports convert the selected audio track
using ffmpeg -i capture.mov -map 0:a:0 -c:a pcm_s16le capture.wav (keep its channel count).
Capture the same event on either side of a fixed listener and at different distances.
Changes in other sounds or ambient levels make comparisons inconclusive.
"""
import argparse
import json
import math
import struct
import wave


def levels(stream, start, end):
    if stream.getnchannels() != 2 or stream.getsampwidth() != 2 or stream.getcomptype() != "NONE":
        raise ValueError("A stereo, signed 16-bit PCM WAV is required")
    if not (math.isfinite(start) and math.isfinite(end) and 0 <= start < end):
        raise ValueError("Expected increasing, nonnegative time bounds in seconds")
    rate = stream.getframerate()
    first, last = round(start * rate), round(end * rate)
    if first >= last or last > stream.getnframes():
        raise ValueError("Window is empty or extends beyond the recording")
    stream.setpos(first)
    left_energy = right_energy = 0
    remaining = last - first
    while remaining:
        length = min(8192, remaining)
        samples = stream.readframes(length)
        if len(samples) != length * 4:
            raise ValueError("Incomplete stereo samples in recording")
        for left, right in struct.iter_unpack("<hh", samples):
            left_energy += left * left
            right_energy += right * right
        remaining -= length
    scale = (last - first) * 32768**2
    return left_energy / scale, right_energy / scale


def db(power):
    return round(10 * math.log10(power), 3) if power > 0 else None


def summarize(event, ambient):
    left, right = (max(0, signal - floor) for signal, floor in zip(event, ambient))
    return {
        "leftDbfs": db(left),
        "rightDbfs": db(right),
        "eventDbfs": db((left + right) / 2),
        "leftMinusRightDb": db(left / right) if left and right else None,
        "eventToAmbientDb": db((left + right) / sum(ambient)) if sum(ambient) else None,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav")
    parser.add_argument("--idle", nargs=2, required=True, type=float, metavar=("START", "END"))
    parser.add_argument("--event", nargs=3, action="append", required=True, metavar=("LABEL", "START", "END"))
    args = parser.parse_args()
    try:
        with wave.open(args.wav, "rb") as stream:
            ambient = levels(stream, *args.idle)
            results = []
            for label, first, last in args.event:
                start, end = float(first), float(last)
                measurement = summarize(levels(stream, start, end), ambient)
                results.append({"event": label, "seconds": [start, end], **measurement})
            output = {"sampleRateHz": stream.getframerate(), "idleSeconds": args.idle,
                      "idleDbfs": [db(power) for power in ambient], "events": results}
    except (OSError, EOFError, ValueError, wave.Error) as exc:
        parser.exit(2, f"Cannot measure capture: {exc}\n")
    print(json.dumps(output, indent=2))


if __name__ == "__main__":
    main()
