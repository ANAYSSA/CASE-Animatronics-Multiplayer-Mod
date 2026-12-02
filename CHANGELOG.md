# Changelog

## 0.2.0-alpha.3 — Four-player station

- Send door poses, locks, hinge orientation and interaction revisions from the host. Replicate both randomized code clues. Validate keypad submissions against the room's code.
- Let a guest activate the station power panel. The host confirms the breaker and advances the shared objective. Preserve its story callback during a shared restore.
- Reserve hiding places per detective and track the physical cover pose. Choose grounded spawn points with enemy clearance, give returned players five seconds of protection and retain other players' pursuits.
- Keep a room checkpoint with the station objects and story. The pause menu offers individual returns for guests and a confirmed shared restore for the host. Drop inputs from a prior run after a restore.
- Add the room roster, selected portraits, death counts, event history, host controls and measured connection diagnostics to the original pause menu. Compatible peers periodically receive a complete station snapshot.
- Play room reflections from the normal Unity frame callback when their delay expires. A four-player Android emulator run exposed a freeze in the earlier delayed-audio call.
- Package Android 1.71 (107) and iOS 1.0.6 (16). [Four-player verification and limitations](docs/four-player-testing.md)

## 0.2.0-alpha.2 — Mobile co-op (RC9)

- Separate presentation frames from LAN updates. Buffer timestamped remote movement and blend seven detective clips, including crouch, interaction, fall and recovery.
- Negotiate differential snapshots on compatible connections and deliver the initial full station state when joining. Identify each hosted investigation across reconnects.
- Track player life generations and host-confirmed interactions. Add station diagnostics for story state, enemies and world differences alongside frame time, message, traffic and latency measurements.
- Add a host control for skipping the opening. Track the transition into playable first-person control on both platforms in the [device report](docs/mobile-candidate.md).
- Capture each detective’s original flashlight switch, intensity and aim with their tablet state. Attach the shared gear to animated palms. The tablet camera feed and lock keypad stay on the device using them.
- Carry original station sound events in host snapshots. Place footsteps, gear, doors and witness audio at their world positions and compute attenuation, obstructions and room reflections at the listener.
- Stage Android 1.69 (105) and iOS 1.0.4 (14) under the existing co-op application identities.
- Restore the Wolf's original victim camera and attack animation before the respawn prompt. An Android host and an iPhone guest each saw the attack on their own screen and regained movement after respawning.

## 0.2.0-alpha.1

- Run LAN co-op in the police station on Android build 104 and iOS build 13 using local builders for the supplied game packages.
- Open the lobby from the original menu, choose one of four animated detectives, create a room, or join over Wi-Fi. A phone hosts the session. Other players see names above their partners.
- Share animatronic, door, pickup and story state through the host. Keep checkpoint respawns local to each detective.
- Open the station directly when the host starts. Update the guest's arrival position on late join and display ∞ in the test app's menu.

The [test report](docs/testing.md) records the physical iPhone session, Android emulator runs and outstanding handset and full-campaign checks.

## 0.1.0-preview.1

First public Unity source package for LAN co-op in the CASE police station.

- Phone-hosted rooms, automatic discovery, direct IPv4, optional room passwords, named players, late join and reconnect within the same app session.
- A Russian co-op lobby bound to the original mobile menu, four selectable Microsoft Rocketbox character models, head pitch, walking and handheld flashlights.
- Build 104 scene integration for one shared set of animatronics, door state, team pickups, story index, selected audio cues and independent checkpoint respawns.
- A dry-run source installer, build-104 inspection tools, native discovery plugins, and reproducible transport and gameplay-logic tests.

The release archive is a Unity Package Manager source package. Building the game requires the matching editable project. Full story progression, mobile performance, on-device visuals, and Android/iOS co-op still need verification. See [test results](docs/testing.md) and [build 104 integration notes](integrations/android-game/BUILD-104.md).
