# Build CASE co-op for mobile

Use the Android build 104 XAPK (Unity 2021.3.45f2) or an already usable ARM64 iOS build 13 IPA (Unity 2020.3.3f1). The builders copy the supplied game's station and original player into a distinct development application. Start with a fresh output path outside the repository. The game archives and the signing identities stay local.

From the repository root, first build the transport. Use Go with CGO enabled, Android NDK r27c and Xcode with the iPhoneOS SDK. Set CASE_NETWORK_OUTPUT and CASE_ASSET_OUTPUT to build directories outside this checkout and ANDROID_NDK_ROOT to the installed NDK.

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
python3 integrations/mobile/network/build.py --out "$CASE_NETWORK_OUTPUT" --ndk "$ANDROID_NDK_ROOT" ios-arm64 android-arm64 android-arm
```

Cook the four packaged Rocketbox detectives with a Python environment containing Blender's `bpy` module and Pillow. Each mobile mesh includes its texture atlas, idle, walk and run cycles and four additional motions authored for the co-op detectives. The latter cover crouching, reaching, falling and getting up.

```sh
python3 tools/cast/cook_mobile.py "$CASE_ASSET_OUTPUT/casecoop"
```

- **Android.** Build and verify a signed universal APK using the [Android instructions](android/README.md). The builder also uses UnityPy to read the user's local menu artwork. Install the resulting APK on a compatible ARM device.
- **iPhone.** The builder needs UnityPy and Pillow to prepare the original menu skin. The following example uses a development profile for the separate test bundle ID. Supply its matching Apple Development certificate fingerprint and a profile covering the intended test device.

```sh
python3 integrations/mobile/ios/build.py --ipa "$CASE_IPA" \
  --assets "$CASE_ASSET_OUTPUT/casecoop" \
  --network-library "$CASE_NETWORK_OUTPUT/ios-arm64/libcasecoop_net.a" \
  --profile "$CASE_TEST_PROFILE" --identity "$CASE_SIGNING_IDENTITY" \
  --output "$CASE_OUTPUT/CASE-Coop-iOS.ipa"
```

The default iOS test bundle is `io.github.anayssa.casecoop.station.dev`. For another registered bundle ID, pass `--bundle-id`. If you sign the IPA locally after building it, omit the profile and identity arguments together.

## Start a session

Connect the phones to the same Wi-Fi and open the test app on each. Allow local-network access when prompted. Open **Мультиплеер** on the game's main menu. Select a nickname and a detective. Create the room on one phone and join it on the others. The host starts the investigation. If a room is missing from discovery, join using its displayed address. Local wireless isolation on a router prevents devices from communicating even when connected to the same SSID.

The mod's native gameplay and LAN sources are in [game](game) and [network](network). The source repository and build kit exclude the original game data. The downloadable IPA requires the tester’s own iOS signing profile. Hardware results and remaining checks are recorded in the [test report](../../docs/testing.md).
