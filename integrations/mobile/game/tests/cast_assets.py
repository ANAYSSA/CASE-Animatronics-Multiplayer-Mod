"""Verify the portable detective meshes and the pixel atlas consumed by both mobile players."""
import argparse
import math
from hashlib import sha256
from pathlib import Path
import struct
from PIL import Image


def check(cooked):
    for role in ("Patrol", "Security", "Officer", "Investigator"):
        with (cooked / (role + ".ccm")).open("rb") as f:
            magic, count, indices = struct.unpack("<4sII", f.read(12))
            assert magic == b"CCM3" and 0 < count <= 16000 and indices % 3 == 0
            uv = struct.unpack(f"<{2*count}f", f.read(count*8))
            assert all(0 <= x <= 1 for x in uv)
            faces = struct.unpack(f"<{indices}I", f.read(indices*4))
            assert faces and max(faces) < count
            clip_digests = set()
            heights = {}
            clip_counts = []
            for clip in ("idle", "walk", "run", "crouch", "interact", "fall", "rise"):
                frames, duration = struct.unpack("<If", f.read(8))
                assert 2 <= frames <= 120 and 0 < duration <= 30
                clip_counts.append(frames)
                shapes = set()
                heights[clip] = []
                for _ in range(frames):
                    geometry = f.read(count*6)
                    assert len(geometry) == count*6 and len(f.read(count*3)) == count*3
                    xyz = struct.unpack(f"<{count*3}h", geometry)
                    height = max(xyz[1::3]) - min(xyz[1::3])
                    assert 180 < height < 2300, (role, clip, height)
                    heights[clip].append(height)
                    if clip in ("crouch", "interact", "fall", "rise"):
                        assert -3 <= min(xyz[1::3]) <= 3, (role, clip, "ground", min(xyz[1::3]))
                    shapes.add(sha256(geometry).digest())
                assert len(shapes) > 1, (role, clip, "stationary clip")
                clip_digests.add(tuple(sorted(shapes)))
            assert len(clip_digests) == 7
            standing = heights["idle"][0]
            assert max(heights["crouch"]) < standing * .90
            assert heights["fall"][0] > standing * .97 and heights["fall"][-1] < standing * .52
            assert heights["rise"][0] < standing * .52 and heights["rise"][-1] > standing * .97
            atlas_tag, side = struct.unpack("<4sI", f.read(8))
            assert atlas_tag == b"RGBA" and side == 512
            with Image.open(cooked / (role + ".png")) as atlas:
                pixels = atlas.convert("RGBA").resize((side, side), Image.Resampling.LANCZOS)
                assert f.read(side*side*4) == pixels.transpose(Image.Transpose.FLIP_TOP_BOTTOM).tobytes()
            assert f.read(4) == b'RIG1'
            masks = f.read(count * 5)
            assert len(masks) == count * 5
            assert all(max(masks[i::5]) > 230 for i in range(5))
            for frames in clip_counts:
                wrist = []
                for _ in range(frames):
                    sample = struct.unpack("<29f", f.read(116))
                    assert all(math.isfinite(x) for x in sample)
                    for start in (15, 22):
                        assert abs(math.hypot(*sample[start+3:start+7]) - 1) < .002
                    wrist.append(sample[22:25])
                assert len(set(wrist)) > 1
            assert not f.read(1)
        print(f"{role}: {indices//3} triangles, 7 animated clips, verified RGBA atlas")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cast", type=Path)
    check(parser.parse_args().cast)
