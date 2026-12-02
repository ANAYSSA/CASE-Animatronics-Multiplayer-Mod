#!/usr/bin/env python3
"""Build a separate, locally signed universal CASE 104 APK from the owner's original XAPK."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import io
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parent
PROJECT = ROOT.parents[2]
sys.path.insert(0, str(ROOT.parent / "game"))
from configure_ads import configure_ads
GAME_DATA = "assets/bin/Data/data.unity3d"
NOTICES = {
    "Case-Coop-MIT.txt": PROJECT / "LICENSE",
    "Rocketbox-MIT.md": PROJECT / "Packages/com.casecoop.lan/Third Party Notices.md",
    "nlohmann-json-MIT.txt": ROOT.parent / "game/vendor/LICENSE.json",
    "Go-BSD.txt": ROOT.parent / "network/LICENSE-Go.txt",
}
ORIGINAL = "com.aleson.casefiveanimatronicsfnaf"
PACKAGE = "com.casecoop.station.multiplayer104"
ORIGINAL_ACTIVITY = "com.unity3d.player.UnityPlayerActivity"
ACTIVITY = "com.unity3d.player.CaseCoopLanActivity"
FINGERPRINT = "4141263c1c130327b5167b44137c5cf79b24a35b88a13107dc8214386b1c94c3"
ABIS = {
    "arm64-v8a": ("config.arm64_v8a-104.apk", "aarch64-linux-android", "android-arm64"),
    "armeabi-v7a": ("config.armeabi_v7a-104.apk", "armv7a-linux-androideabi", "android-arm"),
}
REQUIRED_ASSETS = {c+s for c in ("Patrol","Security","Officer","Investigator") for s in (".ccm",".png")}

def digest(path):
    h=hashlib.sha256()
    with path.open("rb") as f:
        for b in iter(lambda:f.read(1<<20), b""): h.update(b)
    return h.hexdigest()

def manifest(original):
    """Adjust the verified binary XML's launcher, private application ID and bundle layout."""
    b=bytearray(original)
    chunk,header,total=struct.unpack_from("<HHI",b)
    if (chunk,header,total)!=(3,8,len(b)): raise ValueError("Android binary manifest required")
    pool, header_size, pool_size,n,styles,flags,strings,style_start=struct.unpack_from("<HH6I",b,8)
    if pool!=1 or flags & 0x100 or styles or style_start: raise ValueError("Unexpected build-104 string pool")
    names=[]
    for i in range(n):
        rel=struct.unpack_from("<I",b,8+header_size+4*i)[0]
        a=8+strings+rel
        length=struct.unpack_from("<H",b,a)[0]
        if length & 0x8000: raise ValueError("Unexpected wide string")
        src=bytes(b[a+2:a+2+2*length]).decode("utf-16-le")
        dst=src.replace(ORIGINAL,PACKAGE)
        if src==ORIGINAL_ACTIVITY: dst=ACTIVITY
        if src=="base__abi": dst="CASE CoOp"
        if len(src)!=len(dst): raise ValueError("String table size mismatch")
        b[a+2:a+2+2*length]=dst.encode("utf-16-le")
        names.append(dst)
    label=names.index("CASE CoOp")
    # Append a string so changing the mod version cannot change another attribute
    # that shares the retail version's string-pool index.
    version_name = "1.71"
    encoded = version_name.encode("utf-16-le")
    pool_data = bytearray(b[8:8+pool_size])
    table_end = header_size + 4*n
    pool_data[table_end:table_end] = struct.pack("<I", pool_size - strings)
    pool_data.extend(struct.pack("<H", len(encoded)//2) + encoded + b"\0\0")
    pool_data.extend(b"\0" * (-len(pool_data) % 4))
    struct.pack_into("<I", pool_data, 4, len(pool_data))
    struct.pack_into("<I", pool_data, 8, n+1)
    struct.pack_into("<I", pool_data, 16, flags & ~1)
    struct.pack_into("<I", pool_data, 20, strings+4)
    def string(i): return names[i] if i!=0xffffffff else None
    body=bytearray(b[:8])+pool_data
    off=8+pool_size
    changed=set()
    while off<len(b):
        tag,hs,size=struct.unpack_from("<HHI",b,off)
        if size<hs or size>len(b)-off: raise ValueError("Bad XML chunk")
        ch=bytearray(b[off:off+size]); off+=size
        if tag==0x0102:
            elem=string(struct.unpack_from("<I",ch,20)[0])
            attr_start,width,count=struct.unpack_from("<HHH",ch,24)
            if width!=20:raise ValueError("Unexpected attribute size")
            start=16+attr_start
            attrs=[]
            for i in range(count):
                a=bytearray(ch[start+i*width:start+(i+1)*width]);key=string(struct.unpack_from("<I",a,4)[0])
                kind=a[15];raw=struct.unpack_from("<I",a,16)[0]
                attrs.append((key,string(raw) if kind==3 else None,a))
            named=next((val for key,val,_ in attrs if key=="name"),None)
            retained=[]
            for key,val,a in attrs:
                if elem=="manifest" and key=="versionName":
                    if val!="1.68":raise ValueError("Expected original Android version name")
                    struct.pack_into("<I",a,8,n)
                    struct.pack_into("<I",a,16,n)
                    changed.add(key)
                if elem=="manifest" and key=="versionCode":
                    if a[15]!=0x10 or struct.unpack_from("<I",a,16)[0]!=104:
                        raise ValueError("Expected original Android version code")
                    struct.pack_into("<I",a,16,107)
                    changed.add(key)
                if elem=="manifest" and key in ("requiredSplitTypes","splitTypes"):
                    changed.add(key);continue
                if key=="label" and (elem=="application" or (elem=="activity" and named==ACTIVITY)):
                    struct.pack_into("<I",a,8,label);a[15]=3;struct.pack_into("<I",a,16,label);changed.add(elem+"-label")
                if elem=="meta-data" and named=="com.android.vending.splits.required" and key=="value":
                    if a[15]!=0x12:raise ValueError("Expected split-requirement boolean")
                    struct.pack_into("<I",a,16,0);changed.add("vending")
                retained.append(a)
            if len(retained)!=count:
                if any(struct.unpack_from("<3H",ch,30)):raise ValueError("Indexed root attributes")
            ch=ch[:start]+b"".join(retained)+ch[start+count*width:]
            struct.pack_into("<H",ch,28,len(retained));struct.pack_into("<I",ch,4,len(ch))
        body.extend(ch)
    if changed!={"requiredSplitTypes","splitTypes","application-label","activity-label","vending","versionCode","versionName"}:
        raise ValueError(f"Unexpected build-104 manifest fields: {changed}")
    struct.pack_into("<I",body,4,len(body))
    return bytes(body)

def resource_namespace(original):
    # Resource lookups by name use the runtime package ID. Keep every resource ID and value intact.
    data=bytearray(original)
    kind,off,total,packages=struct.unpack_from("<HHII",data)
    if kind!=2 or total!=len(data) or packages!=1:raise ValueError("Unexpected build-104 resources")
    changed=0
    while off<total:
        tag,header,size=struct.unpack_from("<HHI",data,off)
        if size<header or off+size>total:raise ValueError("Invalid resource chunk")
        if tag==0x200:
            name=bytes(data[off+12:off+268]).decode("utf-16-le").rstrip("\0")
            if name!=ORIGINAL:raise ValueError("Unexpected resource package")
            data[off+12:off+268]=(PACKAGE.encode("utf-16-le")).ljust(256,b"\0")
            changed+=1
        off+=size
    if changed!=1:raise ValueError("Missing application resource package")
    return bytes(data)

def run(*command,env=None,cwd=None):
    subprocess.run([str(c) for c in command],check=True,env=env,cwd=cwd)

def compile_dex(tmp,args):
    classes=tmp/"classes";stubs=tmp/"stubs";dex=tmp/"dex"
    for p in (classes,stubs,dex):p.mkdir()
    javac=Path(args.java_home)/"bin/javac" if args.java_home else Path("javac")
    opts=["-encoding","UTF-8","-Xlint:-options","--release","8"]
    run(javac,*opts,"-cp",args.android_jar,"-d",stubs,*sorted((ROOT/"stubs").rglob("*.java")))
    browser = PROJECT / "tools/android-nsd/src/org/casecoop/discovery/RoomBrowser.java"
    run(javac,*opts,"-cp",os.pathsep.join(map(str,(args.android_jar,stubs))),"-d",classes,browser,*sorted((ROOT/"src").rglob("*.java")))
    env=os.environ.copy()
    if args.java_home:env["JAVA_HOME"]=str(args.java_home)
    run(args.build_tools/"d8","--release","--min-api","22","--lib",args.android_jar,"--classpath",stubs,"--output",dex,*sorted(classes.rglob("*.class")),env=env)
    return dex/"classes.dex"

def compile_native(tmp,args,abi):
    _,target,network=ABIS[abi]
    bins=list(args.ndk.glob("toolchains/llvm/prebuilt/*/bin"))
    if len(bins)!=1: raise ValueError("NDK toolchain required")
    compiler=bins[0]/(target+"22-clang++")
    game=tmp/"game";net=ROOT.parent/"network"
    sources=sorted(game.glob("*.cpp"))
    if not sources: raise ValueError("Shared CASE gameplay module missing")
    d=tmp/abi;d.mkdir()
    transport=args.network/network/"libcasecoop_net.so"
    if not transport.is_file():raise ValueError(f"Missing {transport}")
    output=d/"libcasecoop_android.so"
    run(compiler,"-std=c++17","-O2",f"-ffile-prefix-map={game}=game",f"-ffile-prefix-map={PROJECT}=case-coop","-ffunction-sections","-fdata-sections","-fvisibility=hidden","-fPIC","-shared","-static-libstdc++",
        "-Wl,--gc-sections","-Wl,--no-undefined","-Wl,-z,max-page-size=16384","-Wl,-soname,libcasecoop_android.so",
        "-I"+str(game),"-I"+str(net),ROOT/"case_android.cpp",*sources,"-L"+str(transport.parent),"-lcasecoop_net","-llog","-ldl","-o",output)
    run(bins[0]/"llvm-strip","--strip-unneeded",output)
    return (output,transport)

def remove_signature(name):
    return (name=="stamp-cert-sha256" or bool(re.fullmatch(r"META-INF/(?:MANIFEST\.MF|[^/]+\.(?:RSA|DSA|EC|SF))",name,re.I)))

def transfer(z,entry,out):
    with z.open(entry) as src,out.open(entry,"w") as dst: shutil.copyfileobj(src,dst,1<<20)

def menu_skin(base):
    import UnityPy
    env=UnityPy.load(base.read(GAME_DATA))
    assets=next(a for a in env.assets if a.name=="sharedassets1.assets")
    result={}
    textures={"bg_btn":"menu.png","button":"action.png"}
    for obj in assets.objects.values():
        if obj.type.name not in ("Font","Sprite"):continue
        v=obj.read()
        if obj.type.name=="Font" and v.m_Name=="Jovanny Lemonad - Bender-Bold":
            result["menu.ttf"]=bytes(v.m_FontData)
        if obj.type.name=="Sprite" and v.m_Name in textures:
            image=v.m_RD.texture.read().image
            rect=v.m_RD.textureRect
            if (rect.x,rect.y,rect.width,rect.height)!=(0,0,*image.size):raise ValueError("Unexpected build-104 menu texture rectangle")
            b=io.BytesIO();image.save(b,format="PNG");result[textures[v.m_Name]]=b.getvalue()
    if set(result)!={"menu.ttf","menu.png","action.png"}:raise ValueError("Stock menu art or font missing")
    for i in range(4):
        result[f"portrait-{i}.png"]=(ROOT.parent/"portraits"/f"{i}.png").read_bytes()
    return result

def bundled_game(xapk,tmp,merged,dex,libs,assets):
    copied=set()
    with zipfile.ZipFile(xapk) as outer:
        files=[ORIGINAL+".apk"]+[v[0] for v in ABIS.values()]
        if set(outer.namelist())!=set(files): raise ValueError("Unexpected XAPK entries")
        for name in files:
            with outer.open(name) as src,(tmp/name).open("wb") as dst:shutil.copyfileobj(src,dst,1<<20)
    with zipfile.ZipFile(merged,"w") as out:
        for name, source in NOTICES.items():
            out.write(source, "assets/casecoop-notices/" + name, zipfile.ZIP_DEFLATED)
        with zipfile.ZipFile(tmp/files[0]) as base:
            for name,data in menu_skin(base).items():out.writestr("assets/case-menu/"+name,data,zipfile.ZIP_DEFLATED)
            for entry in base.infolist():
                n=entry.filename
                if remove_signature(n): continue
                if n=="AndroidManifest.xml":out.writestr(entry,manifest(base.read(entry)))
                elif n=="resources.arsc":out.writestr(entry,resource_namespace(base.read(entry)))
                elif n==GAME_DATA:out.writestr(entry,configure_ads(base.read(entry),"android"))
                else:transfer(base,entry,out)
                copied.add(n)
        if "classes6.dex" not in copied or "classes7.dex" in copied:raise ValueError("Unexpected dex layout")
        out.write(dex,"classes7.dex",zipfile.ZIP_DEFLATED)
        for abi,(name,_,_) in ABIS.items():
            with zipfile.ZipFile(tmp/name) as split:
                for entry in split.infolist():
                    n=entry.filename
                    if not n.startswith("lib/"+abi+"/"):continue
                    if n in copied:raise ValueError(f"Duplicate {n}")
                    transfer(split,entry,out);copied.add(n)
            for lib in libs[abi]:
                n=f"lib/{abi}/{lib.name}"
                if n in copied:raise ValueError(f"Duplicate {n}")
                out.write(lib,n,zipfile.ZIP_STORED);copied.add(n)
        asset_files=sorted(p for p in assets.rglob("*") if p.is_file())
        if not REQUIRED_ASSETS.issubset({p.name for p in asset_files}):raise ValueError("Cooked CASE cast incomplete")
        index=[]
        for f in asset_files:
            name=f.relative_to(assets).as_posix();key="assets/casecoop/"+name
            if key in copied or name.startswith(".") or f.is_symlink():raise ValueError(f"Unexpected asset {name}")
            index.append(dict(path=name,sha256=digest(f),size=f.stat().st_size))
            out.write(f,key,zipfile.ZIP_DEFLATED)
        rev=hashlib.sha256(json.dumps(index,sort_keys=True).encode()).hexdigest()
        out.writestr("assets/casecoop-index.json",json.dumps(dict(revision=rev,files=index)),zipfile.ZIP_DEFLATED)

def signing(args):
    env=os.environ.copy()
    if args.java_home:env["JAVA_HOME"]=str(args.java_home)
    home=args.signing_dir
    home.mkdir(mode=0o700,parents=True,exist_ok=True)
    store=home/"case-local.p12";pw=home/"case-local.password"
    if store.exists()!=pw.exists():raise ValueError("Incomplete local signing identity")
    if not store.exists():
        password=secrets.token_urlsafe(32)
        env["CASE_LOCAL_KEY_PASSWORD"]=password
        keytool=Path(args.java_home)/"bin/keytool" if args.java_home else Path("keytool")
        # Create both parts in private staging before making the identity visible to later builds.
        with tempfile.TemporaryDirectory(dir=home) as t:
            new=Path(t)/store.name
            run(keytool,"-genkeypair","-storetype","PKCS12","-keystore",new,"-storepass:env","CASE_LOCAL_KEY_PASSWORD",
                "-alias","case-local","-keyalg","RSA","-keysize","3072","-validity","3650","-dname","CN=CASE Coop Local Build",env=env)
            fd=os.open(pw,os.O_WRONLY|os.O_EXCL|os.O_CREAT,0o600)
            with os.fdopen(fd,"w") as f:f.write(password)
            new.chmod(0o600);os.replace(new,store)
    env["CASE_LOCAL_KEY_PASSWORD"]=pw.read_text()
    return store,env

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("xapk",type=Path)
    for option in ("build-tools","android-jar","ndk","network","assets","output","signing-dir"):
        p.add_argument("--"+option,type=Path,required=True)
    p.add_argument("--java-home",type=Path)
    args=p.parse_args()
    for k,v in vars(args).copy().items():
        if isinstance(v,Path):setattr(args,k,v.resolve())
    if digest(args.xapk)!=FINGERPRINT:p.exit(1,"Input must be the supplied original CASE 104 XAPK.\n")
    args.output.parent.mkdir(parents=True,exist_ok=True)
    if args.output==args.xapk or args.output.suffix!=".apk":p.exit(1,"Choose a separate output .apk.\n")
    with tempfile.TemporaryDirectory(prefix="case-104-build-",dir=args.output.parent) as t:
        tmp=Path(t)
        # Both architecture builds consume the same snapshot, even while a project checkout is being edited.
        shutil.copytree(ROOT.parent/"game",tmp/"game")
        with ThreadPoolExecutor(max_workers=3) as workers:
            dex_job=workers.submit(compile_dex,tmp,args)
            native_jobs={abi:workers.submit(compile_native,tmp,args,abi) for abi in ABIS}
            dex=dex_job.result()
            libs={abi:job.result() for abi,job in native_jobs.items()}
        unsigned=tmp/"universal.apk"; aligned=tmp/"aligned.apk"; signed=tmp/"CASE-Coop.apk"
        bundled_game(args.xapk,tmp,unsigned,dex,libs,args.assets)
        run(args.build_tools/"zipalign","-P","16","-f","4",unsigned,aligned)
        store,env=signing(args)
        signer=args.build_tools/"apksigner"
        run(signer,"sign","--ks",store,"--ks-key-alias","case-local","--ks-pass","env:CASE_LOCAL_KEY_PASSWORD","--v4-signing-enabled","false","--out",signed,aligned,env=env)
        run(signer,"verify","--verbose","--min-sdk-version","22",signed,env=env)
        run(args.build_tools/"zipalign","-c","-P","16","4",signed)
        os.replace(signed,args.output)
    print(f"{args.output}\nSHA-256 {digest(args.output)}")
if __name__=="__main__": main()
