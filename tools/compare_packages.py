"""Compare build metadata from the three supplied XAPKs without installing them."""
from pathlib import Path
import argparse, hashlib, io, json, re, struct, zipfile


def inspect(path):
    with path.open('rb') as src:
        digest = hashlib.file_digest(src, 'sha256').hexdigest()
    out = {'package': path.name, 'sha256': digest, 'architectures': []}
    with zipfile.ZipFile(path) as outer:
        for member in outer.namelist():
            if not member.endswith('.apk'):
                continue
            with zipfile.ZipFile(io.BytesIO(outer.read(member))) as apk:
                names = apk.namelist()
                out['architectures'].extend(n.split('/')[1] for n in names if n.endswith('/libil2cpp.so'))
                entry = 'assets/bin/Data/Managed/Metadata/global-metadata.dat'
                if entry not in names: continue
                b = apk.read(entry)
                h = struct.unpack_from('<64I', b)
                if h[:2] != (0xFAB11BAF, 31):
                    raise ValueError('This inspector supports IL2CPP metadata v31')
                st = b[h[6]:h[6]+h[7]]
                def string(i): return st[i:st.index(0,i)].decode()
                def table(i, fmt): return list(struct.iter_unpack('<'+fmt,b[h[i]:h[i]+h[i+1]]))
                images = table(42,'10i')
                types = table(40,'16i8H2I')
                methods = table(12,'7i4H')
                out['network_assemblies'] = []
                out['game_methods'] = {}
                for im in images:
                    image = string(im[0])
                    if re.search('photon|pun2|realtime|fusion|mirror',image,re.I):
                        out['network_assemblies'].append(image)
                    if image != 'Assembly-CSharp.dll': continue
                    for t in types[im[2]:im[2]+im[3]]:
                        callbacks = [string(m[0]) for m in methods[t[9]:t[9]+t[16]]]
                        net = [s for s in callbacks if s in ('OnPhotonSerializeView','OnJoinedRoom','OnLeftRoom','OnPlayerEnteredRoom','OnConnectedToMaster','OnOwnershipTransfered','OnRoomListUpdate')]
                        if net: out['game_methods'][string(t[0])] = sorted(set(net))
    return out


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('xapk', type=Path, nargs='+')
    print(json.dumps([inspect(p) for p in parser.parse_args().xapk],indent=2))
