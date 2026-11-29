# CASE iOS 1.0.3, build 13

The supplied IPA contains a Unity 2020.3.3f1 police station with the same three enemy objects and 46 interactive doors and pickups as Android 1.68 build 104. The co-op menu paths also match. These bindings support a port from the editable game project. A playable iOS build and an iPhone-to-Android session still need device verification.

The IPA SHA-256 is `b631c25db289cc2abf65077aa1e014dbf3043e4152c61585c745fd52ac017e5a`. Both ARM64 Mach-O images, the app executable and UnityFramework, declare `cryptid=1`. The scene comparison reads only the openly packaged `Data/data.unity3d` and `Data/Managed/Metadata/global-metadata.dat` (metadata version 27). Android 104 uses Unity 2021.3.45f2 and metadata version 31.

## Scene and member evidence

BuildSettings lists the following scenes in order under `Assets/Content/Scenes/`: `0_StartLoading`, `1_MainMenu`, `2_PoliceStation`, `3_Loading`.

| Integration point | Observed in the iOS data |
| --- | --- |
| Menu | uGUI buttons at `UI/Windows/Menu/Left/ButtonNewGame`, `UI/Windows/Menu/Left/ButtonLoadGame` and `UI/Windows/Menu/PlayServicesPanel/ButtonOptions`. The green strip at `UI/Windows/GetHealths/ShopButtons/BuyButton15/BuyButton` is an Image. MainMenu exposes `NewGameClick()`, `LoadGameClick()`, `OptionsClick()` and two `StartGame` overloads. |
| Detective and story | `FPSPlayer(PC)` owns FirstPersonController, PlayerHandler, InteractionManager, PlayerItemsHandler and PlayerKeyHangler. Metadata contains `get_PlayerCamera()`, `IsMove()`, `get_IsRunning()`, `Die()` and both player `Respawn` overloads. LineStory has `Story`, `CurrentStoryPoint`, `GetIndex()` and `LoadPoint(index)`. The station has eight StoryTrigger components. |
| Enemies | `TODO/Wolf` owns Animatronic, `TODO/Cat3` owns Cat, and `TODO/Owl2` owns Owl. Each has an Animator and NavMeshAgent. AIBehaviour has `Agent`, `State` and two `MoveTo` overloads. Animatronic has `KillDistance`, `Screamers`, sight/hearing accessors and `Attack()`. Owl has `_playerCameraTransform`, `IgnoreLayersVision`, `CanSeePlayer`, `KillDistance`, `FixedUpdate()` and `Attack()`. |
| Doors | 23 Interactible_Door components. Metadata includes `CardKeyID`, `lockMode`, `doorClosed`, `TryInteract(interactor)`, `ForceOpen(leftSide)` and `ForceClose()`. |
| Pickups | 23 Interactible_Pickup components. The station contains 15 PickupBook components, five PickupKeyCard components, and one each of PickupFlashlight, PickupLockpicks and PickupTablet. Interactible_Pickup has `PickItem` and `TryInteract(interactor)`. PickupItem has `OnTriggerEnter(collision)` and `Pickup(player,playSound)`. PlayerKeyHangler exposes `HaveKey`, `AddKey` and `DeleteKey`. |

The comparison checked declared field names and method names with parameter names across 24 named game classes. The only differences in those sets were two Android menu methods, `OpenBillyURL()` and `OpenCase2URL()`. This check does not establish native call order, method bodies, equivalence of parameter types, or identical save and story behavior.

## Cross-platform object identity

iOS has 19 named station roots. Android has 22, including `Archings`, `ChristmasTree` and `Halloween`. The transport identifies a root by name and its ordinal among equally named roots. It then appends each descendant name and sibling index. In the supplied scenes each root name is unique. All **49 of 49** keys for doors, pickups and enemies are distinct and match across the two actual bundles. This preserves separate identities for the many doors with identical unindexed name paths. The same key function addresses scene audio emitters. Audio playback and clip compatibility across versions require a running player.

## Source port and verification

The package declares Unity 2021.3 as its minimum. An editable iOS source project can be migrated in a working copy to the supported editor, or the package can be ported and independently validated in Unity 2020.3. The runtime C# compiled against Unity 2020.3.3 engine references, a uGUI API reference, C# 8 and .NET Standard 2.0 with `UNITY_IOS`. Import of the character FBXs, Xcode export, native script execution, signing and on-device play remain unverified in the 2020 editor. Before enabling the integration marker, run the source installer in preview mode on the actual project and review the source hook targets.

To reproduce the comparison using Python with `UnityPy==1.25.4` installed, run the commands below from the repository. The first inspects the IPA manifest and Mach-O load commands. The second reports scene and metadata records in JSON without extracting game assets to disk.

```sh
python3 tools/inspect_ipa.py "/path/to/CASE.ipa"
python3 tools/ios-game/inspect_13.py "/path/to/CASE.ipa" --compare-xapk "/path/to/com.aleson.casefiveanimatronicsfnaf-104.xapk"
```

The source integration and Android-specific native observations are documented separately. [Android build 104](../android-game/BUILD-104.md)
