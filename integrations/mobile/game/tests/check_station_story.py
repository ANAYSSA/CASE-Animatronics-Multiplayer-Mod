"""Compare station objective, checkpoint and trigger identities in two supplied Unity packages."""
import argparse
from io import BytesIO
from pathlib import Path
import struct
from zipfile import ZipFile

import UnityPy


def bundle(path):
    with ZipFile(path) as outer:
        if path.suffix.lower() == ".ipa":
            return outer.read(next(n for n in outer.namelist() if n.endswith(".app/Data/data.unity3d")))
        for name in outer.namelist():
            if name.endswith(".apk") and not Path(name).name.startswith("config."):
                with ZipFile(BytesIO(outer.read(name))) as inner:
                    if "assets/bin/Data/data.unity3d" in inner.namelist():
                        return inner.read("assets/bin/Data/data.unity3d")
    raise ValueError(f"No Unity player assets in {path.name}")


def station(data):
    level = next(a for a in UnityPy.load(data).assets if a.name == "level2")
    transforms = {n: x.read() for n, x in level.objects.items() if x.type.name in ("Transform", "RectTransform")}
    names = {n: t.m_GameObject.read().m_Name for n, t in transforms.items()}
    children = {p.path_id: i for t in transforms.values() for i, p in enumerate(t.m_Children)}

    def key(n):
        parent = transforms[n].m_Father.path_id
        return key(parent) + "/" + names[n] + f"[{children[n]}]" if parent else names[n]

    # A fast-forwarded mission can destroy its own camera anchor in the same frame.
    # The live player and interaction / eye detectors must retain this original camera.
    player = next(n for n, t in transforms.items() if names[n] == "FPSPlayer(PC)" and not t.m_Father.path_id)
    camera = next(transforms[p.path_id] for p in transforms[player].m_Children
                  if names[p.path_id] == "FirstPersonCamera")
    assert any(p.component.type.name == "Camera" for p in camera.m_GameObject.read().m_Component)
    assert any(names[p.path_id] == "FirstPersonItemCamera" for p in camera.m_Children)
    assert (camera.m_LocalPosition.x, camera.m_LocalPosition.y, camera.m_LocalPosition.z) == (0, 1, 0)
    assert (camera.m_LocalRotation.x, camera.m_LocalRotation.y, camera.m_LocalRotation.z, camera.m_LocalRotation.w) == (0, 0, 0, 1)
    capsule = next(p.component.read() for p in transforms[player].m_GameObject.read().m_Component
                   if p.component.type.name == "CapsuleCollider")
    assert abs(capsule.m_Radius - .5) < 1e-5 and abs(capsule.m_Height - 2.4) < 1e-5
    assert abs(capsule.m_Center.y - .16) < 1e-5

    line = next(n for n in transforms if key(n) == "LineStory")
    stages = []
    for ptr in transforms[line].m_Children:
        obj = transforms[ptr.path_id].m_GameObject.read()
        scripts = [p.component.deref() for p in obj.m_Component if p.component.type.name == "MonoBehaviour"]
        assert len(scripts) == 1
        script = scripts[0].read(check_read=False)
        role = script.m_Script.read().m_ClassName
        # Both named build profiles serialize the MonoBehaviour header, local PlayerSpawnCheckpoint pointer,
        # DependentObjects PPtr array, then aligned IsTutorial and IsCheckpoint flags.
        raw = scripts[0].get_raw_data()
        name_len, = struct.unpack_from("<I", raw, 28)
        header = 32 + (name_len + 3) // 4 * 4
        file_id, marker, dependencies = struct.unpack_from("<iqi", raw, header)
        assert file_id == 0 and dependencies >= 0
        offset = header + 16 + 12 * dependencies
        tutorial, checkpoint = raw[offset], raw[offset + 4]
        assert tutorial in (0, 1) and checkpoint in (0, 1)
        stages.append((role + "/" + obj.m_Name, bool(tutorial), key(marker) if checkpoint else None))
    triggers = {}
    for obj in level.objects.values():
        if obj.type.name != "MonoBehaviour":
            continue
        mono = obj.read(check_read=False)
        if not mono.m_Script.path_id or mono.m_Script.read().m_ClassName != "StoryTrigger":
            continue
        owner = mono.m_GameObject.read()
        path = key(owner.m_Component[0].component.path_id)
        boxes = sum(p.component.type.name == "BoxCollider" for p in owner.m_Component)
        assert boxes > 0 and path not in triggers
        triggers[path] = boxes
    assert len(stages) == len(set(row[0] for row in stages)) and len(stages) > 0 and triggers
    return stages, triggers


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("android", type=Path)
    parser.add_argument("ios", type=Path)
    args = parser.parse_args()
    android = station(bundle(args.android))
    ios = station(bundle(args.ios))
    assert android == ios, "Objective ordering, checkpoint identities, or trigger volumes differ"
    stages, triggers = android
    print(f"{len(stages)} ordered objectives, {sum(bool(s[2]) for s in stages)} checkpoint markers, "
          f"{len(triggers)} keyed trigger objects, {sum(triggers.values())} box volumes match across both builds")
