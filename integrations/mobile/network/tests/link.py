"""Final-link C consumers for iPhoneOS, Android ARM64 and Android ARMv7."""
import argparse
import re
import subprocess
import tempfile
from pathlib import Path
here = Path(__file__).resolve().parent
p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--out", required=True, type=Path)
p.add_argument("--ndk", required=True, type=Path)
a = p.parse_args()
with tempfile.TemporaryDirectory() as target:
    temp = Path(target)
    sdk = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
    ios = a.out / "ios-arm64"
    subprocess.run(["xcrun", "--sdk", "iphoneos", "clang", "-target", "arm64-apple-ios13.0",
                    "-isysroot", sdk, "-I", ios, here/"link.c", ios/"libcasecoop_net.a", "-framework",
                    "Foundation", "-framework", "Security", "-framework", "CoreFoundation", "-lresolv", "-o", temp/"ios"], check=True)
    print("PASS: all five C ABI functions linked into an ARM64 iPhoneOS executable.")
    for abi, driver in [("arm64", "aarch64-linux-android24-clang"), ("arm", "armv7a-linux-androideabi24-clang")]:
        cc = next(a.ndk.glob("toolchains/llvm/prebuilt/*/bin/"+driver))
        lib = a.out / ("android-"+abi)
        exe = temp/abi
        subprocess.run([cc, "-I", lib, here/"link.c", "-L", lib, "-lcasecoop_net", "-Wl,--no-undefined", "-o", exe], check=True)
        reader = cc.parent/"llvm-readelf"
        linked = subprocess.check_output([reader, "-d", exe], text=True)
        if "libcasecoop_net.so" not in linked: raise RuntimeError("Missing transport dependency")
        headers = subprocess.check_output([reader, "-lW", lib/"libcasecoop_net.so"], text=True)
        loads = [line.split() for line in headers.splitlines() if line.strip().startswith("LOAD ")]
        if not loads or min(int(row[-1],16) for row in loads) < 16384: raise RuntimeError("Invalid page alignment")
        print(f"PASS: Android {abi} C ABI executable linked; native LOAD segments support 16 KiB pages.")
