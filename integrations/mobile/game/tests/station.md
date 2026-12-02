# Native station checks

Run from the project root. The two archive inspections read local inputs and do not extract game files into the project. The scene comparison requires UnityPy.

```sh
python3 integrations/mobile/game/tests/check_station_members.py "$CASE_ANDROID_XAPK" "$CASE_IOS_IPA"
python3 integrations/mobile/game/tests/check_station_story.py "$CASE_ANDROID_XAPK" "$CASE_IOS_IPA"
c++ -std=c++17 -Wall -Wextra -Werror integrations/mobile/game/tests/encounters.cpp -o /tmp/case-encounters
/tmp/case-encounters
```

Android build 104 and iOS build 13 expose the station bindings checked by the current metadata test. Their authored station scenes match on all 23 ordered story identifiers, 12 checkpoint marker paths and 8 story-trigger objects containing 12 box volumes. The encounter test exercises 100 successive lives, including the attack boundary, repeat-hit suppression, and restoring an authored attack radius when leaving a session.

## Death and checkpoint behavior

On Android build 104, `Animatronic.OnPathCompleteUpdate` checks the scene instance’s `KillDistance` and eye detection before selecting attack state 5. The Cat’s update calls the inherited animatronic update. `Owl.FixedUpdate` also checks its configured reach and visibility before starting its attack coroutine. The delayed wardrobe search can also dispatch an attack independently of proximity. The host retains the search-attempt count during that scheduled search and applies its original 11-in-100 discovery chance to a hidden occupant of the searched wardrobe. The stock search still selects the next destination. Both original attack coroutines call the player’s death and scene-transition routines. A LAN host delegates these proximity encounters to the match for its lifetime, while retaining each enemy’s authored radius and using the current detector state. The match reports the hit to one player and gates that player’s controls. When the session releases a surviving scene instance, its original reach is restored.

`PlayerHandler.Respawn(Vector3, Quaternion)` updates camera aim through `AimingControl.SetupRotation`. Android’s implementation keeps the previous height when moving the player. The adapter places the player at the authority’s complete checkpoint position after that call. `LineStory.GetIndex()` returns the next index after `CurrentStoryPoint`. The adapter captures authored checkpoint locations before completed mission objects are destroyed and uses the most recent reached marker.

`LineStory.LoadPoint` walks the story from its beginning. Applying it to every snapshot would repeat earlier mission effects. Guests advance through each currently active objective once and receive the host’s keyed trigger flags. A guest whose own story has already moved ahead can have destroyed its earlier objective objects. The match detects persistent progress ahead of the host and requests a fresh station instance before resuming replication. A new room epoch also invalidates progress retained from a different host instance.

Android call-flow inspection and metadata/asset matching on both platforms support these checks. A device session remains necessary to confirm attack timing, player-control recovery, mid-cutscene joins and checkpoint behavior in the actual scene on each platform.

## Second mobile playtest

The recorded iPhone and Android sessions used the same 26 door/enemy hierarchy paths and eight trigger paths. Only 11 of 23 pickup paths matched between the two station instances. Notes, the red card and lockpicks occupied different randomly selected containers. Randomly reparented pickups use their unique typed identity first. Cards use the original card ID and papers use the original paper number. An ambiguous identity requires the matching hierarchy path. A guest applies the host's pickup position and sends its interaction to the host for distance, obstruction and current-state checks.

The station authors two wake-up objectives. Their ARM64 `SkipMission(true)` implementations update the station and call `LineStory.Next`. The stock intro coroutine normally restores the first-person camera from its temporary cinematic parent. Skipping bypasses that return and destroys the mission anchor. The adapter restores the original camera and its item-camera child before advancing, then releases cinematic bars and input. Stop the active dialogue coroutine before releasing its current clip. The captured RC2 iPhone replay produced repeated null camera reads from `DetectLookEyes.GetAngle` and `InteractionManager.FindInteractable`. Both phones regained the HUD and movement and those camera errors disappeared in RC3. The later dialogue cancellation change has its own hardware test. The room host can request this operation only while one of those objectives is current. The two builds also contain `FreeRoamTime` with its own mission timer. The `Text` named `Timer` in the station belongs to `OfferWindow` in both packages. No `TimeSystem` or `TimeLabel` instance was found in either serialized station. The replicated clock only touches an identified mission field when that same mission is active.

The player has a rigidbody with its vertical translation constrained and a vertical capsule centred 0.16 units above its pivot. The authored Android capsule is 2.4 units high and has a 0.5-unit radius. A checkpoint supplied directly to the previous network teleport could place the lower portion of the body inside geometry. A LAN respawn now derives the pivot from live bounds, probes walkable ground and checks standing clearance. If neither the checkpoint nor entrance has room, placement fails. Run the geometry and pickup-identity regression with:

```sh
c++ -std=c++17 -Wall -Wextra -Werror integrations/mobile/game/tests/station_authority.cpp -o /tmp/case-station-authority
/tmp/case-station-authority
```

The original Wolf/Cat and Owl attack coroutines can call `ShowDieScreen` and reload the solo scene. The authored presentation uses an animator boolean, a screamer sound, and for some variants a bone named `Cam_locator`. The cooperative victim borrows those individual presentation assets while the host keeps its per-player life ledger. Only a device session establishes whether the selected animation, sound, camera and controls recover correctly on each platform. An encounter, ten or more respawns, and a complete story run still need physical checks.

The network/presentation policy tests compile independently of Unity. From the repository root run

```sh
for test in pose_playback presentation_edges life_ticket recovery_policy frame_budget
do
  c++ -std=c++17 -Wall -Wextra -Werror "integrations/mobile/game/tests/$test.cpp" -o "/tmp/case-$test" || exit 1
  "/tmp/case-$test" || exit 1
done
```

For a physical frame-rate comparison, use the same scene, host role and camera angle across candidates. Capture two or more complete five-second game telemetry windows plus Android SurfaceFlinger or the iOS frame timeline. Compare display refresh, requested cap, observed FPS and p95 frame time, then leave the room and check that the original cadence returns. A 60 Hz display callback alone measures neither the number of Unity renders nor the number of frames presented.

## Personal puzzles, awards and shared state

The operator owns their keypad, typed digits, camera, hands and controls. The host checks a guest submission against the current authored mission door, the displayed scene clue, distance and obstruction. On remote success it calls the original latch setter and mission delegate. The host only closes a keypad on their own device when they are currently using that same door. Door position and lock status are shared. Replay of another completed objective temporarily detaches its teleport marker so a teammate can keep their current position. The campaign phone callback is limited to the current mission’s designated telephone.

The station generates two separate four-digit clues. The paper controls the dispatch door, and the projector controls the ventilation monitor. Both values come from the host. Door snapshots include the latch, the side on which the door opened, its resting hinge rotation and a revision. A second tap based on the same revision can only produce one committed transition. For a simultaneous-press test, have each guest face the same leaf until the hand icon appears, then compare the revision and hinge under `station.doors` on the host and both guests. A lone guest should also be able to close the open door and reopen it.

A host reserves a pickup while its original managed callback runs. The reservation commits on the game object's actual disappearance. Exceptions release the reservation and a still-visible pickup can be retried after one second. Check wrong code, correct code while the observer can move, remote and duplicate pickups, and reconnect before labeling this scenario complete.

### Original campaign interactions

Run the original-scene check against the two local archives, and the lease, card-choice and in-progress tablet animation regression.

```sh
python3 integrations/mobile/game/tests/check_station_campaign.py "$CASE_ANDROID_XAPK" "$CASE_IOS_IPA"
c++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined integrations/mobile/game/tests/campaign_actions.cpp -o /tmp/case-campaign
/tmp/case-campaign
```

The two station scenes reference the same two narrative phones, one eight-card minigame, one charger, two safes and four animated storage fixtures. The board uses four original faces, two selections per turn and twelve attempts. A guest lease covers one original operator and objective. The host evaluates card selections against its own board. Personal phone camera and card UI belong to the operator. Phone completion applies the author's shared terminal world state. Intermediate camera movement and phone dialogue remain local to the caller.

For device acceptance, try these actions in both host arrangements.

- Call the corridor phone during `4_PhoneInCorridor` or the director’s phone during `15_PhoneInDirector`. Press together on both devices and confirm one operator, uninterrupted observer movement and one objective advance. Leave the room and check the original phone callback in a subsequent solo run.
- During `11_PlayInQuest`, use the `MiniGame` console. An invalid or partial card selection must leave the objective active. Verify both an actual loss and a completed board, retry, and one shared objective transition after the original win. Confirm that reconnecting the observer leaves the operator's board intact.
- Insert and retrieve a partially charged tablet at `charger_001`. Disconnect during insertion, reconnect and confirm that the previous operator can use their own tablet. Other players should see the charger lamp and tablet without losing their local controls.
- Open a safe or drawer on one phone while the other phone sees the cabinet. Compare the open/closed outcome and contained pickup on the second phone, then rejoin the room and repeat.

## Spatial audio

Run the host-side sound cursor, bounds, occlusion-gain and reconnect tests and check original assets in both local packages.

```sh
c++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined integrations/mobile/game/tests/spatial_sound.cpp -o /tmp/case-spatial-sound
/tmp/case-spatial-sound
python3 integrations/mobile/game/tests/check_station_audio.py "$CASE_ANDROID_XAPK" "$CASE_IOS_IPA"
```

Each world carries the host’s ordered event counter and up to 64 recent voices for a three-second window. A new listener establishes a baseline on its first world. Receivers discard already applied or expired events. A missing retention window is counted in diagnostics. A slow link can drop stale sounds deliberately. The guest never requests an arbitrary audio clip or transmits audio samples.

| Event | Playback source | Scope of verification |
| --- | --- | --- |
| Steps, running, wooden-floor variations | The moving player's stock step cycle and selected clip, identified from six original controller arrays | Validated both source-player implementations. Check both operator roles for one local step and one spatial remote step. |
| Flashlight and tablet | The authored on/off clips from the equipped tablet component, positioned on the acting player | In a paired RC7 recording, source matching confirmed the original torch switches both ways. Check tablet transitions and a closed door separately. |
| Doors and switches | Open/close pulse from the actual door leaf. Original switch, lamp, metal-door and electrobox feedback preserved for the operator and host | Authored door cues are detached for the co-op scene lifetime and restored on exit. Verify open/close while an observer is in another room; radio and shower loops still follow their original components. |
| Pickups | The object's original pickup clip at its pre-consumption position | Remote award suppresses local centered playback on the host. Test duplicate/failed requests and random spawn paths. |
| Animatronic steps | The original host animation events. Observers use the same actor's gait-specific walk/run clips and host movement distance | Observer foot timing approximates stride. Owl has no matching walk/run foot clip arrays. |
| Death | Original first-person screamer only on victim. The detective's original fear vocal at the victim’s location for witnesses. Attack animation uses the authored enemy/cover variant | Verify hidden and standing victims independently, the specific source/clip, then subsequent life. |

The output uses Unity stereo 3D placement, distance falloff, a solid-collider test along the line to the active listener, and an early room reflection approximated from the nearest horizontal room boundary. The station contains 19 rooms and 25 box triggers in each build. Compound rooms share one acoustic identity; adjacent box seams do not produce an internal reflection. Check the actual volume count, last reflected gain, and delay on each device. There is no material-specific absorption or full acoustic simulation. The four-player Android soak captured an indefinite UnityMain stall inside the internal delayed audio method. Each receiver now starts due early reflections from its regular Unity update with the public no-argument playback method. The maximum timing precision is one local game frame. Telemetry reports completed starts as `framePlayedReflections`. The bounded pool contains up to 24 native voices, including reflections. [Unity audio bindings](https://github.com/Unity-Technologies/UnityCsReference/blob/2020.3/Modules/Audio/Public/ScriptBindings/Audio.bindings.cs#L666-L684) Long sounds use the emission-time direct path for the added voice. The host samples obstruction on already-active original world emitters about five times per second.

`station.audio` records per-kind playback counters, cursor gaps and expiry, exhausted voices, last original clip name, source, listener, right-side dot product, distance and obstruction. For a paired test walk on the observer’s left and right, compare the same cue near and far, close a door, then test a death near a teammate and in the next room. Capture the original device or digital stereo output as well as metrics. A zero gap log certifies event delivery for that interval only.

### Partner equipment and lighting

Run `tests/check_hand_gear.py <original.xapk> <original.ipa>` with UnityPy. The two known station builds attach the tablet to the left hand and the torch to the right. Ownership, tablet zoom, the flashlight switch and emitted light are separate observations. The native stock Light is disabled on both platforms. The original flashlight controller activates `Shaders.FlashLightParams` to draw against the station's baked surfaces. The remote tablet carries the shipped off face when lowered and its static NO SIGNAL texture when raised. Its CCTV feed stays on the device using the tablet. The local torch state comes from the active hand rig. The remote model uses the original textured Flashlight with Atlas_Props_2 from the same grip. Equipment diagnostics record the culling bounds, three world-space mesh dimensions, offset from the socket and projected footprint in bottom-left-origin game pixels. The game can replace first-person culling bounds without changing the actual vertices.

For a paired check, put one detective near a wall and hold the other in a fixed viewing position. Measure these cases on both platforms.

- Lower and raise the same tablet. The held flag should persist, while zoom, the arm pose and the screen position change together.
- Toggle the source torch while the observer's own torch is off. Compare the actual illuminated wall or floor in an on/off image pair. Compare the sender's switch, active shader, intensity and orientation with the receiving light. Look for the original 75-degree, 30-unit spot and the device's own FlashlightCookie.
- Turn both torches on, face different surfaces, then turn just one off. The local torch should retain its direction and illumination. A supplementary partner light on a baked surface records its drawn triangle count, scan count, last update and maximum update time under `equipment.*.rendered.surface`. Use the reported target receiver and projected sample on that surface to frame the screenshot comparison. Inspect a doorway edge, a moving door and a light pointed away from any receiver. The supplementary pass samples a 9 × 9 grid against rendered mesh colliders and thin slabs. Small gaps and curved surfaces can lose coverage. The 0.65 ms target divides sampling across frames. Component lookup, an individual physics query and the mesh upload can extend a frame.
- Repeat with the same view, role and lights off and on. Compare Unity p95 against Android SurfaceFlinger presentation intervals. The development phones expose presentation time more readily than GPU hardware throughput. Record the metric actually sampled.

An empty `lamps` object is expected in these two station scenes. Neither contains a `RoomLight`, `Interactible_Lamp` or `Interactible_Switch` instance. The original `StationLightControl` applies its `EnergyMode` through `LightmapMagic.SwitchConfig`. The panel interaction in RC7 advanced story 3→4 and energy 2→1 on both phones. Both original panels have zero entries in SwitchSounds and point to one shared ambient AudioSource. The original PlaySound returns before PlayOneShot when its list is empty. The co-op adapter emits no extra mechanical click from these empty lists.
