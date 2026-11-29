"""Build linkable mobile native transports, leaving all outputs under --out."""
import argparse
import os
from pathlib import Path
import platform
import shlex
import shutil
import subprocess

HERE = Path(__file__).resolve().parent

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--ndk", type=Path, default=os.environ.get("ANDROID_NDK_HOME"))
    parser.add_argument("targets", nargs="+", choices=("ios-arm64","android-arm64","android-arm","host"))
    args = parser.parse_args()
    for target in args.targets:
        out = (args.out / target).resolve()
        out.mkdir(parents=True, exist_ok=True)
        env = dict(os.environ, CGO_ENABLED="1")
        mode = "c-shared"
        if target == "ios-arm64":
            sdk = subprocess.check_output(["xcrun","--sdk","iphoneos","--show-sdk-path"],text=True).strip()
            cc = ["xcrun","--sdk","iphoneos","clang","-target","arm64-apple-ios13.0","-isysroot",sdk]
            env.update(GOOS="ios",GOARCH="arm64",CC=shlex.join(cc))
            mode, filename = "c-archive", "libcasecoop_net.a"
        elif target.startswith("android-"):
            if not args.ndk: parser.error("Android targets require --ndk or ANDROID_NDK_HOME")
            abi = target.split("-")[1]
            cc_name = "aarch64-linux-android24-clang" if abi=="arm64" else "armv7a-linux-androideabi24-clang"
            compilers = list(Path(args.ndk).glob(f"toolchains/llvm/prebuilt/*/bin/{cc_name}"))
            if len(compilers)!=1: parser.error(f"Cannot locate a single {cc_name} in this NDK")
            env.update(GOOS="android",GOARCH=abi,CC=shlex.quote(str(compilers[0].resolve().parent/cc_name)))
            if abi=="arm":env["GOARM"]="7"
            filename = "libcasecoop_net.so"
        else:
            filename = "libcasecoop_net.dylib" if platform.system()=="Darwin" else "libcasecoop_net.so"
        flags = "-s -w"
        if target.startswith("android"): flags+=" -extldflags=-Wl,-z,max-page-size=16384"
        subprocess.run(["go","build","-trimpath","-buildvcs=false","-buildmode="+mode,"-ldflags",flags,"-o",str(out/filename),"."],cwd=HERE,env=env,check=True)
        shutil.copyfile(HERE/"case_net.h",out/"case_net.h")
        print(out/filename,flush=True)
if __name__=="__main__":main()
