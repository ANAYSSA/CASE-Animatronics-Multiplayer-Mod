"""Verify the CAS setting edit against both supplied Unity players using an independent UnityPy read."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import sys
from zipfile import ZipFile

import UnityPy

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from configure_ads import configure_ads, verify_ads


def assets(path, platform):
    with ZipFile(path) as package:
        if platform == "ios":
            return package.read(next(n for n in package.namelist() if n.endswith(".app/Data/data.unity3d")))
        if path.suffix.lower() == ".apk":
            return package.read("assets/bin/Data/data.unity3d")
        with ZipFile(BytesIO(package.read("com.aleson.casefiveanimatronicsfnaf.apk"))) as base:
            return base.read("assets/bin/Data/data.unity3d")


def snapshot(data, settings_name):
    unity = UnityPy.load(data)
    files = {}
    scripts = {}
    for name, content in unity.file.files.items():
        reader = content.reader if hasattr(content, "reader") else content
        files[name] = sha256(reader.bytes).hexdigest()
        if name == "resources.assets":
            for obj in content.objects.values():
                raw = obj.get_raw_data()
                scripts[obj.path_id] = sha256(raw).hexdigest()
                if obj.type.name == "MonoBehaviour" and obj.read(check_read=False).m_Name == settings_name:
                    target = obj.path_id, raw
    return files, scripts, target


def check(source, platform):
    output = configure_ads(source, platform)
    settings = "CASSettingsiOS" if platform == "ios" else "CASSettingsAndroid"
    af, ao, (original_id, old) = snapshot(source, settings)
    bf, bo, (updated_id, new) = snapshot(output, settings)
    assert af.keys() == bf.keys() and {name for name in af if af[name] != bf[name]} == {"resources.assets"}
    assert ao.keys() == bo.keys() and {n for n in ao if ao[n] != bo[n]} == {original_id} and updated_id == original_id
    assert len(old) == len(new) and [(a, b) for a, b in zip(old, new) if a != b] == [(6, 0)]
    # Also reject a valid-but-unconfigured original; it leaves the SDK placements enabled.
    try:
        verify_ads(source, source, platform)
    except ValueError:
        pass
    else:
        raise AssertionError("Unconfigured SDK flags accepted")
    print(f"{platform}: {len(af)} UnityFS files, {len(ao)} resources.assets objects, "
          f"one changed byte in {settings} #{original_id}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("android", type=Path)
    parser.add_argument("ios", type=Path)
    args = parser.parse_args()
    for platform in ("android", "ios"):
        check(assets(getattr(args, platform), platform), platform)
