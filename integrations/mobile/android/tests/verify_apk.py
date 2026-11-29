#!/usr/bin/env python3
"""Compare a built CASE co-op APK against the owner-supplied XAPK, member by member."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build_apk import ABIS, ACTIVITY, FINGERPRINT, GAME_DATA, NOTICES, ORIGINAL, PACKAGE, REQUIRED_ASSETS, digest, manifest, remove_signature, resource_namespace
from configure_ads import verify_ads

def file_hash(archive,name):
    h=hashlib.sha256()
    with archive.open(name) as f:
        for part in iter(lambda:f.read(1<<20),b''):h.update(part)
    return h.hexdigest()

def verify(xapk,apk,build_tools):
    assert digest(xapk)==FINGERPRINT, 'Wrong original archive'
    declared=0
    with zipfile.ZipFile(xapk) as parent, zipfile.ZipFile(apk) as result:
        names=result.namelist()
        assert len(set(names))==len(names),'Duplicate output members'
        for name, source in NOTICES.items():
            assert result.read("assets/casecoop-notices/" + name) == source.read_bytes(), name
        with zipfile.ZipFile(io.BytesIO(parent.read(ORIGINAL+'.apk'))) as base:
            assert result.read('AndroidManifest.xml')==manifest(base.read('AndroidManifest.xml'))
            assert result.read('resources.arsc')==resource_namespace(base.read('resources.arsc'))
            verify_ads(base.read(GAME_DATA),result.read(GAME_DATA),"android")
            for item in base.namelist():
                if item in ('AndroidManifest.xml','resources.arsc',GAME_DATA) or remove_signature(item):continue
                assert file_hash(base,item)==file_hash(result,item),item
                declared+=1
            assert 'classes7.dex' not in base.namelist() and result.read('classes7.dex')[:4]==b'dex\n'
        for abi,(split,_,_) in ABIS.items():
            with zipfile.ZipFile(io.BytesIO(parent.read(split))) as orig:
                for item in orig.namelist():
                    if item.startswith('lib/'+abi+'/'):
                        assert file_hash(orig,item)==file_hash(result,item),item
                        declared+=1
                for lib in ['libcasecoop_net.so','libcasecoop_android.so']:
                    assert result.read(f'lib/{abi}/{lib}')[:4]==b'\x7fELF'
        index=json.loads(result.read('assets/casecoop-index.json'))
        assert REQUIRED_ASSETS.issubset({x['path'] for x in index['files']})
        for e in index['files']:
            path='assets/casecoop/'+e['path']
            assert file_hash(result,path)==e['sha256'] and result.getinfo(path).file_size==e['size']
    badging=subprocess.check_output([str(build_tools/'aapt'),'dump','badging',str(apk)],text=True)
    package_line = next(line for line in badging.splitlines() if line.startswith('package:'))
    assert f"name='{PACKAGE}'" in package_line and "versionCode='105'" in package_line and "versionName='1.69'" in package_line, 'Wrong alpha.2 app version'
    assert f"launchable-activity: name='{ACTIVITY}'" in badging
    subprocess.run([str(build_tools/'apksigner'),'verify','--min-sdk-version','22',str(apk)],check=True)
    subprocess.run([str(build_tools/'zipalign'),'-c','-P','16','4',str(apk)],check=True)
    print(f'{declared} original package members byte-identical. Verified CAS settings change, launcher, both ABIs, cast assets, notices, alignment and APK signatures.')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('xapk',type=Path);parser.add_argument('apk',type=Path);parser.add_argument('--build-tools',type=Path,required=True)
    args=parser.parse_args();verify(args.xapk,args.apk,args.build_tools)
