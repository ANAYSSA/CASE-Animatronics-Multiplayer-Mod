---
name: case-world-synchronization
description: Diagnose host and guest differences in the CASE station, including randomized pickups, doors, objectives and late joins.
---

Capture the host’s full world record and the guest’s *applied* scene state in the same session. In the shipped alpha.1 traces only 11 of 23 pickup paths were identical across platforms. A random drawer parent cannot identify a shared pickup. Compare the authored item/mission identity and reconcile presence, placement and consumption. Door and enemy identifiers should be checked separately.

Follow `integrations/mobile/game/coop_station.cpp` from capture to apply. Log active hierarchy alongside activeSelf on mismatches. Test a guest opening a door, taking a key and advancing an objective, then a late join. A matching transmitted snapshot establishes what the host sent. Verify what the other Unity player actually displays.

The control-room door exposes a personal `LockMode`. RC3 broadcast that property and opened the Android guest's keypad when the iPhone host approached the lock. Separate the authored clue and shared latch state from keypad entry, dismissal, camera parenting and input focus. Test both directions, an incorrect code and the shared unlocked result while the second detective can still look and walk.

In the Android 104 and iOS 13 station, the two electric panels control one shared `EnergyMode`. Both link to the same looping `electricity` AudioSource and have empty `SwitchSounds` lists. No `RoomLight` component resides in either station. The physical RC7 host panel interaction advanced the canonical mission from 3 to 4 and changed energy from 2 to 1. Walk and look from the guest before equating transmitted state with a visible lighting change.

Room-trigger fixtures in both packages contain 19 rooms and 25 boxes. Preserve the shared identity of compound B9, A4, C1 and C2 while evaluating acoustic boundaries. Use `tests/check_station_audio.py` for the original asset bindings and compare `station.audio.roomBoxes`, accepted events and actual recordings on the two devices.
