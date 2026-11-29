# Native station checks

Run from the project root. The two archive inspections read local inputs and do not extract game files into the project. The scene comparison requires UnityPy.

```sh
python3 integrations/mobile/game/tests/check_station_members.py "$CASE_ANDROID_XAPK" "$CASE_IOS_IPA"
python3 integrations/mobile/game/tests/check_station_story.py "$CASE_ANDROID_XAPK" "$CASE_IOS_IPA"
c++ -std=c++17 -Wall -Wextra -Werror integrations/mobile/game/tests/encounters.cpp -o /tmp/case-encounters
/tmp/case-encounters
```

Android build 104 and iOS build 13 expose 104 station member records used by the adapter. Their authored station scenes match on all 23 ordered story identifiers, 12 checkpoint marker paths and 8 story-trigger objects containing 12 box volumes. The encounter test exercises 100 successive lives, including the attack boundary, repeat-hit suppression, and restoring an authored attack radius when leaving a session.

## Death and checkpoint behavior

On Android build 104, `Animatronic.OnPathCompleteUpdate` checks the scene instance’s `KillDistance` and eye detection before selecting attack state 5. The Cat’s update calls the inherited animatronic update. `Owl.FixedUpdate` also checks its configured reach and visibility before starting its attack coroutine. The delayed wardrobe search can also dispatch an attack independently of proximity. The host retains the search-attempt count during that scheduled search and applies its original 11-in-100 discovery chance to a hidden occupant of the searched wardrobe. The stock search still selects the next destination. Both original attack coroutines call the player’s death and scene-transition routines. A LAN host delegates these proximity encounters to the match for its lifetime, while retaining each enemy’s authored radius and using the current detector state. The match reports the hit to one player and gates that player’s controls. When the session releases a surviving scene instance, its original reach is restored.

`PlayerHandler.Respawn(Vector3, Quaternion)` updates camera aim through `AimingControl.SetupRotation`. Android’s implementation keeps the previous height when moving the player. The adapter places the player at the authority’s complete checkpoint position after that call. `LineStory.GetIndex()` returns the next index after `CurrentStoryPoint`. The adapter captures authored checkpoint locations before completed mission objects are destroyed and uses the most recent reached marker.

`LineStory.LoadPoint` walks the story from its beginning. Applying it to every snapshot would repeat earlier mission effects. Guests advance through each currently active objective once and receive the host’s keyed trigger flags. A guest whose own story has already moved ahead can have destroyed its earlier objective objects. Door, encounter, inventory and trigger snapshots still apply, while local cutscenes may diverge until the host reaches the same point.

Android call-flow inspection and metadata/asset matching on both platforms support these checks. A device session remains necessary to confirm attack timing, player-control recovery, mid-cutscene joins and checkpoint behavior in the actual scene on each platform.
