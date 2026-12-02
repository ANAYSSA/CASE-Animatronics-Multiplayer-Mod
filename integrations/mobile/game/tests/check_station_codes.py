"""Check original station puzzle references without comparing platform-local object IDs."""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import struct

import UnityPy
from check_station_story import bundle


def puzzle_bindings(path):
    scene = next(a for a in UnityPy.load(bundle(path)).assets if a.name == "level2")
    references = defaultdict(list)
    counts = Counter()
    for obj in scene.objects.values():
        if obj.type.name != "MonoBehaviour":
            continue
        mono = obj.read(check_read=False)
        if not mono.m_Script.path_id:
            continue
        name = mono.m_Script.read().m_ClassName
        counts[name] += 1
        if name not in ("RandomClose", "Interactible_Door", "Interactible_Monitor"):
            continue
        # Both original scene layouts serialize PPtrs on 4-byte boundaries.
        raw = obj.get_raw_data()
        for offset in range(28, len(raw)-11, 4):
            file_id, index = struct.unpack_from("<iq", raw, offset)
            target = scene.objects.get(index)
            if file_id == 0 and target and target.type.name == "TextMesh":
                references[name].append(index)
    paper, projector = references["RandomClose"]
    assert paper != projector
    assert references["Interactible_Door"] == [paper]
    assert references["Interactible_Monitor"] == [projector]
    assert counts["RandomClose"] == counts["Interactible_Monitor"] == 1
    assert counts["RandomSpawn"] == 17
    return len(references["RandomClose"]), counts["RandomSpawn"]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("android", type=Path)
    parser.add_argument("ios", type=Path)
    args = parser.parse_args()
    assert puzzle_bindings(args.android) == puzzle_bindings(args.ios)
    print("Both original stations have distinct paper/door and projector/monitor code bindings and 17 randomized spawn components.")
