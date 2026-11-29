import io
import plistlib
from pathlib import Path
import struct
import sys
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from inspect_ipa import inspect


def macho(cpu, cryptid):
    return (struct.pack("<8I", 0xfeedfacf, cpu, 0, 2, 1, 24, 0, 0) +
            struct.pack("<6I", 0x2c, 24, 56, 4, cryptid, 0) + b"TEST")


def make_ipa(executable, framework):
    archive = io.BytesIO()
    app = "Payload/Test.app"
    with zipfile.ZipFile(archive, "w") as z:
        z.writestr(app + "/Info.plist", plistlib.dumps({"CFBundleExecutable": "Test"}))
        z.writestr(app + "/Test", executable)
        z.writestr(app + "/Frameworks/UnityFramework.framework/UnityFramework", framework)
        z.writestr(app + "/Data/Managed/Metadata/global-metadata.dat", struct.pack("<II", 0xfab11baf, 27))
        z.writestr(app + "/Data/data.unity3d", b"UnityFS\0" + struct.pack(">I", 6) + b"5.x.x\x002020.3.3f1\0")
    return archive


class TestInspection(unittest.TestCase):
    def test_thin_and_fat(self):
        a, b = macho(0x100000c, 1), macho(0x1000007, 0)
        header = struct.pack(">II", 0xcafebabe, 2)
        table = struct.pack(">5I", 0x100000c, 0, 48, len(a), 0) + struct.pack(">5I", 0x1000007, 0, 48+len(a), len(b), 0)
        result = inspect(make_ipa(a, header + table + a + b))
        single, multiple = result["executables"].values()
        self.assertEqual(single[0]["ranges"], [{"slice_offset":56, "size":4, "cryptid":1}])
        self.assertEqual([(s["architecture"], s["declares_encryption"]) for s in multiple], [("arm64",True),("x86_64",False)])
        self.assertEqual(result["unity_bundle_revision"], "2020.3.3f1")
        self.assertEqual(result["metadata_version"], 27)

    def test_truncated_range(self):
        bad = macho(0x100000c, 1)[:-4]
        with self.assertRaisesRegex(ValueError, "range exceeds slice"):
            inspect(make_ipa(bad,bad))


if __name__ == "__main__":
    unittest.main()
