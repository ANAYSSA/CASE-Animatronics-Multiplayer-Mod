# iOS build 13 development host

`CaseCoopHost` embeds the supplied ARM64 UnityFramework and launches its original player through `runUIApplicationMainWithArgc:argv:`. The app owns its entry point, `UIWindowSceneDelegate`, LAN controls and signing identity. The scene delegate attaches the game's render window and forwards activation and background transitions to its Unity app delegate. A main-run-loop display link drives the shared co-op code after activation. See [Apple TN3187](https://developer.apple.com/documentation/technotes/tn3187-migrating-to-the-uikit-scene-based-life-cycle) and [Unity as a Library on iOS](https://docs.unity3d.com/2020.3/Documentation/Manual/UnityasaLibrary-iOS.html).

## Private local build

Use a licensed, already runnable ARM64 CASE 1.0.3 build 13 input, a full Xcode, Python with UnityPy and lz4, the [ARM64 networking archive](../network/README.md), and the four `.ccm` and `.png` character pairs produced for this project. The packager checks the App ID, both executables' declared encryption, metadata version and two build-13 resource hashes. It sets the copied CASSettingsiOS ad-format flag to `None` before startup and verifies all decompressed UnityFS blocks against the input. The app requires iOS 15 or later. The default bundle ID is `io.github.anayssa.casecoop.station.dev` and the display name is `CASE Co-op`.

```sh
python3 integrations/mobile/ios/build.py \
  --ipa "$CASE_PRIVATE_INPUT" --assets "$CASE_CHARACTER_DIRECTORY" \
  --network-library "$CASE_NATIVE_OUT/ios-arm64/libcasecoop_net.a" \
  --output "$CASE_PRIVATE_OUTPUT" \
  --profile "$CASE_DEVELOPMENT_PROFILE" --identity "$CASE_SIGNING_CERT_SHA1"
```

`--profile` and `--identity` select a matching Apple development profile and local signing certificate. The build signs embedded frameworks first and verifies the enclosing app with `codesign --verify --deep --strict`. Omitting both produces an IPA for signing with your own account. The output path must be new and outside this repository. The private IPA includes the original game resources and locally extracted menu font and two button sprites. The source repository contains the integration code and redistribution notices for the four co-op models.

## On-device check

Open **CASE Co-op** and tap **Мультиплеер**. **Имя игрока** and **Персонаж** save the nickname and appearance for future games. The host chooses **Создать игру**, enters a room name and optional password, and taps **Создать**. Allow local-network access when iOS asks. With both devices on the same LAN, guests can tap **Найти игру** or enter the host's displayed Wi-Fi IPv4 address and port via **Подключиться по IP**. Once the other player's name appears, the host can tap **Начать игру**. Co-op asks the game's scene loader to enter `2_PoliceStation`. If the host remains in the main menu, reopen **Мультиплеер** and tap **Войти в участок** to retry in the same session.

The input uses Unity 2020.3.3f1 and exports the IL2CPP interfaces the shared native adapter resolves in its own process. On an ARM64 iPhone running iOS 27.2.1 the independently signed host installed alongside the retail app, loaded the original main menu and rendered its Russian multiplayer entry. The real iPhone hosted a room, macOS resolved its Bonjour record on Wi-Fi, and an Android guest connected to port 47772. The iPhone lobby showed both player names. A later device run entered the original police station from the host start button, completed the intro and accepted an Android guest joining the running game. Scene and object compatibility evidence is recorded in [build 13](../../ios-game/BUILD-13.md).

The physical host stayed in its live session during final packaging. The final IPA added the verified pre-start ad setting and updated the shared late-join spawn and capsule-height code after that device build. Direct iPhone observations cover the host direction, original menu, roster, station intro and first-person controls. An iPhone joining an Android host, remote nameplate visibility on iPhone and co-op death and respawn still require physical verification.
