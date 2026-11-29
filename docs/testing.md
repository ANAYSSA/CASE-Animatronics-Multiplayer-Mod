# Test results

The [current mobile candidate report](mobile-candidate.md) records tests on the physical Android and iPhone, including outcomes that blocked publication. The sections below describe earlier builds.

## Mobile integration in 0.2.0-alpha.1

| Check | Observed result |
| --- | --- |
| iPhone host | On a physical iPhone, the test app opened the CASE menu, created a Wi-Fi room and entered the original police station from **Начать игру**. The menu showed ∞. The on-device test used an earlier development revision of the release candidate. |
| iPhone host and Android guest | The Android Unity player running in an emulator joined the physical iPhone's investigation. A session trace recorded 332 world updates. This covers the connection and station entry. |
| Two Android Unity players | Two emulators ran the station together. The host stayed still while the guest moved about 4.35 m. The guest's name was visible on the host. All four detective outfits were rendered in the Android player. |
| Installation packages | The Android signature, supported ARM libraries, iOS development signature and Unity game inputs were verified. Verification of both final archives checked the SDK settings change against each original game's decompressed resources. |
| Station data and encounters | The two station builds agree on 23 story identifiers, 12 checkpoint paths and three animatronics. A code-level test exercised 100 encounters. [Station checks](../integrations/mobile/game/tests/station.md) |

The real iPhone and a **physical Android handset** still need a joint playthrough. Full story completion, live death and respawn, persistent performance under load and ad behavior over extended play remain open. A guest who advances a local cutscene before the host can temporarily see a different sequence. The iOS package includes additional fixes made after the iPhone session.

## Earlier Unity source package checks

The following tests cover the source package released as 0.1.0-preview.1. Its transport delivered the same world snapshot to nine guests on an Apple silicon Mac.

| Check | Result and coverage |
| --- | --- |
| LAN sockets | Passed with .NET SDK 8.0.419. UDP discovery found the TCP listener. Refreshing during an active search retained both UDP and native room entries. Starting a new session cleared old entries. A password-protected room admitted three guests and rejected a wrong password. Two players sharing a name retained distinct identities. The test exercised host-only start and publication, sender attribution, 600,000-byte UTF-8 snapshots, late join, reconnect, host departure and a separate ten-player room. [Socket tests](../Tests/LanNet/Program.cs) |
| Lives | One detective died and respawned 100 times while the partner remained playable. Re-registering the detective preserved their life state. [Lives tests](../Tests/World/Program.cs) |
| Pickups | The production pickup adapter ran against small scene stand-ins. It rejected distant, occluded and disabled interactions, invoked one pickup callback for two requests, and reconciled key grant, key spending, battery and object visibility on repeat snapshots and late join. [Pickup tests](../Tests/Pickups/Program.cs) |
| Bonjour | Separate macOS processes ran the shipped Objective-C++ adapter. A browser resolved the UTF-8 room descriptor, password flag and TCP endpoint, and connected to the advertised port. A fresh scan saw the host update its player count and start flag. Scans after a graceful stop found no matching service. [Native test](../Tests/NativeDiscovery/test_bonjour.py) |
| Managed compilation | Both Android and iOS conditional paths built against .NET Standard 2.1 and Unity reference assemblies. The checked references were UnityEngine.Modules 2021.3.33 and Unity3D.UnityEngine.UI 2018.3.5.1. The inspected game's editor version is 2021.3.45f2. [Compile project](../Tests/RuntimeCompile/RuntimeCompile.csproj) |
| Packaged detectives | All four FBX models have 80 weighted bones, distinct Idle, Walk and Run takes, Legacy clip mappings, and textured materials. Patrol, Security and Investigator have 5,600 faces each. Officer has 5,599. All eleven diffuse PNGs decoded, and a local UPM tarball contained the validated cast assets and metadata. [Cast tests](../Tests/Cast/validate.py) |
| iOS native compilation | The adapter passed an ARM64 syntax check against the iPhoneOS SDK. The Bonjour execution check above used macOS Foundation. [Native adapter](../Packages/com.casecoop.lan/Plugins/iOS/CaseDiscovery.mm) |
| iOS archive | ARM64 Mach-O headers in build 13 declare protected ranges in both game executables. Public Unity data exposes the same three station enemies, 23 doors and 23 interactive pickups as Android 104. Regression tests cover thin and universal containers and bounded encryption ranges. [iOS inspection](../integrations/ios-game/BUILD-13.md) |
| Source integration | Two tests exercised hook insertion in temporary C# files, including nested classes, comments, repeat application and a missing method signature. A mismatch stopped the integration plan before it changed the other files. [Source fixture](../Tests/AndroidGame/test_integrate_source.py) |

## Reproduce the checks

Run from the repository root with Python 3.11 or later and the .NET 8 SDK. The LAN test needs working IPv4 loopback and permission to bind a UDP discovery listener on port 47773. It chooses available TCP ports automatically.

```sh
dotnet run --project Tests/LanNet/LanNetTests.csproj
dotnet run --project Tests/World/WorldTests.csproj
dotnet run --project Tests/Pickups/PickupTests.csproj
python3 Tests/AndroidGame/test_integrate_source.py
```

The Bonjour integration test needs macOS, Xcode command-line tools and a working local Bonjour service. It compiles the test executable in a temporary directory. The IPv4 address can vary with the available interfaces.

```sh
python3 Tests/NativeDiscovery/test_bonjour.py
```

For the managed compile check, set `CASE_UNITY_MODULES` to the directory containing the `UnityEngine*.dll` modules and `CASE_UGUI_DLL` to the full path of `UnityEngine.UI.dll`. You can use references from an installed Unity editor and its compiled uGUI package. To reproduce the references used for this run, extract the two NuGet packages named in the results table and use their `lib/netstandard2.0` and `lib/UnityEngine.UI.dll` paths respectively.

```sh
for platform in UNITY_ANDROID UNITY_IOS
do
  dotnet build Tests/RuntimeCompile/RuntimeCompile.csproj -t:Rebuild \
    "-p:TargetSymbols=$platform" "-p:UnityModules=$CASE_UNITY_MODULES" \
    "-p:UGuiDll=$CASE_UGUI_DLL" || exit 1
done
```

For the native iOS compile check, select a full Xcode installation with an iPhoneOS SDK. Set `DEVELOPER_DIR` to its `Contents/Developer` directory for this command if the system currently selects the standalone command-line tools.

```sh
case_sdk=$(xcrun --sdk iphoneos --show-sdk-path)
xcrun --sdk iphoneos clang++ -fsyntax-only -fobjc-arc -target arm64-apple-ios15.0 \
  -isysroot "$case_sdk" Packages/com.casecoop.lan/Plugins/iOS/CaseDiscovery.mm
```

The Android NSD library can be rebuilt with a JDK supporting `javac --release 8` and an Android platform SDK. Set `ANDROID_JAR` to its `android.jar`. This command writes the AAR consumed by the Unity package. [Android build tool](../tools/android-nsd/build.py)

```sh
python3 tools/android-nsd/build.py "$ANDROID_JAR"
```

## Character asset check

Run the validator from the repository root. It reads the FBX files in the Unity package, follows animation curves through skin weights to moving bones, checks the Legacy clip mappings, and follows each external material GUID to a decoded PNG. The output gives mesh and texture dimensions for each detective. Supply a UPM tarball to compare its cast files and metadata byte-for-byte with the validated sources. [Cast validator](../Tests/Cast/validate.py)

```sh
cast_tools=$(mktemp -d)
python3 -m venv "$cast_tools"
"$cast_tools/bin/python" -m pip install -r Tests/Cast/requirements.txt
"$cast_tools/bin/python" Tests/Cast/validate.py
# Optional, after packaging
"$cast_tools/bin/python" Tests/Cast/validate.py --tarball "$CASE_UPM_TGZ"
```

## Optional package inspection

Supply your local copies through the environment variables below. The Android build-104 inspector needs the Python packages listed in its requirements file and writes its report to standard output. The comparison and IPA inventory tools use the Python standard library. The IPA inspection reports architectures, bundle identifiers and the executable encryption declarations present in the input. [Build-104 evidence](../integrations/android-game/BUILD-104.md) · [Recorded package comparison](package-comparison.md) · [IPA inspector](../tools/inspect_ipa.py)

```sh
case_tools=$(mktemp -d)
python3 -m venv "$case_tools"
"$case_tools/bin/python" -m pip install -r tools/android-game/requirements.txt
"$case_tools/bin/python" tools/android-game/inspect_104.py "$CASE_XAPK"
python3 tools/compare_packages.py "$CASE_XAPK" "$GRANNY_XAPK" "$GMM_XAPK"
python3 tools/inspect_ipa.py "$CASE_IPA"
python3 Tests/Ipa/test_inspect.py
"$case_tools/bin/python" tools/ios-game/inspect_13.py "$CASE_IPA" --compare-xapk "$CASE_XAPK"
```

## Device checks still open

| Environment | What to verify |
| --- | --- |
| Editable CASE project | Apply the source hooks in a development copy, compile with the original scripts, import the package in the editor, build both IL2CPP players, sign and install them. |
| Android ↔ Android, iOS ↔ iOS, Android ↔ iOS | Host in each direction over Wi-Fi and a phone hotspot. Exercise local-network permissions, discovery, direct IPv4, passwords, late join, backgrounding, connection loss and reconnect. |
| Original police station on multiple devices | Complete an investigation. Check that detectives see one another and the same enemies, doors, keycards and story progression. Exercise deaths and respawns, checkpoints, sound, nested interactions and reconnect during play. Compare the original solo save and menu behavior before and after integration. |
| Target phones under load | Measure frame time, bandwidth and memory at representative player counts. The ten-person socket check establishes a working local test case. Practical phone capacity requires those measurements. |

The public release includes the mod and its local build tools. [Mobile build and installation guide](../integrations/mobile/README.md)
