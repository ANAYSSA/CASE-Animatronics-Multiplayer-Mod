#!/usr/bin/env python3
"""Compare public Unity scene and IL2CPP metadata records. Never read the Mach-O executables."""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import struct
from zipfile import ZipFile

import UnityPy

PROPS = {"Interactible_Door", "Interactible_Pickup", "Animatronic", "Cat", "Owl"}
CLASSES = set("""MainMenu FirstPersonController PlayerHandler PlayerFlashlight LineStory StoryPoint
    AIBehaviour Animatronic Cat Owl Interactible_Door Interactible_Pickup PickupItem PickupBattery
    PickupBook PickupFlashlight PickupKeyCard PickupLockpicks PickupTablet PlayerKeyHangler
    PlayerItemsHandler Screamer Scream InteractionManager""".split())
MENU = {"Left/ButtonNewGame", "Left/ButtonLoadGame", "PlayServicesPanel/ButtonOptions"}
MENU_PATHS = {"UI/Windows/Menu/" + tail for tail in MENU}
MENU_PATHS.add("UI/Windows/GetHealths/ShopButtons/BuyButton15/BuyButton")


def members(data):
    header = struct.unpack_from("<44I", data)
    if header[0] != 0xFAB11BAF or header[1] not in (27, 31):
        raise ValueError("Expected IL2CPP metadata v27 (iOS 13) or v31 (Android 104)")

    def table(index, fmt):
        offset, size = header[index:index + 2]
        return list(struct.iter_unpack("<" + fmt, data[offset:offset + size]))

    def name(index):
        offset = header[6] + index
        return data[offset:data.index(b"\0", offset)].decode()

    image = next(row for row in table(42, "10i") if name(row[0]) == "Assembly-CSharp.dll")
    types = table(40, "16i8H2I")
    # v31 added a return-parameter token before parameterStart in MethodDefinition.
    is_v31 = header[1] == 31
    methods = table(12, "7i4H" if is_v31 else "6i4H")
    fields, params = table(24, "3i"), table(22, "3i")
    result = {}
    for t in types[image[2]:image[2] + image[3]]:
        cls = name(t[0])
        if cls not in CLASSES:
            continue
        signatures = []
        for method in methods[t[9]:t[9] + t[16]]:
            start = method[4 if is_v31 else 3]
            arguments = [name(p[0]) for p in params[start:start + method[-1]]]
            signatures.append(name(method[0]) + "(" + ",".join(arguments) + ")")
        result[cls] = {"fields": sorted(name(f[0]) for f in fields[t[8]:t[8] + t[18]]),
                       "methods": sorted(signatures)}
    return header[1], result


def inspect(bundle, metadata):
    env = UnityPy.load(bundle)
    build = next(obj.read_typetree() for obj in env.objects if obj.type.name == "BuildSettings")
    version, class_members = members(metadata)
    report = {"unity": build["m_Version"], "scenes": build["scenes"], "metadata": version,
              "bundle_sha256": sha256(bundle).hexdigest(), "metadata_sha256": sha256(metadata).hexdigest(),
              "menu": {}, "station_counts": Counter(), "owners": defaultdict(list), "members": class_members}
    keys = defaultdict(list)
    for level in env.assets:
        if level.name not in ("level1", "level2"):
            continue
        transforms = {o.path_id: o.read() for o in level.objects.values() if o.type.name in ("Transform", "RectTransform")}
        names = {i: t.m_GameObject.read().m_Name for i, t in transforms.items()}
        roots = [names[i] for i, t in transforms.items() if not t.m_Father.path_id]
        if len(roots) != len(set(roots)):
            raise ValueError("This build profile expects uniquely named roots for offline comparison")
        if level.name == "level2":
            report["station_roots"] = sorted(roots)
        children = {p.path_id: index for t in transforms.values() for index, p in enumerate(t.m_Children)}

        def path(i, indexed):
            t = transforms[i]
            parent = t.m_Father.path_id
            name = names[i] + ("[" + str(children.get(i, 0)) + "]" if indexed else "")
            return path(parent, indexed) + "/" + name if parent else name

        for obj in level.objects.values():
            if obj.type.name != "MonoBehaviour":
                continue
            component = obj.read(check_read=False)
            if not component.m_Script.path_id:
                continue
            cls = component.m_Script.read().m_ClassName
            owner = component.m_GameObject.read().m_Component[0].component.path_id
            if level.name == "level1":
                location = path(owner, False)
                if location in MENU_PATHS:
                    report["menu"].setdefault(location, []).append(cls)
                continue
            if cls in CLASSES or cls == "StoryTrigger":
                report["station_counts"][cls] += 1
            if cls in {"PlayerHandler", "LineStory", "Animatronic", "Cat", "Owl"}:
                report["owners"][cls].append(path(owner, False))
            if cls in PROPS:
                keys[cls].append(path(owner, True))
    return report, keys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ipa", type=Path)
    parser.add_argument("--compare-xapk", type=Path)
    args = parser.parse_args()
    with ZipFile(args.ipa) as archive:
        member = next(n for n in archive.namelist() if n.startswith("Payload/") and n.endswith(".app/Data/data.unity3d"))
        data_dir = member.rsplit("/", 1)[0]
        result, ios_keys = inspect(archive.read(member), archive.read(data_dir + "/Managed/Metadata/global-metadata.dat"))
    if args.compare_xapk:
        with ZipFile(args.compare_xapk) as outer, ZipFile(BytesIO(outer.read("com.aleson.casefiveanimatronicsfnaf.apk"))) as base:
            prefix = "assets/bin/Data/"
            android, other_keys = inspect(base.read(prefix + "data.unity3d"), base.read(prefix + "Managed/Metadata/global-metadata.dat"))
        def diff(a, b):
            return {"only_ios": sorted(set(a) - set(b)), "only_android": sorted(set(b) - set(a))}
        result["root_differences"] = diff(result["station_roots"], android["station_roots"])
        result["keys"] = {cls: {"ios": len(ios_keys[cls]), "android": len(other_keys[cls]),
                                "distinct_common": len(set(ios_keys[cls]) & set(other_keys[cls]))} for cls in sorted(PROPS)}
        result["class_differences"] = diff(result["members"], android["members"])
        result["member_differences"] = {}
        for cls in sorted(result["members"].keys() & android["members"].keys()):
            for kind in ("fields", "methods"):
                differences = diff(result["members"][cls][kind], android["members"][cls][kind])
                if any(differences.values()):
                    result["member_differences"][cls + "." + kind] = differences
    print(json.dumps(result, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
