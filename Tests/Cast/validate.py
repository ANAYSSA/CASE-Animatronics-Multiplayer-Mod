"""Check the packaged Unity cast and the rig, geometry and animation data in each binary FBX."""
import argparse
from array import array
from collections import defaultdict
from dataclasses import dataclass
from hashlib import sha256
from pathlib import Path
import re
import struct
import sys
import tarfile
import zlib

import yaml
from PIL import Image


IDS = ("Patrol", "Security", "Officer", "Investigator")
CLIPS = {"Idle", "Walk", "Run"}
PACKAGE = Path(__file__).resolve().parents[2] / "Packages/com.casecoop.lan"
CAST = Path("Runtime/Resources/CaseCoop/Cast")


def check(ok, message):
    if not ok:
        raise ValueError(message)


@dataclass
class Node:
    tag: str
    props: list
    children: list

    def all(self, tag):
        return [c for c in self.children if c.tag == tag]

    def field(self, tag):
        return next(c.props[0] for c in self.children if c.tag == tag)


def read_fbx(path):
    """Read binary FBX nodes and typed arrays, including DEFLATE-compressed animation curves."""
    with path.open("rb") as stream:
        def unpack(fmt):
            return struct.unpack(fmt, stream.read(struct.calcsize(fmt)))

        check(stream.read(23) == b"Kaydara FBX Binary  \0\x1a\0", f"{path.name}: expected binary FBX")
        version, = unpack("<I")
        header = "<QQQB" if version >= 7500 else "<IIIB"

        def prop():
            kind = stream.read(1).decode("ascii")
            scalar = {"Y": "h", "B": "?", "C": "B", "Z": "b", "I": "i", "F": "f", "D": "d", "L": "q"}
            if kind in scalar:
                return unpack("<" + scalar[kind])[0]
            if kind in ("S", "R"):
                size, = unpack("<I")
                value = stream.read(size)
                return value.split(b"\0", 1)[0].decode("utf-8", errors="replace") if kind == "S" else value
            count, compressed, size = unpack("<III")
            payload = stream.read(size)
            values = array({"f": "f", "d": "d", "l": "q", "i": "i", "b": "b", "c": "b"}[kind])
            values.frombytes(zlib.decompress(payload) if compressed else payload)
            if sys.byteorder == "big":
                values.byteswap()
            check(len(values) == count, "FBX array element count mismatch")
            return values

        def node():
            end, count, _, name_len = unpack(header)
            if not end:
                return None
            tag = stream.read(name_len).decode("ascii")
            props = [prop() for _ in range(count)]
            children = []
            while stream.tell() < end:
                child = node()
                if child is None:
                    break
                children.append(child)
            check(stream.tell() == end, f"FBX node boundary mismatch at {tag}")
            return Node(tag, props, children)

        roots = {}
        while True:
            entry = node()
            if not entry:
                return roots
            roots[entry.tag] = entry


def inspect_model(path, takes):
    roots = read_fbx(path)
    objects = {n.props[0]: n for n in roots["Objects"].children if n.props}
    edges = defaultdict(list)
    for row in roots["Connections"].all("C"):
        _, child, parent, *_ = row.props
        if child in objects:
            edges[parent].append(objects[child])

    meshes = [o for o in objects.values() if o.tag == "Geometry" and o.props[2] == "Mesh"]
    check(meshes, "FBX has no meshes")
    faces = sum(sum(i < 0 for i in m.field("PolygonVertexIndex")) for m in meshes)
    vertices = sum(len(m.field("Vertices")) // 3 for m in meshes)
    check(faces > 0 and vertices > 0, "empty FBX geometry")
    check(all(m.all("LayerElementUV") for m in meshes), "mesh has no UV coordinates")
    weighted_bones = set()
    for mesh in meshes:
        for skin in edges[mesh.props[0]]:
            if skin.tag != "Deformer" or skin.props[2] != "Skin":
                continue
            for cluster in edges[skin.props[0]]:
                if cluster.tag == "Deformer" and cluster.props[2] == "Cluster" and any(cluster.field("Weights")):
                    weighted_bones.update(b.props[0] for b in edges[cluster.props[0]] if b.tag == "Model")
    check(weighted_bones, "no positive skin weights bound to FBX bones")
    bone_names = {objects[uid].props[1] for uid in weighted_bones}
    check({"Bip01 Head", "Bip01 R Forearm", "Bip01 R Hand"} <= bone_names, "missing runtime head or flashlight attachment bone")

    material_names = set()
    for model in objects.values():
        if model.tag == "Model" and model.props[2] == "Mesh":
            material_names.update(mat.props[1] for mat in edges[model.props[0]] if mat.tag == "Material")
    check(material_names, "no material assigned to a mesh")

    # A named stack can exist without any motion. Follow its layers and curves to bones
    # that actually deform the mesh and require at least one changing channel per take.
    bound_channels = {}
    for bone in sorted(weighted_bones):
        for channel in edges[bone]:
            if channel.tag == "AnimationCurveNode":
                bound_channels[channel.props[0]] = objects[bone].props[1]
    stacks = {o.props[1]: o for o in objects.values() if o.tag == "AnimationStack"}
    check(set(stacks) == set(takes.values()), f"unexpected FBX animation takes {sorted(stacks)}")
    signatures = set()
    for name, take in takes.items():
        check(take in stacks, f"{name} refers to missing FBX take {take!r}; found {sorted(stacks)}")
        changed = []
        for layer in edges[stacks[take].props[0]]:
            if layer.tag != "AnimationLayer":
                continue
            for channel in edges[layer.props[0]]:
                bone = bound_channels.get(channel.props[0])
                if bone is None:
                    continue
                for curve in edges[channel.props[0]]:
                    if curve.tag != "AnimationCurve":
                        continue
                    times = curve.field("KeyTime")
                    values = curve.field("KeyValueFloat")
                    if len(times) > 1 and times[-1] > times[0] and max(values) - min(values) > 1e-5:
                        changed.append((bone, sha256(values.tobytes()).digest()))
        check(changed, f"{name} has no changing channel on a skinned bone")
        signature = tuple(sorted(changed))
        check(signature not in signatures, f"{name} duplicates another movement take")
        signatures.add(signature)
    return vertices, faces, len(weighted_bones), material_names


def unity_yaml(path):
    # Strip Unity's object identifier directive before parsing the single YAML material.
    text = re.sub(r"^--- !u!\d+ &-?\d+.*$", "---", path.read_text(), flags=re.M)
    return yaml.safe_load(text)


def validate_asset(package, character):
    directory = package / CAST / character
    model = directory / (character + ".fbx")
    check(model.is_file(), f"missing packaged model {model.relative_to(package)}")
    importer = unity_yaml(Path(str(model) + ".meta"))["ModelImporter"]
    check(importer.get("animationType") == 1 and importer.get("importAnimation") == 1, "Legacy animation import is disabled")
    animation = importer.get("animations", {})
    clips = animation.get("clipAnimations", [])
    takes = {c["name"]: c["takeName"] for c in clips}
    check(set(takes) == CLIPS and len(clips) == 3, f"unexpected Unity clip names {sorted(takes)}")
    check(all(c["lastFrame"] > c["firstFrame"] for c in clips), "empty Unity clip frame range")
    vertices, faces, bones, source_materials = inspect_model(model, takes)
    guids = {}
    for meta in directory.glob("*.meta"):
        match = re.search(r"^guid:\s*([a-f0-9]{32})\s*$", meta.read_text(), re.M)
        check(match, f"missing GUID in {meta.name}")
        guid = match.group(1)
        check(guid not in guids, f"duplicate GUID in {meta.name}")
        guids[guid] = meta.with_suffix("")
    remaps = {r["first"]["name"]: r["second"].get("guid") for r in importer.get("externalObjects", [])
              if r["first"].get("type", "").endswith("Material") and r["second"].get("fileID") == 2100000}
    textures = {}
    has_detail = False
    for name in sorted(source_materials):
        material = guids.get(remaps.get(name))
        check(material is not None and material.suffix == ".mat" and material.is_file(), f"unmapped material {name!r}")
        props = unity_yaml(material)["Material"]["m_SavedProperties"]
        slots = {slot: value for entry in props["m_TexEnvs"] for slot, value in entry.items()}
        reference = slots.get("_MainTex", {}).get("m_Texture", {})
        texture = guids.get(reference.get("guid"))
        check(texture is not None and texture.suffix.lower() == ".png" and texture.is_file(), f"missing diffuse PNG for {name!r}")
        check(reference.get("fileID") == 2800000, f"invalid Texture2D fileID for {name!r}")
        with Image.open(texture) as image:
            check(image.format == "PNG", f"invalid PNG {texture.name}")
            extrema = image.convert("RGB").getextrema()
            has_detail |= any(lo < hi for lo, hi in extrema)
            textures[texture.name] = image.size
    check(has_detail, "all diffuse textures have a single color")
    dimensions = ", ".join(f"{name} {w}×{h}" for name, (w, h) in sorted(textures.items()))
    print(f"{character} | {vertices:,} vertices | {faces:,} faces | {bones} weighted bones | Idle/Walk/Run | {dimensions}")


def check_tarball(package, path):
    with tarfile.open(path, "r:gz") as archive:
        members = {m.name.removeprefix("./"): m for m in archive.getmembers() if m.isfile()}
        folder = package / CAST
        for asset in [folder.with_suffix(".meta"), *sorted(folder.rglob("*"))]:
            if not asset.is_file():
                continue
            key = "package/" + asset.relative_to(package).as_posix()
            check(key in members, f"release archive omits {key}")
            with archive.extractfile(members[key]) as packaged:
                check(sha256(packaged.read()).digest() == sha256(asset.read_bytes()).digest(), f"different release bytes for {key}")
    print("UPM tarball contains the validated cast files and metadata.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", type=Path, default=PACKAGE)
    parser.add_argument("--tarball", type=Path, help="also compare cast files against a release UPM .tgz")
    args = parser.parse_args()
    for character in IDS:
        try:
            validate_asset(args.package, character)
        except (OSError, KeyError, ValueError, StopIteration) as exc:
            raise SystemExit(f"{character}: {exc}") from exc
    if args.tarball:
        check_tarball(args.package, args.tarball)


if __name__ == "__main__":
    main()
