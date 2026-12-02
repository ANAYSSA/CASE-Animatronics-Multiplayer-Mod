"""Verify the pause bindings on the shipped Android and iOS station scene."""
import argparse
from pathlib import Path
import struct

import UnityPy
from check_station_story import bundle

BUTTONS = {
    "UI_Player/PauseButton": "PauseTrigger",
    "UI_Player/Panel_Pause/LoadButton": "OnResume2Click",
    "UI_Player/Panel_Pause/ResumeButton": "OnResumeButtonClick",
    "UI_Player/Panel_Die/CheckpointButton": "OnRestartLevelButton",
}
LABEL = "UI_Player/Panel_Pause/LoadButton/Text (2)"


def check(package):
    level = next(a for a in UnityPy.load(bundle(package)).assets if a.name == "level2")
    transforms = {key: obj.read() for key, obj in level.objects.items()
                  if obj.type.name in ("Transform", "RectTransform")}
    names = {key: transform.m_GameObject.read().m_Name for key, transform in transforms.items()}

    def path(key):
        parent = transforms[key].m_Father.path_id
        return path(parent) + "/" + names[key] if parent else names[key]

    seen = set()
    for key, transform in transforms.items():
        name = path(key)
        if name not in BUTTONS and name != LABEL:
            continue
        assert name not in seen, f"Duplicate UI path: {name}"
        seen.add(name)
        components = {}
        for entry in transform.m_GameObject.read().m_Component:
            if entry.component.type.name == "MonoBehaviour":
                obj = entry.component.deref()
                pointer = obj.read(check_read=False).m_Script
                if pointer.path_id:
                    components[pointer.read().m_ClassName] = obj
        if name == LABEL:
            assert "Text" in components and "UILocalization" in components, name
        else:
            method = BUTTONS[name].encode("ascii")
            assert struct.pack("<i", len(method)) + method in components["Button"].get_raw_data(), name
    assert seen == {*BUTTONS, LABEL}, set(BUTTONS).difference(seen)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packages", nargs="+", type=Path)
    for package in parser.parse_args().packages:
        check(package)
        print(f"{package.name}: four original callbacks and localized multiplayer label verified")
