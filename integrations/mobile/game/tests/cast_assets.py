"""Verify the portable detective meshes and the pixel atlas consumed by both mobile players."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
from PIL import Image


def check(cooked):
    for role in ("Patrol", "Security", "Officer", "Investigator"):
        with (cooked / (role + ".ccm")).open("rb") as f:
            magic, count, indices = struct.unpack("<4sII", f.read(12))
            assert magic == b"CCM1" and 0 < count <= 16000 and indices % 3 == 0
            uv = struct.unpack(f"<{2*count}f", f.read(count*8))
            assert all(0 <= x <= 1 for x in uv)
            faces = struct.unpack(f"<{indices}I", f.read(indices*4))
            assert faces and max(faces) < count
            clip_digests = set()
            for clip in ("idle", "walk", "run"):
                frames, duration = struct.unpack("<If", f.read(8))
                assert 2 <= frames <= 120 and 0 < duration <= 30
                shapes = set()
                for _ in range(frames):
                    geometry = f.read(count*6)
                    assert len(geometry) == count*6 and len(f.read(count*3)) == count*3
                    xyz = struct.unpack(f"<{count*3}h", geometry)
                    height = max(xyz[1::3]) - min(xyz[1::3])
                    assert 1000 < height < 2300, (role, clip, height)
                    shapes.add(sha256(geometry).digest())
                assert len(shapes) > 1, (role, clip, "stationary clip")
                clip_digests.add(tuple(sorted(shapes)))
            assert len(clip_digests) == 3
            atlas_tag, side = struct.unpack("<4sI", f.read(8))
            assert atlas_tag == b"RGBA" and side == 512
            with Image.open(cooked / (role + ".png")) as atlas:
                pixels = atlas.convert("RGBA").resize((side, side), Image.Resampling.LANCZOS)
                assert f.read(side*side*4) == pixels.transpose(Image.Transpose.FLIP_TOP_BOTTOM).tobytes()
            assert not f.read(1)
        print(f"{role}: {indices//3} triangles, 3 animated clips, verified RGBA atlas")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cast", type=Path)
    check(parser.parse_args().cast)
