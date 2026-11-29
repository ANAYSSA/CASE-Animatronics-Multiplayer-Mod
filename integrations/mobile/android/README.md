# CASE 104 Android player

This target builds a locally signed universal APK for ARM64 and ARMv7. It runs the original CASE scenes under the separate application ID `com.casecoop.station.multiplayer104`. The Android launcher label is **CASE CoOp**. Its saves and local settings belong to the new Android application. The source XAPK and the original installed game's data stay in place.

The launcher subclasses the original UnityPlayerActivity. The original build's Unity player calls queued Java runnables on its Unity thread before rendering. The new activity uses that queue to drive the game-specific native module and presents the room controls in the same Android window. The native module uses the player's named IL2CPP exports. The original game code, including purchases, stays byte-identical. Store services may require the official package and signing identity.

The private build sets the CAS SDK's initial ad-format flags to zero in the Android settings asset. The verifier decompresses the Unity asset bundle and checks that field against the supplied build 104. It also compares the original DEX, native libraries and other game assets and validates the APK signature.

Android announces and discovers rooms through the system's DNS-SD service under `_casecoop._tcp.`, which iOS also uses. The room screen shows the host's LAN IPv4 address and accepts a direct address or `address:port`. LAN start opens the original police station at its opening scene. If loading fails and the main menu remains visible, reopen **Мультиплеер** and select **Повторить вход в участок**.

## Build

Use Python with UnityPy 1.25.4 and lz4, JDK 17 or newer, Android SDK Build Tools 35, the API 35 Android platform jar, and Android NDK r27c. Build the mobile network libraries and generate the CASE cast assets before assembling the APK. From the repository root, run the following with the actual toolchain, network build and asset locations.

```sh
python3 integrations/mobile/android/build_apk.py "$CASE_XAPK" \
  --build-tools "$ANDROID_SDK_ROOT/build-tools/35.0.0" \
  --android-jar "$ANDROID_SDK_ROOT/platforms/android-35/android.jar" \
  --ndk "$ANDROID_NDK_ROOT" --network "$CASE_NETWORK_OUTPUT" \
  --assets "$CASE_ASSET_OUTPUT/casecoop" --output "$CASE_OUTPUT/CASE-Coop-Android-104.apk" \
  --signing-dir "$CASE_SIGNING_DIR"

python3 integrations/mobile/android/tests/verify_apk.py "$CASE_XAPK" \
  "$CASE_OUTPUT/CASE-Coop-Android-104.apk" --build-tools "$ANDROID_SDK_ROOT/build-tools/35.0.0"
```

The first build creates a private signing identity in the specified directory. Reuse that directory when building updates to keep the same signing identity. The checked-in Java stubs describe two signatures from the shipped player for compilation. Their classes are excluded from the APK. [Android APK signing](https://developer.android.com/studio/publish/app-signing)
