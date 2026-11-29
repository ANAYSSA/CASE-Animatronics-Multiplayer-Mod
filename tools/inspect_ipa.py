"""Inspect app identity, declared Mach-O encryption and Unity versions without executing the IPA."""
import argparse
import json
from pathlib import Path, PurePosixPath
import plistlib
import re
import struct
import zipfile


MACH_HEADERS = {
    bytes.fromhex("cffaedfe"): ("<", 32), bytes.fromhex("cefaedfe"): ("<", 28),
    bytes.fromhex("feedfacf"): (">", 32), bytes.fromhex("feedface"): (">", 28),
}
FAT_HEADERS = {
    bytes.fromhex("cafebabe"): (">", False), bytes.fromhex("cafebabf"): (">", True),
    bytes.fromhex("bebafeca"): ("<", False), bytes.fromhex("bfbafeca"): ("<", True),
}
ARCHITECTURES = {0x100000c: "arm64", 0xc: "arm", 0x1000007: "x86_64", 7: "x86"}


def exact(stream, length):
    data = stream.read(length)
    if len(data) != length:
        raise ValueError("Unexpected end of file")
    return data


def slice_info(stream, offset, size):
    stream.seek(offset)
    magic = exact(stream, 4)
    if magic not in MACH_HEADERS:
        raise ValueError("Unrecognized Mach-O slice")
    order, header_size = MACH_HEADERS[magic]
    if header_size > size:
        raise ValueError("Short Mach-O header")
    header = exact(stream, header_size - 4)
    cpu, subtype, _, count, commands_size = struct.unpack_from(order + "5I", header)
    if count > 65535 or commands_size > 32 * 1024 * 1024 or header_size + commands_size > size:
        raise ValueError("Invalid load-command table")
    commands = exact(stream, commands_size)
    pos = 0
    ranges = []
    for _ in range(count):
        if pos + 8 > commands_size:
            raise ValueError("Missing load command")
        command, length = struct.unpack_from(order + "II", commands, pos)
        if length < 8 or pos + length > commands_size:
            raise ValueError("Invalid load command length")
        if command in (0x21, 0x2c):
            min_length = 20 if command == 0x21 else 24
            if length < min_length:
                raise ValueError("Short encryption command")
            start, length_bytes, cryptid = struct.unpack_from(order + "III", commands, pos + 8)
            if start + length_bytes > size:
                raise ValueError("Encryption range exceeds slice")
            ranges.append({"slice_offset": start, "size": length_bytes, "cryptid": cryptid})
        pos += length
    if pos != commands_size:
        raise ValueError("Unaccounted load-command bytes")
    ids = [region["cryptid"] for region in ranges]
    return {"architecture": ARCHITECTURES.get(cpu, hex(cpu)), "subtype": subtype,
            "cryptid": ids, "declares_encryption": any(ids), "ranges": ranges}


def inspect_macho(archive, name):
    info = archive.getinfo(name)
    with archive.open(info) as stream:
        magic = exact(stream, 4)
        if magic not in FAT_HEADERS:
            return [slice_info(stream, 0, info.file_size)]
        order, wide = FAT_HEADERS[magic]
        count, = struct.unpack(order + "I", exact(stream, 4))
        if not 1 <= count <= 64:
            raise ValueError("Invalid fat slice count")
        row_size = 32 if wide else 20
        regions = []
        for _ in range(count):
            row = exact(stream, row_size)
            offset, length = struct.unpack_from(order + ("QQ" if wide else "II"), row, 8)
            if offset < 8 + count * row_size or length < 28 or offset + length > info.file_size:
                raise ValueError("Invalid fat slice range")
            regions.append((offset, length))
        ordered = sorted(regions)
        if any(a + length > b for (a, length), (b, _) in zip(ordered, ordered[1:])):
            raise ValueError("Overlapping Mach-O slices")
        return [slice_info(stream, offset, size) for offset, size in regions]


def inspect(path):
    with zipfile.ZipFile(path) as archive:
        names = archive.namelist()
        plists = [name for name in names if re.fullmatch(r"Payload/[^/]+\.app/Info\.plist", name)]
        if len(plists) != 1:
            raise ValueError("Expected exactly one top-level application")
        plist_name = plists[0]
        if archive.getinfo(plist_name).file_size > 4 * 1024 * 1024:
            raise ValueError("Oversized Info.plist")
        plist = plistlib.loads(archive.read(plist_name))
        app = str(PurePosixPath(plist_name).parent)
        executable = plist["CFBundleExecutable"]
        if not isinstance(executable, str) or executable in ("", ".", "..") or PurePosixPath(executable).name != executable:
            raise ValueError("Invalid executable name")
        targets = [app + "/" + executable]
        framework = app + "/Frameworks/UnityFramework.framework/UnityFramework"
        if framework in names:
            targets.append(framework)
        if any(names.count(name) != 1 for name in targets):
            raise ValueError("Missing or duplicate executable")
        result = {"identifier": plist.get("CFBundleIdentifier"), "version": plist.get("CFBundleShortVersionString"),
                  "build": plist.get("CFBundleVersion"), "minimum_os": plist.get("MinimumOSVersion"),
                  "executables": {name: inspect_macho(archive, name) for name in targets}}
        metadata = [n for n in names if n.startswith(app + "/") and n.endswith("/Metadata/global-metadata.dat")]
        result["unity_metadata"] = bool(metadata)
        if len(metadata) == 1:
            with archive.open(metadata[0]) as stream:
                head = stream.read(8)
            if len(head) == 8 and head[:4] == bytes.fromhex("af1bb1fa"):
                result["metadata_version"], = struct.unpack_from("<I", head, 4)
        bundle = app + "/Data/data.unity3d"
        if bundle in names:
            with archive.open(bundle) as stream:
                head = stream.read(256)
            if head.startswith(b"UnityFS\0") and len(head) >= 12:
                versions = head[12:].split(b"\0", 2)
                if len(versions) == 3 and re.fullmatch(rb"[0-9]{1,4}\.[0-9]+\.[0-9]+[abfp][0-9]+", versions[1]):
                    result["unity_bundle_revision"] = versions[1].decode("ascii")
        return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ipa", type=Path)
    try:
        print(json.dumps(inspect(parser.parse_args().ipa), indent=2))
    except (OSError, KeyError, ValueError, zipfile.BadZipFile, plistlib.InvalidFileException) as exc:
        parser.exit(1, f"IPA inspection failed: {exc}\n")
