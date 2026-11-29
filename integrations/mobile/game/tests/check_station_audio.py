"""Read authored station audio and sound-emitter geometry from two local mobile builds."""
import argparse
import struct
from collections import Counter
from pathlib import Path

import UnityPy

from check_station_story import bundle


def audio_profile(path):
    game = UnityPy.load(bundle(path))
    station = next(asset for asset in game.assets if asset.name == "level2")
    clip_names = {obj.read().m_Name for asset in game.assets for obj in asset.objects.values()
                  if obj.type.name == "AudioClip" and asset.name.startswith("sharedassets2.")}
    names = {"footstep_L_01", "footstep_R_01", "run_L_01", "run_R_01", "wood_L_01", "wood_R_01",
             "panda_footstep_L_1", "panda_run_R_1", "door_open", "door_close", "flashlight_off",
             "flashlight_on", "tablet_on", "tablet_off", "pickUp", "breath_scary1", "breath_scary2"}
    missing = names - clip_names
    assert not missing, f"{path.name}: missing authored station sounds {sorted(missing)}"
    rooms, sources, panel_sources = [], Counter(), {}
    for obj in station.objects.values():
        if obj.type.name != "MonoBehaviour":
            continue
        mono = obj.read(check_read=False)
        if not mono.m_Script.path_id:
            continue
        kind = mono.m_Script.read().m_ClassName
        if kind not in {"RoomSystem", "FirstPersonController", "Cat", "Animatronic", "Interactible_Door",
                        "Interactible_ElectroBox", "PlayerBreathing"}:
            continue
        owner = mono.m_GameObject.read()
        if kind == "RoomSystem":
            shapes = [entry.component.read() for entry in owner.m_Component if entry.component.type.name == "BoxCollider"]
            assert shapes and all(shape.m_IsTrigger for shape in shapes), owner.m_Name
            rooms.append((owner.m_Name,len(shapes)))
        if kind == "Interactible_ElectroBox":
            # Source pointer, authored pitch range, list length, and configured power mode.
            raw=obj.get_raw_data()
            assert len(raw)==124
            file_id,source_id,low,high,clip_count,mode=struct.unpack_from("<iqffii",raw,96)
            assert file_id==0 and low==1. and high==1.5 and clip_count==0 and mode in (0,1)
            assert station.objects[source_id].type.name=="AudioSource"
            panel_sources[owner.m_Name]=source_id
        for entry in owner.m_Component:
            if entry.component.type.name == "AudioSource":
                source = entry.component.read()
                sources[kind, source.panLevelCustomCurve.m_Curve[0].value] += 1
    assert set(panel_sources)=={"ElectricityBox_001","ElectricityBox_002"} and len(set(panel_sources.values()))==1
    assert sum(n for _,n in rooms)==25
    assert {name:n for name,n in rooms if n>1}=={"A4":2,"B9":2,"C1":3,"C2":3}
    assert len(rooms) == 19 and sources["Interactible_Door", 1.] == 23 and sources["Cat", 1.] > 0
    assert sources["Animatronic", 1.] > 0 and sources["FirstPersonController", 0.] == 1
    return sorted(rooms), sources, sorted(names)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("android", type=Path)
    parser.add_argument("ios", type=Path)
    args = parser.parse_args()
    android = audio_profile(args.android)
    ios = audio_profile(args.ios)
    assert android == ios, "Authored acoustic zones, emitter roles, or required clip catalogs differ"
    print(f"Both archives contain {len(android[0])} trigger rooms with 25 trigger boxes, 23 native spatial doors and {len(android[2])} shared foley clip names.")
