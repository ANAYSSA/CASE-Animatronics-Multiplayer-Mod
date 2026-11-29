# Changelog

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
