# Development tools for the mobile co-op build

The Android 104 player uses Unity 2021.3.45f2. The iOS 13 player uses Unity 2020.3.3f1. This checkout contains mobile adapters, packaging tools and a reusable Unity package. The retail scenes run inside the supplied players. An Editor-only tool cannot inspect either phone through an APK or IPA. [Mobile build guide](../integrations/mobile/README.md)

## Installed on the development Mac

| Source and license | Selected components and checks |
| --- | --- |
| [Superpowers 7.0.2, MIT](https://github.com/obra/superpowers/tree/22f0b463e7a5e579904dd6211a520321035526f7) | Installed `systematic-debugging`, `test-driven-development`, `verification-before-completion`, `dispatching-parallel-agents` and `requesting-code-review` from the pinned skill folders. Their optional test-bisection script runs the local project's npm tests, which do not apply to these native players. |
| [Game development skills, Apache-2.0](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/tree/c6ca6c41c839b68319ffc08430b99ab768debc32/skills/unity) | Installed `unity-csharp-scripting`, `unity-physics`, `unity-animation`, `unity-navmesh` and `unity-build-pipeline`. These describe Unity 6.3 LTS. Use concepts such as collider bounds, locomotion blending and movement ownership. Confirm every proposed runtime call against both shipped IL2CPP builds. The optional Python checker reads an editable project's assets and metadata. |
| [scrcpy 5.0.1, Apache-2.0](https://github.com/Genymobile/scrcpy/releases/tag/v5.0.1) | The official macOS arm64 release matched the SHA-256 in the upstream [installation guide](https://github.com/Genymobile/scrcpy/blob/c939183a7cdca4599cee337e60bc0e147b6c9828/doc/macos.md). The archive was checked for executable contents, links and paths before extraction. The local CLI reported 5.0.1. It uses ADB to start a temporary screen server on the selected Android device. |

The ten skills are in `~/.codex/skills`. Installed files were compared against the pinned GitHub trees. Upstream licenses and the gamedev collection's NOTICE accompany them. Only the selected directories were installed. The review covered entrypoints, supporting files, optional scripts, examples that invoke external tools, and dependencies. No skill installation hooks or repository-wide setup scripts were run.

For a USB recording on the Mac, set `ADB` to the absolute path of the platform-tools binary already used for the test phone. Run the following while CASE is open. The command records the display locally for 15 seconds without injecting input or collecting audio. The capture frame rate measures the video stream. Use in-game frame timings to evaluate render performance.

```sh
export ADB="/path/to/platform-tools/adb"
"$HOME/.local/bin/scrcpy" --select-usb --no-control --no-audio --no-window \
  --time-limit=15 --record=/private/tmp/case-station.mkv
```

## Reviewed integrations

| Source and license | Decision for these builds |
| --- | --- |
| [Unity Technologies skills, Unity Companion License](https://github.com/Unity-Technologies/skills/tree/3e285ba9f31edd296d1da992d5d7cf1aa2f3ab7b) | Reviewed its 3D collision and AI Navigation guides. Several workflows use the Unity CLI, project package cache and an open Editor. The separate five installed Unity-named skills come from the gamedev collection above. |
| [Unity Agent Plugin 0.1.10-beta, Unity Companion License](https://github.com/Unity-Technologies/unity-agent-plugin/tree/70acf739a1614cc443f839ee311ee30966bb67b6) | Its Codex plugin provides one skill that routes to 33 Unity guides. The five selected reference skills already cover the relevant topics. The plugin supplies no device connection to this game. |
| [Coplay unity-mcp, MIT](https://github.com/CoplayDev/unity-mcp/tree/19b66ecef4ac3a9be22a7a62ea21accb975c39e7) | The inspected Editor package is 10.3.1-beta.11 and requires Unity 2021.3 or newer. Its Python server can drive scene, script and asset changes through an Editor session, offers a local HTTP transport and contains telemetry configuration. No matching editable game project was supplied. No MCP server was registered or started. |
| [Mirror, MIT](https://github.com/MirrorNetworking/Mirror/blob/ff17fbdad17dd9229a9fb1e1ffd7ee58ce33e1f8/Assets/Mirror/Core/SnapshotInterpolation/SnapshotInterpolation.cs) | Consulted its bounded, time-ordered snapshot buffer, delayed display timeline and drift adjustment. Those ideas apply to remote actor rendering. Importing Mirror's C# runtime would require integrating an additional network stack into the two already built players. |
| [LiteNetLib, MIT](https://github.com/RevenantX/LiteNetLib/tree/f5a2ed752597b45e16e4afc575a98d331dfbbe2f/LiteNetLib) | Consulted delivery modes, reliable channel acknowledgements and peer statistics. A packet loss rate requires transport-level evidence. Missed snapshot numbers on a coalescing TCP stream can also come from the application. Keep that distinction in telemetry. |

Mirror and LiteNetLib were inspected as source references. This tooling setup adds no runtime dependencies to either game.
