"""Verify the station fixtures, objective references, and original card layout on both mobiles."""
import argparse
from collections import Counter
from pathlib import Path
import struct

import UnityPy

from check_station_story import bundle


FIXTURES = {
    "Telephone": 5, "Interactible_Safe2": 2, "Interactible_PlayAnimation": 4,
    "Interactible_Charger": 1, "Interactible_AnswerQuest": 1, "CardQuestGame": 1,
}
# Local serialized pointers for the two supplied Level2 asset schemas. Resolve
# each pointer and owner instead of assuming equal Android/iOS Unity object IDs.
MISSION_LINKS = {
    "PhoneInCorridor": {152: ("Telephone", "Phone_002 (1)")},
    "PhoneInDirector": {60: ("Telephone", "Phone_012")},
    "PlayInQuest": {120: ("Interactible_AnswerQuest", "MiniGame"), 132: ("Interactible_Charger", "charger_001")},
}


def profile(path):
    env = UnityPy.load(bundle(path))
    scene = next(a for a in env.assets if a.name == "level2")
    fixtures, links = Counter(), {}
    board = None
    for obj in scene.objects.values():
        if obj.type.name != "MonoBehaviour":
            continue
        script = obj.read(check_read=False)
        if not script.m_Script.path_id:
            continue
        kind = script.m_Script.read().m_ClassName
        if kind in FIXTURES:
            fixtures[kind] += 1
        if kind == "CardQuestGame":
            assert script.m_GameObject.read().m_Name == "Panel_Quest"
            raw = obj.get_raw_data()
            face_count, = struct.unpack_from("<i", raw, 32)
            card_count, = struct.unpack_from("<i", raw, 36 + 24 * face_count)
            assert len(raw) == 808 and face_count == 4 and card_count == 8
            at_once, = struct.unpack_from("<i", raw, 704)
            attempts, = struct.unpack_from("<i", raw, 804)
            board = face_count, card_count, at_once, attempts
        if kind in MISSION_LINKS:
            raw = obj.get_raw_data()
            for offset, expected in MISSION_LINKS[kind].items():
                file_id, ptr = struct.unpack_from("<iq", raw, offset)
                assert file_id == 0
                target = scene.objects[ptr].read(check_read=False)
                link = target.m_Script.read().m_ClassName, target.m_GameObject.read().m_Name
                assert link == expected, (kind, link)
                links[kind, offset] = link
    assert fixtures == FIXTURES and board == (4, 8, 2, 12)
    assert len(links) == sum(map(len, MISSION_LINKS.values()))
    return fixtures, links, board


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("android", type=Path)
    parser.add_argument("ios", type=Path)
    args = parser.parse_args()
    assert profile(args.android) == profile(args.ios)
    print("Both stations match 14 original fixture components, two designated mission phones, "
          "the minigame/charger links and an eight-card board with four faces and twelve attempts.")
