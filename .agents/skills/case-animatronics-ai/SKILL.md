---
name: case-animatronics-ai
description: Trace mobile CASE animatronic visibility, target selection, navigation, threat and kill replication.
---

Inspect the original Cat, Owl and the third station enemy on each build and record their stable scene identities. The host executes the authored AI. Compare host and guest for effective GameObject visibility, animator state, pose and chosen target. Use the engine’s obstruction checks and each enemy’s authored attack reach. Exercise a visible guest, host, occupied wardrobe, closed door and disconnected target.

The delayed wardrobe search and direct proximity take separate code paths. Inspect `station_encounter.hpp` and `coop_station.cpp`. Confirm who received the attack, who retained controls, and who actually saw/heard the encounter on the phones. Distinguish motion replicated in logs from a rendered active mesh.

For the first encounter, operate the original control-room breaker, return through the Scream trigger and answer the corridor phone. In the initial telephone sequence the station's Wolf (the mission field is named Panda) spawns with sight and hearing disabled. The later OnTalkEnd coroutine enables both and assigns its patrol towards the shower. Use the mobile world record to locate the living Wolf. The original mobile Wolf and Cat both have a three-unit attack distance and ten-unit search distance. Check the victim's generation, death cause, and ensuing safe respawn, and record the unaffected witness's view and spatial audio.
