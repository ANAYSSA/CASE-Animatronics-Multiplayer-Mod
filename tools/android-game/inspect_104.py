#!/usr/bin/env python3
"""Read build-104 scene objects and decode selected ARM64 calls without starting the game."""
import argparse
from collections import Counter
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import struct
from zipfile import ZipFile

import UnityPy
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN
from elftools.elf.elffile import ELFFile

EXPECTED = "4141263c1c130327b5167b44137c5cf79b24a35b88a13107dc8214386b1c94c3"
WANTED = {"MainMenu", "PlayerHandler", "FirstPersonController", "Animatronic", "Cat", "Owl", "LineStory", "Interactible_Door", "Interactible_Pickup", "StoryTrigger"}
NATIVE = {"Animatronic.set_StateEx", "Owl.FixedUpdate", "<Attack>d__57.MoveNext", "<Attack>d__21.MoveNext", "Interactible_Door.TryInteract", "PlayerHandler.Die", "PlayerHandler.Respawn", "PickupKeyCard.Pickup", "MainMenu.NewGameClick", "MainMenu.LoadGameClick"}


def scenes(blob):
    env = UnityPy.load(blob)
    scripts = {o.path_id: o.read().m_ClassName for o in env.objects
               if o.assets_file.name == "globalgamemanagers.assets" and o.type.name == "MonoScript"}
    info = next(o.read_typetree() for o in env.objects if o.type.name == "BuildSettings")
    hits, counts = {}, Counter()
    for asset in env.assets:
        if asset.name not in ("level1", "level2"): continue
        for obj in asset.objects.values():
            if obj.type.name != "MonoBehaviour": continue
            component = obj.read(check_read=False)
            script = scripts.get(component.m_Script.path_id)
            if script not in WANTED: continue
            counts[script] += 1
            if script != "Interactible_Door" and script != "StoryTrigger":
                gameobject = asset.objects[component.m_GameObject.path_id].read()
                hits.setdefault(script, []).append(gameobject.m_Name)
    return {"unity": info["m_Version"], "scenes": info["scenes"], "components": counts, "owners": hits}


def native(metadata, binary):
    # Unity 2021.3.45f2 metadata version 31. All table sizes are byte counts.
    h = struct.unpack_from("<64I", metadata)
    if h[:2] != (0xFAB11BAF, 31): raise ValueError("Unexpected IL2CPP metadata")
    def table(i, layout):
        start, size = h[i:i+2]
        return list(struct.iter_unpack("<" + layout, metadata[start:start+size]))
    def name(index):
        pos = h[6] + index
        return metadata[pos:metadata.index(b"\x00", pos)].decode()
    image = next(r for r in table(42, "10i") if name(r[0]) == "Assembly-CSharp.dll")
    types, methods = table(40, "16i8H2I"), table(12, "7i4H")
    elf = ELFFile(BytesIO(binary))
    loads = [s for s in elf.iter_segments() if s["p_type"] == "PT_LOAD"]
    def convert(value, origin, dest):
        for seg in loads:
            delta = value - seg[origin]
            if 0 <= delta < seg["p_filesz"]: return seg[dest] + delta
        raise ValueError(f"Address outside ELF mappings: {value:x}")
    def offset(va):
        return convert(va, "p_vaddr", "p_offset")
    image_va = convert(binary.index(b"Assembly-CSharp.dll\x00"), "p_offset", "p_vaddr")
    redirects = {r["r_offset"]: r["r_addend"] for r in elf.get_section_by_name(".rela.dyn").iter_relocations() if r["r_info_type"] == 1027}
    def slots(module): return struct.unpack_from("<Q", binary, offset(module)+8)[0]
    candidates = [key for key, addend in redirects.items() if addend == image_va and key+16 in redirects and 0 < slots(key) < 20000]
    if len(candidates) != 1: raise ValueError("Ambiguous method table")
    module = candidates[0]
    addresses = {}
    for t in types[image[2]:image[2]+image[3]]:
        for m in methods[t[9]:t[9]+t[16]]:
            token_row = (m[6] & 0xffffff) - 1
            if not 0 <= token_row < slots(module): raise ValueError("Invalid method row")
            va = redirects.get(redirects[module+16] + token_row*8)
            if va: addresses[va] = f"{name(t[0])}.{name(m[0])}"
    decoder = Cs(CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN)
    ordered = sorted(addresses)
    result = []
    for i, va in enumerate(ordered[:-1]):
        if addresses[va] not in NATIVE: continue
        calls = []
        begin = offset(va)
        for op in decoder.disasm(binary[begin:begin+ordered[i+1]-va], va):
            if op.mnemonic in ("b", "bl") and op.op_str.startswith("#0x"):
                dest = int(op.op_str[1:], 16)
                if dest in addresses: calls.append({"site": hex(op.address), "op": op.mnemonic, "target": addresses[dest]})
        result.append({"method": addresses[va], "address": hex(va), "direct_game_edges": calls})
    return {"method_slots": slots(module), "selected_methods": result}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("xapk", type=Path)
    args = p.parse_args()
    content = args.xapk.read_bytes()
    digest = sha256(content).hexdigest()
    if digest != EXPECTED: p.exit(1, f"Different XAPK fingerprint ({digest}). This profile covers the supplied build 104.\n")
    with ZipFile(BytesIO(content)) as outer:
        with ZipFile(BytesIO(outer.read("com.aleson.casefiveanimatronicsfnaf.apk"))) as base:
            scene = scenes(base.read("assets/bin/Data/data.unity3d"))
            metadata = base.read("assets/bin/Data/Managed/Metadata/global-metadata.dat")
        with ZipFile(BytesIO(outer.read("config.arm64_v8a-104.apk"))) as arch:
            code = native(metadata, arch.read("lib/arm64-v8a/libil2cpp.so"))
    print(json.dumps({"sha256": digest, **scene, **code}, ensure_ascii=False, indent=2))
if __name__ == "__main__": main()
