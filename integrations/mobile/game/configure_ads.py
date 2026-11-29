"""Set the copied player's serialized CAS initialization flags to AdFlags.None before SDK startup."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct

import lz4.block
import UnityPy


# These fingerprints cover the complete original, decompressed ZIP member.
PROFILES = {
    "android": ("7a573ade82595afe083b25b67e4bc7487793f89d06fe9d4822001d23926b34ee", "CASSettingsAndroid", 8, 0x243),
    "ios": ("44d7059931c0934d19445de1492a856bdb891ffd013ced0db3c376d320c0a566", "CASSettingsiOS", 7, 0x43),
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def align16(value):
    return (value + 15) & ~15


def unpack_block(payload, size, flags):
    if flags == 0:
        require(len(payload) == size, "Invalid stored UnityFS block")
        return payload
    require(flags in (2, 3), "Unsupported UnityFS compression")
    return lz4.block.decompress(payload, uncompressed_size=size)


def pack_block(payload, flags):
    if flags == 0:
        return payload
    return lz4.block.compress(payload, mode="high_compression", compression=9, store_size=False)


class Bundle:
    def __init__(self, data, platform):
        self.data = data
        expected_version, expected_flags = PROFILES[platform][2:]
        require(data.startswith(b"UnityFS\0") and struct.unpack_from(">I", data, 8)[0] == expected_version,
                "Unexpected UnityFS header version")
        pos = data.index(0, 12) + 1
        self.header = pos = data.index(0, pos) + 1
        total, size, raw_size, self.flags = struct.unpack_from(">QIII", data, pos)
        require(total == len(data) and self.flags == expected_flags and 0 < raw_size < 65536,
                "Unexpected UnityFS layout")
        self.table_start = align16(pos + 20)
        end_table = self.table_start + size
        self.first = align16(end_table) if self.flags & 0x200 else end_table
        self.table = unpack_block(data[self.table_start:end_table], raw_size, self.flags & 63)
        require(self.table[:16] == bytes(16), "Unsupported UnityFS content hash")
        count, = struct.unpack_from(">I", self.table, 16)
        require(0 < count < 4096 and 20 + count * 10 < raw_size, "Unexpected UnityFS block count")
        self.blocks = []
        raw_offset, packed_offset = 0, self.first
        for i in range(count):
            raw_len, packed_len, flags = struct.unpack_from(">IIH", self.table, 20 + i * 10)
            require(0 < raw_len <= 131072 and 0 < packed_len <= 132000 and flags in (0, 2, 3),
                    "Unexpected UnityFS block format")
            self.blocks.append((raw_offset, raw_len, packed_offset, packed_len, flags))
            raw_offset += raw_len
            packed_offset += packed_len
        require(packed_offset == len(data), "UnityFS payload size differs from index")
        offset = 20 + count * 10
        nodes, = struct.unpack_from(">I", self.table, offset)
        offset += 4
        self.resources = None
        for _ in range(nodes):
            start, length, _ = struct.unpack_from(">QQI", self.table, offset)
            end = self.table.index(0, offset + 20)
            if self.table[offset + 20:end] == b"resources.assets":
                require(self.resources is None, "Duplicate resources.assets")
                self.resources = (start, length)
            offset = end + 1
        require(self.resources is not None and offset == len(self.table), "Invalid UnityFS directory")

    def plain(self, index):
        _, raw_len, pos, length, flags = self.blocks[index]
        return unpack_block(self.data[pos:pos + length], raw_len, flags)


def locate(original, platform):
    data = original.data
    digest, expected = PROFILES[platform][:2]
    require(sha256(data).hexdigest() == digest, "Unrecognized original Unity data for " + platform)
    env = UnityPy.load(data)
    assets = next(a for a in env.assets if a.name == "resources.assets")
    matches = []
    for obj in assets.objects.values():
        if obj.type.name != "MonoBehaviour":
            continue
        settings = obj.read(check_read=False)
        if settings.m_Name != expected:
            continue
        script = settings.m_Script.read()
        require(script.m_ClassName == "CASInitSettings" and script.m_Namespace == "CAS",
                "Unexpected CAS settings script")
        raw = obj.get_raw_data()
        # Unity's MonoBehaviour header ends with its aligned UTF-8 name. CAS serializes
        # testAdMode, managerIds (array of aligned strings), then the allowedAdFlags int.
        name_len, = struct.unpack_from("<I", raw, 28)
        require(raw[32:32 + name_len] == expected.encode(), "CAS settings name differs")
        pos = 32 + ((name_len + 3) & ~3)
        _, managers = struct.unpack_from("<ii", raw, pos)
        require(managers == 1, "Unexpected number of CAS manager configurations")
        pos += 8
        length, = struct.unpack_from("<I", raw, pos)
        pos += 4 + ((length + 3) & ~3)
        require(struct.unpack_from("<i", raw, pos)[0] == 6, "Unexpected original CAS allowedAdFlags")
        node_start, node_length = original.resources
        require(obj.byte_start + len(raw) <= node_length, "Invalid CAS object offset")
        absolute = node_start + obj.byte_start + pos
        for i, (start, size, _, _, _) in enumerate(original.blocks):
            if start <= absolute < start + size:
                offset = absolute - start
                require(offset >= pos and offset - pos + len(raw) <= size and
                        original.plain(i)[offset - pos:offset - pos + len(raw)] == raw,
                        "Serialized CAS object disagrees with UnityFS block map")
                matches.append((i, offset))
                break
    require(len(matches) == 1, "Expected one serialized CAS settings object")
    return matches[0]


def check(original, result, platform, index, flag_offset):
    updated = Bundle(result, platform)
    header = original.header
    require(original.data[:header] == result[:header] and
            original.data[header + 12:original.table_start] == result[header + 12:updated.table_start],
            "Unrelated UnityFS header fields changed")
    size_at = 20 + index * 10 + 4
    require(original.table[:size_at] == updated.table[:size_at] and
            original.table[size_at + 4:] == updated.table[size_at + 4:],
            "Unrelated block or file directory metadata changed")
    for i in range(len(original.blocks)):
        expected = original.plain(i)
        if i == index:
            expected = expected[:flag_offset] + bytes(4) + expected[flag_offset + 4:]
        require(updated.plain(i) == expected, f"Unexpected change in decompressed UnityFS block {i}")


def verify_ads(original_data, output_data, platform):
    """Verify all decompressed blocks and the complete object/file directory against the known original."""
    original = Bundle(original_data, platform)
    check(original, output_data, platform, *locate(original, platform))


def configure_ads(original_data, platform):
    """Return the copied data.unity3d after disabling CAS formats in its serialized startup configuration."""
    original = Bundle(original_data, platform)
    index, offset = locate(original, platform)
    block = bytearray(original.plain(index))
    struct.pack_into("<i", block, offset, 0)
    _, _, start, length, flags = original.blocks[index]
    replacement = pack_block(bytes(block), flags)
    table = bytearray(original.table)
    struct.pack_into(">I", table, 20 + index * 10 + 4, len(replacement))
    packed_table = pack_block(bytes(table), original.flags & 63)
    header = bytearray(original.data[:original.table_start])
    first = len(header) + len(packed_table)
    padding = bytes(align16(first) - first) if original.flags & 0x200 else b""
    total = first + len(padding) + len(original.data) - original.first - length + len(replacement)
    struct.pack_into(">QI", header, original.header, total, len(packed_table))
    result = b"".join((header, packed_table, padding, original.data[original.first:start],
                       replacement, original.data[start + length:]))
    check(original, result, platform, index, offset)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=PROFILES)
    parser.add_argument("original", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--verify", action="store_true", help="verify an existing output")
    args = parser.parse_args()
    if args.verify:
        verify_ads(args.original.read_bytes(), args.output.read_bytes(), args.platform)
    else:
        converted = configure_ads(args.original.read_bytes(), args.platform)
        with args.output.open("xb") as dest:
            dest.write(converted)
