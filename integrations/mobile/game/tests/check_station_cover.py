"""Verify the authored cover geometry, camera anchors and observation-only animation clips."""
import argparse
from collections import Counter
from pathlib import Path
import struct

import UnityPy

from check_station_story import bundle


def fixture(path):
    scene = next(asset for asset in UnityPy.load(bundle(path)).assets if asset.name == "level2")
    transforms = {n: obj.read() for n, obj in scene.objects.items()
                  if obj.type.name in ("RectTransform", "Transform")}
    children = {child.path_id: index for t in transforms.values() for index, child in enumerate(t.m_Children)}
    by_owner = {t.m_GameObject.path_id: n for n, t in transforms.items()}

    def key(n):
        t = transforms[n]
        name = t.m_GameObject.read().m_Name
        parent = t.m_Father.path_id
        return f"{key(parent)}/{name}[{children[n]}]" if parent else name

    found = {}
    randomized = set()
    for obj in scene.objects.values():
        if obj.type.name != "MonoBehaviour":
            continue
        script = obj.read(check_read=False)
        if not script.m_Script.path_id:
            continue
        cls = script.m_Script.read().m_ClassName
        if cls == "RandomClose":
            raw = obj.get_raw_data()
            n, = struct.unpack_from("<i", raw, 32)
            for i in range(n):
                fid, ref = struct.unpack_from("<iq", raw, 36 + 12 * i)
                assert fid == 0
                randomized.add(ref)
        if cls != "Interactible_Wardrobe":
            continue
        raw = obj.get_raw_data()
        # The original base component has a variable number of fake hand renderers.
        hands, = struct.unpack_from("<i", raw, 104)
        assert hands in (0, 2)
        def ptr(offset):
            file_id, index = struct.unpack_from("<iq", raw, offset)
            assert file_id == 0 and index in scene.objects
            return scene.objects[index].read()
        animation = ptr(92)
        camera, exit_point = ptr(108 + 12 * hands), ptr(120 + 12 * hands)
        assert camera.m_GameObject and exit_point.m_GameObject.read().m_Name == "ExitPoint"
        clips = {a.read().m_Name: a.read() for a in animation.m_Animations}
        assert all(name in clips and not clips[name].m_Events for name in ("Enter", "Exit"))
        groups = [k for k in ("Table", "Wd_main", "Wardrobe_") if k in script.m_GameObject.read().m_Name]
        assert len(groups) == 1
        if groups == ["Wd_main"]:
            door = ptr(len(raw) - 12)
            rotation = door.m_LocalRotation
            assert abs(rotation.x) < .001 and abs(rotation.z) < .001
            assert abs(rotation.y - 2 ** -.5) < .001 and abs(rotation.w - 2 ** -.5) < .001
            assert not animation.m_PlayAutomatically
        found[key(by_owner[script.m_GameObject.path_id])] = groups[0]
    assert Counter(found.values()) == {"Table": 7, "Wd_main": 11, "Wardrobe_": 2}
    assert len(randomized) == 11
    for ref in randomized:
        closet = scene.objects[ref].read(check_read=False)
        assert found[key(by_owner[closet.m_GameObject.path_id])] == "Wd_main"
    return found


def folded_cast(directory):
    # Wooden_table_008's collider spans 2.10 x 1.05 along the ground. Its
    # underside is at -1.58 and the guest's measured sole is at -2.48.
    for role in ("Officer", "Investigator", "Patrol", "Security"):
        data = (directory / f"{role}.ccm").read_bytes()
        magic, n, ni = struct.unpack_from("<4sII", data)
        assert magic == b"CCM3"
        at = 12 + 8*n + 4*ni
        for clip in range(4):
            frames, _ = struct.unpack_from("<If", data, at)
            at += 8
            if clip in (0, 3):
                for frame in range(frames if clip == 3 else 1):
                    begin = at + frame*9*n
                    xyz = zip(*struct.iter_unpack("<hhh", data[begin:begin+6*n]))
                    width, height, depth = [(max(vals)-min(vals))*.001 for vals in xyz]
                    if clip == 0:
                        scale = 2.4/height
                    else:
                        assert width * scale < .90 and height * scale < 2.10 and depth * scale < 1.05, role
            at += frames*9*n


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("android", type=Path)
    parser.add_argument("ios", type=Path)
    parser.add_argument("--cast", type=Path)
    args = parser.parse_args()
    if args.cast:
        folded_cast(args.cast)
        print("All four fully scaled curled detectives fit the authored desk bay on every crouch frame.")
    assert fixture(args.android) == fixture(args.ios)
    print("All 20 station covers share stable identities, camera/exit anchors and authored Enter/Exit clips.")
