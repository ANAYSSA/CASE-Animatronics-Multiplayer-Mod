---
name: case-device-testing
description: Conduct the CASE two-handset acceptance session with ADB, scrcpy, Xcode and scoped gameplay evidence.
---

Identify the physical Android via ADB USB and the paired iPhone via devicectl. Update the installed mod identity while preserving its data. The iOS bundle ID may have a Sideloadly suffix; verify the installed identity and matching development profile. Test each host direction in the same Wi-Fi network. Use scrcpy for CASE on Android and Xcode device capture/console for CASE on iPhone. Keep raw captures and device identifiers in a private working directory.

Mark host and guest actions against one monotonic run timeline. Collect both screens and state after interactions. Include cold start, mid-game join, twelve respawns, skip, shared objectives, picking up the same item, closing a door, reconnect, LAN-only and sustained gameplay. Verify foreground app before UI actions. If iOS requires a user action, give the exact control and expected next screen.

For spatial audio capture the Android playback mix with scrcpy and the iPhone USB output with `tools/mobile/ios_game_audio.m`. Place the listener facing a fixed landmark, keep its own gear quiet and mark the partner's action time and side. Compare equal-distance left/right and same-side near/far. Record both the occlusion state and a matched open/closed-door recording. Keep loudness, ambience, actor identities and host direction with the measurement. Document headphone listening separately when a tester can perform it.
