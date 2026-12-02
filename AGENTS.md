# CASE mobile co-op

## Shipped players

Android build 104 uses Unity 2021.3.45f2 and iOS build 13 uses Unity 2020.3.3f1. Work in `integrations/mobile` for the installable mod. The earlier C# package has separate source-project entry points. Consult the original game headers, metadata or scene data for each supported build before using an engine method. Preserve existing profiles, the original games and solo campaign behavior.

## Session rules

A phone owns the room and its canonical story, item ledger, enemies, environment and life generations. A guest supplies local input and interaction requests. The host validates requests and publishes outcomes. Compare the guest's applied result with the host before claiming a fix. Treat a new room at the same address as a new campaign. Keep reliable one-time outcomes independent of presentation frames. Render remote actors between snapshots and explicitly reset continuity on teleports and deaths. Match world units to the original controller. Keep private device logs, profiles, signing identities and diagnostic captures outside Git.

## Workflows

The eight CASE skills in `.agents/skills` cover world state, transport, AI, replication, gameplay, measurement, device tests and release verification. Use the corresponding skill when changing that subsystem. For the selected external skills, pinned repositories and tool requirements, see [tooling](docs/tooling.md). For build entry points see [mobile build instructions](integrations/mobile/README.md). Changes crossing thread, platform or authority boundaries warrant an independent review.

## Acceptance for the next playable release

Keep only the current released APK and IPA in the user's CASE-Coop downloads folder. Stage candidates privately. After verifying both new release downloads, replace the previous local pair and move superseded installers to the macOS Trash. Preserve the original game inputs, signing material, saves and projects.

Record the exact candidate, both device platforms, host direction, scenario, expected and observed outcomes. Mark local tests, measurements on one device and paired tests separately. Run both iPhone-host and Android-host, initial entry and mid-game join, host intro skip and reconnect. Verify the same objective, door, key, timer, light and enemy on both screens. Include a guest attracting an enemy, individual and simultaneous deaths, at least eleven repeated respawns with movement, original death presentation and uninterrupted progress for the surviving teammate.

Record frame times, traffic, effective tick rates and memory across a sustained session and after reconnect. Exercise a LAN with no internet while preserving peer connectivity. Check installed app versions, archive hashes and in-place upgrades. Re-run the affected hardware scenarios on the independently reviewed candidate before publishing. Keep unverified rows visible in the test report.
