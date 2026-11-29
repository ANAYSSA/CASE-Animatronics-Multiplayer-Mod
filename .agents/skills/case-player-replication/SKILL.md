---
name: case-player-replication
description: Debug CASE remote character interpolation, size, animations, camera orientation and floating nicknames.
---

Start with `case_game.cpp`, `detective.cpp` and the four baked character assets from `tools/cast/cook_mobile.py`. Measure the live player capsule center and height in world space. Compare the partner’s feet, crown and nameplate against the floor and an authored door on the same frame. The render mesh, local camera transform and physics pivot serve different purposes.

Measure remote presentation cadence separately from network tick rate and screen refresh. On alpha.1 the 100 ms network gate also gated model updates. Test walks, stops, turns and teleports under uneven sample timing. Reset interpolation on reconnect and respawn generations. The original bake has idle, walk and run clips; verify any additional animations through capture and the asset manifest.

The mobile CCM3 cast appends animated palm sockets and head/arm weights. Both game builds have the original flashlight in the right rig and tablet in the left. Transmit each player's sampled switch, intensity and aim separately from camera or body yaw. On the receiving device compare input intent with the instantiated lamp's enabled state, range, cookie and brightness on a wall. A rendered tablet uses the neutral original screen, without creating another player’s CCTV feed.
