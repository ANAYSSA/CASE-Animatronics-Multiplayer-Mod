---
name: case-coop-gameplay
description: Investigate CASE shared story, intro, death presentation, unlimited co-op respawns and safe checkpoints.
---

Original Android 104 and iOS 13 station data agree on 23 ordered story identifiers and 12 checkpoint locations. Resolve methods in both builds. A late client can already have destroyed objects from an earlier objective. Validate fresh joins and returns to a running room. For intro skip, exercise the host command while the genuine opening mission is active, then verify controls, following objective and late-guest behavior on both screens.

Track each detective’s death and respawn generation independently. Exercise the host and guest dying together and at different times, at least eleven consecutive respawns, and immediate walking after each. Check collision at the final standing capsule, camera and input. Keep cooperative life state separate from the solo life counter and purchases. The infinity icon alone proves only UI rendering.

On the physical RC2 pair, WakeUp.SkipMission(true) advanced the shared objective while the gameplay camera was still parented to the mission object. The subsequent destruction of that object left both views at the desk. Check that the camera is back under the player before the original objective is removed. Then verify live camera look and walking on each phone, and check the Unity log for InteractionManager.FindInteractable and DetectLookEyes.GetAngle exceptions. [Device report](../../../docs/mobile-candidate.md)

Read `integrations/mobile/game/campaign_actions.cpp` with `tests/check_station_campaign.py`. The production station references Phone_002 (1) during PhoneInCorridor and Phone_012 during PhoneInDirector. Only the current operator should enter the personal telephone camera. Test simultaneous inputs and normal solo operation after leaving the room. PlayInQuest connects the MiniGame and charger_001. Its original puzzle has four face patterns, eight cards, two card presses per turn and twelve attempts. Both a genuine win and a loss/retry need tests on the host and guest. Charging a personal tablet must retain its owner across the native insertion/removal animation.
