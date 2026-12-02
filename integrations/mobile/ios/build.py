#!/usr/bin/env python3
"""Build a separate local iOS development application around the supplied, already usable CASE framework."""
import argparse
from datetime import datetime, timezone
import fnmatch
import hashlib
import os
from pathlib import Path, PurePosixPath
import plistlib
import re
import shutil
import stat
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
from inspect_ipa import inspect, inspect_macho

HERE = Path(__file__).resolve().parent
MOBILE = HERE.parent
GAME_ID = "com.case.animatronics.free"
APP_ID = "io.github.anayssa.casecoop.station.dev"
DATA_HASH = "44d7059931c0934d19445de1492a856bdb891ffd013ced0db3c376d320c0a566"
META_HASH = "f3e29e1fbd29cdc92912c06d1d932968f60ac082bbed175ed308bbfa8ac7d991"
ROSTER = ("Patrol", "Security", "Officer", "Investigator")


def run(command, **kwargs):
    return subprocess.run([str(x) for x in command], check=True, **kwargs)


def check_local_destination(output, ipa):
    if output.resolve() == ipa.resolve() or ROOT == output.resolve() or ROOT in output.resolve().parents:
        raise ValueError("Choose a private output outside the source repository and different from the input IPA")
    if output.exists():
        raise ValueError("The output already exists. Choose a new path.")


def require_id(value):
    if value.lower() == GAME_ID or not re.fullmatch(r"[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+){2,}", value):
        raise ValueError("Supply a separate reverse-DNS development bundle identifier")


def binary_member(rel):
    p = PurePosixPath(rel)
    return p.suffix == ".dylib" or (p.parent.suffix == ".framework" and p.stem == p.parent.stem)


def copy_game(ipa, app, identifier):
    require_id(identifier)
    report = inspect(ipa)
    if (report["identifier"], report["version"], str(report["build"]), report.get("metadata_version")) != (GAME_ID, "1.0.3", "13", 27):
        raise ValueError("This integration targets CASE iOS 1.0.3 build 13")
    if len(report["executables"]) != 2:
        raise ValueError("Build 13 requires its embedded UnityFramework")
    for slices in report["executables"].values():
        if len(slices) != 1 or slices[0]["architecture"] != "arm64" or slices[0]["cryptid"] != [0]:
            raise ValueError("This build requires an ARM64 app and UnityFramework with cryptid already 0")
    with ZipFile(ipa) as source:
        prefix = next(n.rsplit("/", 1)[0] + "/" for n in source.namelist() if re.fullmatch(r"Payload/[^/]+\.app/Info\.plist", n))
        plist = plistlib.loads(source.read(prefix + "Info.plist"))
        skipped = {plist["CFBundleExecutable"], "Info.plist", "_CodeSignature", "embedded.mobileprovision", "SC_Info", "StoreKit"}
        members = set()
        for item in source.infolist():
            if not item.filename.startswith(prefix) or item.is_dir():
                continue
            relative = item.filename[len(prefix):]
            parts = relative.split("/")
            if any(s in ("", ".", "..") for s in parts) or "\\" in relative or stat.S_ISLNK(item.external_attr >> 16):
                raise ValueError("Invalid path in input application")
            if relative in members:
                raise ValueError("Duplicate file in input application")
            members.add(relative)
            if parts[0] in skipped:
                continue
            if binary_member(relative):
                if any(any(s["cryptid"]) for s in inspect_macho(source, item.filename)):
                    raise ValueError("A dependency still requires protected loading: " + relative)
            dest = app.joinpath(*parts)
            dest.parent.mkdir(parents=True, exist_ok=True)
            with source.open(item) as reader, dest.open("xb") as writer:
                shutil.copyfileobj(reader, writer)
            os.chmod(dest, (item.external_attr >> 16 & 0o777) or (0o755 if binary_member(relative) else 0o644))
    for member, expected in (("Data/data.unity3d", DATA_HASH), ("Data/Managed/Metadata/global-metadata.dat", META_HASH)):
        if hashlib.sha256((app / member).read_bytes()).hexdigest() != expected:
            raise ValueError("Unrecognized build-13 resource: " + member)
    plist.update(CFBundleIdentifier=identifier, CFBundleExecutable="CaseCoopHost", CFBundleName="CASECoop",
                 CFBundleDisplayName="CASE Co-op", CFBundleShortVersionString="1.0.6",
                 CFBundleVersion="16", MinimumOSVersion="15.0",
                 NSLocalNetworkUsageDescription="Найдите друзей и играйте вместе в CASE по локальной сети.")
    services = list(plist.get("NSBonjourServices", []))
    if "_casecoop._tcp" not in services:
        services.append("_casecoop._tcp")
    plist["NSBonjourServices"] = services
    plist["UIApplicationSceneManifest"] = {
        "UIApplicationSupportsMultipleScenes": False,
        "UISceneConfigurations": {"UIWindowSceneSessionRoleApplication": [{
            "UISceneConfigurationName": "Police station", "UISceneClassName": "UIWindowScene",
            "UISceneDelegateClassName": "CaseStationScene"}]}}
    (app / "Info.plist").write_bytes(plistlib.dumps(plist, fmt=plistlib.FMT_BINARY))


def bind_local_menu(app):
    import UnityPy
    env = UnityPy.load(str(app / "Data/data.unity3d"))
    scene = next(s for s in env.assets if s.name == "sharedassets1.assets")
    output = app / "CaseMenu"
    output.mkdir()
    textures = {"bg_btn": "menu.png", "button": "action.png"}
    for obj in scene.objects.values():
        if obj.type.name not in ("Sprite", "Font"):
            continue
        value = obj.read()
        if obj.type.name == "Font" and value.m_Name == "Jovanny Lemonad - Bender-Bold":
            (output / "menu.ttf").write_bytes(bytes(value.m_FontData))
        if obj.type.name == "Sprite" and value.m_Name in textures:
            # These two build-13 sprites cover their entire source texture and have no atlas rotation.
            image = value.m_RD.texture.read().image
            rect = value.m_RD.textureRect
            if (rect.x, rect.y, rect.width, rect.height) != (0, 0, *image.size):
                raise ValueError("Unexpected atlas layout in menu sprite " + value.m_Name)
            image.save(output / textures[value.m_Name])
    if {p.name for p in output.iterdir()} != {"menu.ttf", "menu.png", "action.png"}:
        raise ValueError("The expected local menu artwork or font is missing")
    for i in range(4):
        shutil.copyfile(MOBILE / "portraits" / f"{i}.png", output / f"portrait-{i}.png")


def compile_host(app, library, env):
    compiler = run(["xcrun", "--sdk", "iphoneos", "--find", "clang++"], env=env, capture_output=True, text=True).stdout.strip()
    sdk = run(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], env=env, capture_output=True, text=True).stdout.strip()
    sources = sorted((MOBILE / "game").glob("*.cpp"))
    if not sources or not library.is_file():
        raise ValueError("The native gameplay sources and ARM64 network archive are required")
    run([compiler, "-isysroot", sdk, "-target", "arm64-apple-ios15.0", "-std=c++17", "-Os", "-fobjc-arc",
         f"-ffile-prefix-map={ROOT}=case-coop",
         "-I" + str(MOBILE / "game"), "-I" + str(MOBILE / "network"),
         HERE / "Host.mm", HERE / "Lobby.mm", HERE / "LanAddresses.mm",
         ROOT / "Packages/com.casecoop.lan/Plugins/iOS/CaseDiscovery.mm", *sources, library,
         "-framework", "UIKit", "-framework", "QuartzCore", "-framework", "Foundation", "-framework", "CoreText",
         "-framework", "CoreFoundation", "-framework", "CoreGraphics", "-framework", "Security", "-framework", "SystemConfiguration",
         "-lresolv", "-Wl,-rpath,@executable_path/Frameworks", "-Wl,-dead_strip", "-Wl,-S", "-o", app / "CaseCoopHost"], env=env)


def sign_for_development(app, profile, identity, identifier, env):
    decoded = run(["security", "cms", "-D", "-i", profile], capture_output=True).stdout
    profile_info = plistlib.loads(decoded)
    ent = profile_info["Entitlements"]
    prefix = profile_info["ApplicationIdentifierPrefix"][0] + "."
    app_id = prefix + identifier
    if (not ent.get("get-task-allow") or not profile_info.get("ProvisionedDevices") or
            profile_info["ExpirationDate"].replace(tzinfo=timezone.utc) <= datetime.now(timezone.utc) or
            not fnmatch.fnmatchcase(app_id, ent["application-identifier"])):
        raise ValueError("The selected development profile does not authorize this bundle ID and development devices")
    if identity.upper() not in {hashlib.sha1(cert).hexdigest().upper() for cert in profile_info["DeveloperCertificates"]}:
        raise ValueError("The selected development signing identity does not belong to the profile")
    shutil.copyfile(profile, app / "embedded.mobileprovision")
    # Sign child code with the same development identity, then seal the enclosing new application.
    code = [p for p in (app / "Frameworks").rglob("*") if p.suffix in (".framework", ".dylib")]
    for child in sorted(code, key=lambda p: len(p.parts), reverse=True):
        run(["codesign", "--force", "--sign", identity, "--timestamp=none", child], env=env)
    allowed = {"application-identifier": app_id, "com.apple.developer.team-identifier": profile_info["TeamIdentifier"][0],
               "get-task-allow": True}
    path = app.parents[1] / "dev-entitlements.plist"
    path.write_bytes(plistlib.dumps(allowed))
    run(["codesign", "--force", "--sign", identity, "--timestamp=none", "--generate-entitlement-der",
         "--entitlements", path, app], env=env)
    run(["codesign", "--verify", "--deep", "--strict", app], env=env)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ipa", required=True, type=Path)
    p.add_argument("--assets", required=True, type=Path, help="Directory with four converted .ccm/.png pairs")
    p.add_argument("--network-library", required=True, type=Path)
    p.add_argument("--output", required=True, type=Path)
    p.add_argument("--bundle-id", default=APP_ID)
    p.add_argument("--profile", type=Path, help="Optional matching Apple development provisioning profile")
    p.add_argument("--identity", help="SHA-1 of the corresponding local Apple development identity")
    args = p.parse_args()
    check_local_destination(args.output, args.ipa)
    if bool(args.identity) != bool(args.profile):
        p.error("Pass --profile and --identity together")
    env = dict(os.environ)
    env.setdefault("DEVELOPER_DIR", "/Applications/Xcode.app/Contents/Developer")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="case-ios-") as scratch:
        work = Path(scratch)
        app = work / "Payload/CASECoop.app"
        app.mkdir(parents=True)
        copy_game(args.ipa, app, args.bundle_id)
        sys.path.insert(0, str(MOBILE / "game"))
        from configure_ads import configure_ads
        copied_data = app / "Data/data.unity3d"
        copied_data.write_bytes(configure_ads(copied_data.read_bytes(), "ios"))
        bind_local_menu(app)
        art = app / "CaseCoop"
        art.mkdir()
        for model in ROSTER:
            for suffix in (".ccm", ".png"):
                shutil.copyfile(args.assets / (model + suffix), art / (model + suffix))
        shutil.copyfile(ROOT / "Packages/com.casecoop.lan/Third Party Notices.md", art / "Third Party Notices.md")
        shutil.copyfile(ROOT / "LICENSE", art / "LICENSE.txt")
        shutil.copyfile(MOBILE / "network/LICENSE-Go.txt", art / "LICENSE-Go.txt")
        shutil.copyfile(MOBILE / "game/vendor/LICENSE.json", art / "LICENSE-nlohmann-json.txt")
        compile_host(app, args.network_library, env)
        if args.profile:
            sign_for_development(app, args.profile, args.identity, args.bundle_id, env)
        with tempfile.NamedTemporaryFile(dir=args.output.parent, suffix=".ipa", delete=False) as staging:
            staged = Path(staging.name)
        try:
            with ZipFile(staged, "w", compression=ZIP_DEFLATED, compresslevel=5) as out:
                for item in sorted(app.rglob("*")):
                    if item.is_file():
                        out.write(item, item.relative_to(work))
            os.link(staged, args.output)
        finally:
            staged.unlink(missing_ok=True)
    print(("Development-signed" if args.profile else "Ready for development signing") + ": " + str(args.output))


if __name__ == "__main__":
    main()
