# CASE: Animatronics Multiplayer Mod

An open-source co-op package for the original CASE: Animatronics police station. Friends join the host's investigation over Wi-Fi. Each player has a detective and a name above their character. The host controls the existing animatronics so adding players does not multiply the enemies.

**Development preview for an editable Unity project.** The LAN transport ran with ten participants on a Mac. Integration code targets the layout of the supplied CASE Android build 104. A complete investigation with the original engine on two phones has not been verified. This release contains source code and build tools. It does not include a playable commercial APK or IPA.

## Build and install

1. Use an editable CASE Unity project with the original scenes, scripts and assets. The inspected Android package uses Unity 2021.3.45f2 and IL2CPP. Back up the project before applying changes. For device tests, use a development application identifier and a separate save.
2. Clone this repository. In Unity's Package Manager choose **Add package from disk** and select `Packages/com.casecoop.lan/package.json`. Alternatively use the release tarball with **Add package from tarball**.
3. Run the following commands from the repository. The first shows the integration edits. The second applies the verified call sites in the original C# project so the game can route cooperative interactions and deaths.

   ```sh
   python3 tools/android-game/integrate_source.py /path/to/CASE-Unity
   python3 tools/android-game/integrate_source.py /path/to/CASE-Unity --apply
   ```
4. Build the original scene list for Android ARM64 with the project's Android Player settings, or export the ARM64 iOS Xcode project, choose your signing team, sign and run. The package supplies an Android discovery library and an iOS Bonjour plugin. Confirm integration and device behavior before distributing a build.
5. On the same Wi-Fi or hotspot, open **Мультиплеер**. Set a name and choose a character. One player chooses **Создать игру**, the others choose **Найти игру** or **Подключиться по IP**. Only the host starts the session. Phones must be able to reach each other on the local network.

The supplied iOS game is version 1.0.3, build 13, with a Unity 2020.3.3f1 asset bundle and IL2CPP metadata v27. Its ARM64 main executable and UnityFramework both declare encrypted ranges. The inspector reads their public load commands and the separate Unity container headers. Use `python3 tools/inspect_ipa.py /path/to/game.ipa` to reproduce this inspection. The current source package targets the editable Unity 2021.3 project for Android and iOS exports. Compatibility of a port built from the older iOS project requires separate validation.

## Playable characters

![The four multiplayer partners in their police, security and plain-clothes outfits](docs/preview/cast.png)

Choose between two male and two female characters from the Microsoft Rocketbox Avatar Library. Other players see your selected outfit and nickname. The preview shows the models outside Unity. [Model credits and license](Packages/com.casecoop.lan/Third%20Party%20Notices.md)

## Project

- [Test results and outstanding device checks](docs/testing.md)
- [iOS build 13 archive and scene comparison](integrations/ios-game/BUILD-13.md)
- [Build 104 disassembly findings and source integration](integrations/android-game/BUILD-104.md)
- [Network and gameplay architecture](docs/architecture.md)
- [Granny and GMM package comparison](docs/package-comparison.md)
- [Menu bindings and connection instructions in Russian](docs/ui/README.md)
- [Original UI references](docs/reference/README.md) and [changelog](CHANGELOG.md)
- [Download the source preview](https://github.com/ANAYSSA/CASE-Animatronics-Multiplayer-Mod/releases)

The MIT license applies to the original code in this repository. CASE, Granny, GMM and their assets belong to their respective owners. The reference screenshots depict the original game. The package includes the separately licensed Rocketbox characters and their textures. Original CASE binaries, maps, store items and saves belong to the game distribution.
