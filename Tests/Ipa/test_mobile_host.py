from hashlib import sha256
from importlib import util
from pathlib import Path
import plistlib
import struct
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[2]
spec = util.spec_from_file_location('case_ios_build', ROOT / 'integrations/mobile/ios/build.py')
build = util.module_from_spec(spec)
spec.loader.exec_module(build)


def arm64(cryptid):
    return struct.pack('<8I', 0xfeedfacf, 0x100000c, 0, 2, 1, 24, 0, 0) + struct.pack('<6I', 0x2c, 24, 56, 4, cryptid, 0) + b'TEST'


class TestMobileHost(unittest.TestCase):
    def test_create_independent_process(self):
        with tempfile.TemporaryDirectory() as scratch:
            work = Path(scratch)
            source, output = work / 'input.ipa', work / 'Independent.app'
            output.mkdir()
            prefix = 'Payload/Game.app/'
            framework = 'Frameworks/UnityFramework.framework/UnityFramework'
            plist = {'CFBundleIdentifier': build.GAME_ID, 'CFBundleExecutable': 'Game', 'CFBundleVersion': '13',
                     'CFBundleShortVersionString': '1.0.3', 'NSBonjourServices': ['_other._tcp']}
            scene = b'test scene'
            metadata = struct.pack('<II', 0xfab11baf, 27)
            with ZipFile(source, 'w') as archive:
                for name, data in {'Info.plist': plistlib.dumps(plist), 'Game': arm64(0), framework: arm64(0),
                                   '_CodeSignature/CodeResources': b'old', 'embedded.mobileprovision': b'old',
                                   'Data/data.unity3d': scene, 'Data/Managed/Metadata/global-metadata.dat': metadata}.items():
                    archive.writestr(prefix + name, data)
            with patch.object(build, 'DATA_HASH', sha256(scene).hexdigest()), patch.object(build, 'META_HASH', sha256(metadata).hexdigest()):
                build.copy_game(source, output, build.APP_ID)
            manifest = plistlib.loads((output / 'Info.plist').read_bytes())
            self.assertEqual((manifest['CFBundleIdentifier'], manifest['CFBundleExecutable']), (build.APP_ID, 'CaseCoopHost'))
            self.assertEqual(manifest['CFBundleShortVersionString'], '1.0.4')
            self.assertEqual(manifest['CFBundleVersion'], '14')
            config = manifest['UIApplicationSceneManifest']['UISceneConfigurations']['UIWindowSceneSessionRoleApplication'][0]
            self.assertEqual(config['UISceneDelegateClassName'], 'CaseStationScene')
            self.assertEqual(manifest['NSBonjourServices'], ['_other._tcp', '_casecoop._tcp'])
            self.assertEqual((output / framework).read_bytes(), arm64(0))
            self.assertFalse(any((output / old).exists() for old in ('Game', '_CodeSignature', 'embedded.mobileprovision')))

    def test_reject_retail_identifier_and_encrypted_input(self):
        for identifier in (build.GAME_ID, build.GAME_ID.upper()):
            with self.assertRaisesRegex(ValueError, 'separate'):
                build.require_id(identifier)
        report = {'identifier': build.GAME_ID, 'version': '1.0.3', 'build': '13', 'metadata_version': 27,
                  'executables': {name: [{'architecture': 'arm64', 'cryptid': [cryptid]}]
                                  for name, cryptid in [('Game', 0), ('UnityFramework', 1)]}}
        with patch.object(build, 'inspect', return_value=report), self.assertRaisesRegex(ValueError, 'cryptid already 0'):
            build.copy_game(None, None, build.APP_ID)


if __name__ == '__main__':
    unittest.main()
