# CASE: Animatronics Multiplayer Mod

An open-source co-op package for the original CASE: Animatronics police station. Friends join the host's investigation over Wi-Fi. Each player has a detective and a name above their character. The host controls the existing animatronics so adding players does not multiply the enemies.

## Mobile test builds

The mobile target uses the Android 104 XAPK or iOS 13 IPA as its build input. It runs the police station in the supplied Unity player. The test apps have separate application identifiers and save directories. Open a release's **Assets** section for the files published for that version. You can also build from your own game packages. [Releases](https://github.com/ANAYSSA/CASE-Animatronics-Multiplayer-Mod/releases) · [Mobile build guide](integrations/mobile/README.md)

In the original main menu, tap **Мультиплеер**. Choose a detective and nickname. One phone creates the room on Wi-Fi. The others join the listed room or enter the host's IPv4 address. Start the investigation on the host. [Test coverage](docs/testing.md)

### Four-player test update

In the station, open **Pause → Мультиплеер** to see who is in the room, inspect connection measurements or return to a checkpoint. A guest can return individually. The host can confirm a rollback for everyone. The original keypad stays on the screen of the detective entering the code. Everyone in the room should install this release. Guest-operated doors, shared checkpoint restores and cover reservations require matching builds. [Four-player test results](docs/four-player-testing.md)

## Unity project integration

The earlier C# package is also available for developers with an editable Unity project. In Unity's Package Manager select **Add package from disk** and choose `Packages/com.casecoop.lan/package.json`. Run the source integration tool against a backup of the matching game project to preview its edits.

```sh
python3 tools/android-game/integrate_source.py /path/to/CASE-Unity
python3 tools/android-game/integrate_source.py /path/to/CASE-Unity --apply
```

## Playable characters

![The four multiplayer partners in their police, security and plain-clothes outfits](docs/preview/cast.png)

Choose between two male and two female characters from the Microsoft Rocketbox Avatar Library. Other players see your selected outfit and nickname. The preview shows the models outside Unity. [Model credits and license](Packages/com.casecoop.lan/Third%20Party%20Notices.md)

## Project

- [Test results and outstanding device checks](docs/testing.md)
- [Physical phone measurements for the next mobile build](docs/mobile-candidate.md)
- [Agent workflows and device test requirements](AGENTS.md) and [tool and license audit](docs/tooling.md)
- [iOS build 13 archive and scene comparison](integrations/ios-game/BUILD-13.md)
- [Build 104 disassembly findings and source integration](integrations/android-game/BUILD-104.md)
- [Network and gameplay architecture](docs/architecture.md)
- [Granny and GMM package comparison](docs/package-comparison.md)
- [Menu bindings and connection instructions in Russian](docs/ui/README.md)
- [Original UI references](docs/reference/README.md) and [changelog](CHANGELOG.md)
- [Mobile test releases and build kits](https://github.com/ANAYSSA/CASE-Animatronics-Multiplayer-Mod/releases)

The MIT license applies to the original code in this repository. CASE, Granny, GMM and their assets belong to their respective owners. The reference screenshots depict the original game. The package includes the separately licensed Rocketbox characters and their textures. Original CASE binaries, maps, store items and saves belong to the game distribution.
