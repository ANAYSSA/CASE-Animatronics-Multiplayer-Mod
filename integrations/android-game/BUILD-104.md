# CASE Android 1.68, build 104

The inspected archive identifies the game as `com.aleson.casefiveanimatronicsfnaf`. The base APK launches `com.unity3d.player.UnityPlayerActivity` and requests the Android Internet permission. The XAPK contains the base APK and ARM64 and ARMv7 splits. Its SHA-256 is `4141263c1c130327b5167b44137c5cf79b24a35b88a13107dc8214386b1c94c3`.

## What the station contains

Unity BuildSettings lists `0_StartLoading`, `1_MainMenu`, `2_PoliceStation` and `3_Loading` in that order. The player uses Unity 2021.3.45f2 and IL2CPP metadata v31.

| Shipped game object | Component | LAN integration |
| --- | --- | --- |
| Menu `UI/Windows/Menu/Left/ButtonLoadGame` and `ButtonNewGame` | uGUI Button, MainMenu | Invokes the original active Continue or New Game button, including the game's confirmation |
| `FPSPlayer(PC)` | FirstPersonController, PlayerHandler | Captures position, camera orientation, movement and wardrobe state. The actual first-person controller stays local |
| `TODO/Wolf`, `TODO/Cat3`, `TODO/Owl2` | Animatronic, Cat, Owl | Host simulates these three existing objects. Guests render their transforms, active state and current animation. Cat and Wolf use the game's movement method when pursuing a guest |
| 23 door components | Interactible_Door | Authenticated nearby guest requests go through the original host interaction. Open direction, door and lock state return in the world frame |
| 23 interactive pickup components | Interactible_Pickup | The host resolves pickups and publishes team inventory and remaining objects |
| `LineStory` and its StoryPoint list | LineStory | Station snapshots carry the story index. The host locates the latest actual checkpoint and uses its spawn transform for an individual respawn |
| `FPSPlayer(PC)/Condition` and player hands | PlayerCondition, SkinnedMeshRenderer | The station contains multiple first-person hand meshes. A scan of the bundle's 277 Mesh and Avatar object names found no mesh named for Bishop, a detective, a player or a police officer |

## What the ARM64 code establishes

The inspection tool matches each game method's IL2CPP token to the corresponding pointer in the 5,326-entry Assembly-CSharp code-generation module. It resolves ELF relative relocations, disassembles the selected ARM64 bytes and attributes direct branches to mapped game methods. These are static observations of build 104. Indirect calls and live device behavior require separate verification.

| ARM64 location | Finding |
| --- | --- |
| `0x77b750` | Interactible_Door.TryInteract calls the base interaction at `0x77b78c`, calls CheckCard at `0x77b794`, and branches to CheckOpenDoor at `0x77b7d4` |
| `0x7665f8` | Animatronic.set_StateEx dispatches patrol, native movement, stopping, and attack. Owl.FixedUpdate at `0x76cf10` reads the cached camera Transform at object offset `0x68` for sight and distance evaluation and can call Owl.Attack |
| `0x768d64` and `0x76d7b4` | Animatronic and Owl attack coroutine bodies reference PlayerHandler.Die, ShowDieScreen and SceneLoader.LoadScene. Co-op intercepts their source entry before these room-wide side effects |
| `0x7e88b4`, `0x7e89cc` | Both original player respawn overloads call AimingControl.SetupRotation |
| `0x784a28` | PickupKeyCard.Pickup dispatches PlayerKeyHangler.AddKey after the base pickup |
| `0x7fc818`, `0x7fca8c` | MainMenu.NewGameClick checks the existing save and may open a confirmation. LoadGameClick enters SaveManager.Resume |

## Reproduce the inspection

From this repository, use Python 3.10 or later with the analysis dependencies. The tool reads the original package in memory. It emits a JSON inventory and the attributed branch sites, and never executes the APK.

```sh
python3 -m venv /tmp/case-inspection
/tmp/case-inspection/bin/pip install -r tools/android-game/requirements.txt
/tmp/case-inspection/bin/python tools/android-game/inspect_104.py "/path/to/com.aleson.casefiveanimatronicsfnaf-104.xapk"
```

## Integrate the source hooks

Use the matching editable CASE Unity project including its original gameplay C# scripts, scenes, and gameplay assets. Install `Packages/com.casecoop.lan` into that project as an embedded package or via its package.json in Unity Package Manager. Run the following from this repository.

```sh
python3 tools/android-game/integrate_source.py "/path/to/CASE Unity project"
python3 tools/android-game/integrate_source.py "/path/to/CASE Unity project" --apply
```

The first command previews the changes. The second inserts guarded calls into the original attack coroutines, player death, door and pickup handlers. It also writes the assembly marker and a project-side linker file for IL2CPP. Review the changes in the source project's version control, then build the game's original Android target with Unity 2021.3.45f2 and Android Build Support. Both devices need the same integrated game build. Unity compiles and links this gameplay code when building the player. [Unity IL2CPP build process](https://docs.unity3d.com/2021.3/Documentation/Manual/IL2CPP-HowItWorks.html)

The multiplayer binding uses the original player's camera and stock menu flow, including New Game confirmation. If one device has an existing local save, select compatible starting states. The host supplies the current story point and cooperative inventory after both enter the station. Per-device cutscenes, story triggers, dialogue and puzzle scripts can still advance differently. The bridge has no general serialization of every mission-specific script field. Owl receives the selected living player’s view transform from the host. Its existing gaze, teleport and attack logic operates on that view. Original local-camera jumpscare cinematics and physical Android-to-Android play remain unverified.

The supplied XAPK contains compiled native game logic and assets. The editable Unity project is required by this source integration. The inspection, installation guards and package compilation can be checked on this workstation. An installed-device gameplay test still requires built game players.
