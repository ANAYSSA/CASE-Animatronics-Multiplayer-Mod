# Mobile candidate device report

The development phones are a physical Redmi running Android 16 and an iPhone running iOS 27.2.1. Both retained their existing co-op installs during the upgrade. The original game inputs are Android build 104 and iOS build 13. Evidence below distinguishes the installed revision from later source changes.

## Before the changes

In the iPhone-hosted investigation the Android handset joined the room over Wi-Fi. At the same time the host showed the introductory sequence and the guest already displayed the objective to find Ben's office. An observation client received 118 station snapshots in 18 seconds. The two different game screens establish that receipt of world updates alone did not keep the players on the same objective.

On the physical Android, SurfaceFlinger recorded 452 presentation intervals in 15.06 seconds. Average frame rate was 30.01 FPS, p95 frame interval was 33.57 ms and the longest interval was 44.45 ms. Process PSS was 650 MiB. Roles and workloads differ between this capture and the candidate startup capture.

## RC2 on both phones

Test pair identified by APK SHA-256 prefix `6a2c953e` and IPA prefix `c55f3a80`. The signed APK passed verification for both ARM ABIs. Both packages have the same cooked character set. The iOS package was signed for the development handset and installed under its existing co-op bundle identifier.

| Scenario | Observation |
| --- | --- |
| Android hosts, iPhone joins | The user joined the room from the iPhone. The Android roster displayed both nicknames. The iPhone waiting screen named the same host. Starting on Android opened the station on both. |
| Host skips opening | The host button appeared during the opening. Both devices changed from story index 1 to 2 and showed the same control-room objective. Both cameras remained at the desk with cinematic bars and no movement controls. This build fails the skip test. |
| Unity errors | The iPhone player logged repeated exceptions in `InteractionManager.FindInteractable` and `DetectLookEyes.GetAngle` around the transition. The device console confirmed the errors even while both peers reported the same story index. |
| Android frame delivery across launch | 894 intervals in 30.02 s, 29.78 FPS, p95 44.44 ms and maximum 199.92 ms. Process PSS was 522 MiB. This capture includes entry into the station. |
| LAN observations | The Android host recorded about 10 network ticks per second in the first five-second windows. A separate link check received replies to 24/24 ICMP echo requests with one duplicate and mean RTT of 132 ms. This sample measures the diagnostic probes. TCP application records expose RTT, jitter, bytes and messages; raw packet loss is unavailable in that stream. |

## Acceptance checks

### RC3 on both phones

APK SHA-256 prefix `67fbb815`, IPA prefix `62a886a9`. Both were installed over RC2. The physical iPhone hosted and the physical Android joined by selecting the room from its Wi-Fi discovery list.

| Scenario | Observation |
| --- | --- |
| Skip and recover control | The iPhone host skipped the opening and could walk and look around. Both screens showed the control-room objective and the other detective. On Android the guest walked 2.72 game units while the host stayed in place. Both players reported a live camera parented to the player, enabled controls and cinematic mode off. |
| Console after skip | The repeated RC2 camera-related exceptions disappeared from the inspected windows. The iPhone logged a separate exception in the dialogue playback coroutine when skipping. |
| Unlock the control room | The iPhone host opened the keypad and unlocked the door. Both phones advanced to objective 3, including the Android prompt to find and turn on the electrical panel. The user observed the keypad itself opening on the Android guest when the iPhone host entered it. This fails the local-input check. |
| Frame pacing and traffic | Android presented 1,202 intervals in 40.05 s at 30.01 FPS, p95 33.61 ms and maximum 50.14 ms. PSS was 562 MiB. In 29 Android and 45 iOS five-second runtime windows, median FPS was 30.01 and 30.05 respectively. Median network tick rates were 10.00 and 10.01 Hz. Kernel TCP retransmission counts were readable on both platforms. Mac observation joins were used for short pose measurements. |

### RC4 on both phones

APK prefix `92c8ece4`, IPA prefix `13a58971`. On the same physical pair the iPhone hosted. Its gameplay camera and controls recovered from the intro skip. The earlier dialogue exception was absent during this transition.

The user opened the control-room keypad on the iPhone and confirmed that only the person entering the code saw it. The iPhone recorded local keypad focus at objective 2. All 12 Android objective-2 samples recorded an empty local keypad. Both entered objective 3 when the door unlocked. This test verifies host-side entry in this direction. It does not exercise the guest submitting the correct code.

The iPhone label reported a 60 Hz display, and the Android label reported 90 Hz. Both games recorded about 30 FPS with the co-op target unset in the measured windows. Playback calibration captured actual stereo game output on USB from each phone at 48 kHz. A calibration recording establishes the audio capture path. Direction, obstruction, decibel falloff and room acoustics need isolated gameplay events. The tester currently has no headphones available.

### RC5 and RC6 on both phones

RC5 used APK prefix `fada1b0e` and IPA prefix `03679384`. The Android host and iPhone guest entered the same corridor. The original local flashlight visibly lit the wall on Android. Its network switch stayed off because the adapter read the native Unity Light, which the station's original shader controller leaves disabled. The tablet's wielded flag also stayed set while the local player opened the camera screen.

Both phones recorded their actual 48 kHz stereo output. With the iPhone still and the Android detective walking, the iPhone reproduced the original `footstep_L_03`. In a band-limited comparison against the original clip, waveform correlations were 0.930, 0.997 and 0.718. For the source on the left, the left channel was 11.72 dB louder. On two passes to the right, the right channel was 4.30 and 7.53 dB louder. A 1.82-unit unobstructed instance was 25 dB louder than a 10.1-unit obstructed instance. Both distance and obstruction changed in this comparison.

RC6 used APK prefix `efd62d87` and IPA prefix `a5d1d2b5`. With iPhone hosting, Android joined after the opening. The receiver tracked the sender's flashlight switch, power, and original 75-degree cone with its 30-unit range and cookie. The corridor's custom baked wall still remained dark with only the partner’s native Unity light. The tablet screen opened on Android only. The iPhone retained its first-person corridor and received the partner's raised/lowered tablet state. Guest flashlight audio events reached iPhone’s event journal, but no matching clip played. The subsequent candidate changes the station shader pass and binds the audio clips again after the opening camera returns.

Across 61.21 seconds of paired RC6 play, the Android median game rate was 30.01 FPS. An independent 10.40-second SurfaceFlinger capture measured 30.01 FPS and p95 frame interval 33.54 ms. No headphone listening test was performed.

### RC7 on both phones

The Android host used APK prefix `ca77ff97`. The iPhone guest used IPA prefix `27c6ae17`. Both joined the police station on Wi-Fi. Private device recordings and screenshots stayed outside the repository.

| Scenario | Physical observation |
| --- | --- |
| Partner lights the corridor | With its own torch off, the iPhone saw the Android beam illuminate the door. With the iPhone camera fixed, mean luminance in the same door crop changed from 0 to 60.7, back to 0, and then to 60.9 on a 0–255 scale. A neighbouring control crop stayed around 7.7. |
| Both torches on | The source and receiver logs kept both switches independent. A second surface pass submitted 45–92 triangles in sampled frames. On iPhone, an alternating five-frame series held the local torch at full power. Turning the partner beam on and off produced no measurable difference on the sampled wall. Its world position and projection are instrumented for a repeat test. |
| Opposite-side steps | For the same original `footstep_L_01` played by iPhone, Android measured the left channel 7.18 dB louder at −69°, then the right channel 7.06 dB louder at +91°. |
| Torch clicks | Both USB audio recordings contained the original switch clips. Android-to-iPhone waveform correlations for three marked clicks were 0.364, 0.324 and 0.531. The corresponding off-event controls fell near 0.03–0.04. The reciprocal iPhone-to-Android events also matched. |
| Control-room keypad and electric panel | Android displayed the keypad. On iPhone the partner raised her hand to the lock and the investigator retained the corridor view. Unlocking the door advanced the objective on both. Operating the electrical panel then changed both from objective 3 to 4 and energy 2 to 1. The iPhone's right-wall crop changed from 56.9 to 17.8 and the far wall from 30.4 to 12.0. Each shipped panel has an empty list of switch clips. |
| Android frame pacing | With both switches on, 312 presented frames over 10.36 seconds measured 30.01 FPS with p95 33.56 ms. A separate capture including the first appearance of the Officer had a 222.15 ms maximum interval. An Android camera crop also exposed the original black first-person torch proxy blending into the remote hand. |

The Android host answered the original station telephone. The Wolf subsequently selected the Android host, then the iPhone guest. Only the selected detective died on each occasion. The first iPhone witness recording matched the original detective vocal at 10.7 game units (correlation 0.986). Both detectives successfully returned to life generation 1. Android regained control at a grounded placement and the iPhone walked after respawn.

The iPhone tester reported seeing the respawn menu without the Wolf screamer. The Android victim capture shows the station cut away before the menu appears. The surviving iPhone retained its corridor view. On both victims the actual stereo recording matched the original Wolf screamer track (0.861 on Android and 0.858 on iPhone), while the victim camera missed the animation. This build fails the victim camera test.

The recording of the door opening also matches the original clip on the Android host (0.937) and on iPhone at 5.82 game units (0.471). The door was almost directly ahead of the iPhone. Its left and right channel levels differed by 0.09 dB.

### Controlled secondary-light test on Android

With RC8 on the physical Android, a test peer stood 0.65 game units to the side of the observer and aimed at the door wall. The 24×24-pixel crop centred on a submitted triangle stayed at 49.8/255 through two on/off cycles with both torches at full power. The candidate now sets the supplemental mesh bounds from its lit triangles. At the same observer pose, while the local light remained at full power, the crop measured 207.2 with the partner light on, 49.8 with it off, and 207.7 with it on again. Two control areas stayed at 3.4 and 48.4. This test used an on-device Unity renderer and a protocol test peer.

### RC9 on both phones

The Android host used APK prefix `4a0cbf8a`. The iPhone guest used IPA prefix `6a54de7c`. In the starting corridor both detectives stood still and the iPhone's own flashlight stayed on. Three times the Android player switched their own light on and off. Six iPhone screenshots show a distinct moving-light contribution on the control-room door. In the same 32×32-pixel patch of the 700-pixel-wide capture, luminance measured 36.2/135.1, 36.2/134.2 and 36.2/135.2 (off/on, 0–255). Two unlit control patches remained at 14.3 and 9.5. Room snapshots on either side of each capture confirm the guest light was at full power and both players stayed in place. This verifies two independently switched lights on the same physical iPhone image.

**RC9 telemetry window.** On 30 November, the Android host logged 17 complete five-second samples ending from 01:42:14 to 01:43:35 local time. This covers 86.14 seconds and host world revisions 1849 through 2520. The iPhone guest and a Mac observation client were connected.

| Measurement | Observed in this window |
| --- | --- |
| Android frame delivery | Unity counted 29.95 FPS on average. The median of the five-second p95 frame times was 33.39 ms. One frame reached 199.93 ms at objective 5. The panel reported 90 Hz and the mod left the game frame limit alone. |
| Host workload | The median network tick rate was 10.00 Hz. Host adapter work per tick averaged 4.45–7.26 ms across the windows, with a median of 6.08 ms. |
| Campaign | The host and the guest's reported objective agreed in every sample, with six at objective 3, four at 4 and seven at 5. The host recorded the electricity change from 2 to 1. All sampled enemy records were inactive, so this window does not measure pursuit or attack load. |
| LAN traffic | Over the 81.04 seconds between the first and last counters, the host sent 139,929 bytes/s and received 2,862 bytes/s across its two sockets. Median reported RTT was 18.14 ms and the highest was 200.58 ms. TCP retransmissions increased by 89. These counters include the Mac observer. The per-packet loss rate is unavailable. |
| Station audio | The host registered 25 volumes in 19 rooms. It played 17 additional direct events. Its occluded-event counter went from 0 to 9 and its sample-scheduled reflection counter from 17 to 21. Reported reflection delays were 6.00 and 12.14 ms, with a configured gain of 0.12. The voice-pool exhaustion counter stayed at zero. |

The Android report can be reproduced with `tools/mobile/session_report.py` against game-process logcat filtered to `CASE-Coop:I`. The saved QA extract is `rc9-station-report-android.log`, SHA-256 prefix `02d05067974a`. Use the world revisions above to select the same records. Individual FPS values come from Unity's frame counter. The per-tick workload is the adapter's own timing.

The RC9 iPhone process console contained no complete metrics records during this trial. The host forwarded whole records to stderr, while the larger records used the chunked format. Android recorded up to 4,548 bytes per reassembled sample. Measurements for iPhone frame time, workload and network traffic therefore remain open for RC9.

Reflection counters confirm calls to the audio scheduler. This trial did not isolate the reflected sound in stereo output or measure the listener's perceived direction. RC7's recorded left/right footstep test is documented above. RC9 also predates the correction for an L-shaped room where a shared interior face could generate a reflection.

Both phones recorded their stereo output during the same two Wolf attacks. The comparison used a 190 ms excerpt of each platform’s original clip, band-limited to 350–3,200 Hz. Each event and its two controls used the same search window, from 0.35 s before the marker to 1.45 s after it. The control markers were 4 and 2 s earlier. Android timing was estimated from the final capture packet because scrcpy flushed its start message at shutdown.

| Wolf attack and listener | Original clip | Event correlation | Highest off-time correlation | Left minus right at match |
| --- | --- | ---: | ---: | ---: |
| #168 Android victim | `panda_screamer_1` | 0.997 | 0.091 | −0.03 dB |
| #168 iPhone witness, 12.18 units away at −2.5° | `breath_scary1` | 0.275 | 0.073 | +0.51 dB |
| #179 iPhone victim | `panda_screamer_1` | 0.861 | 0.101 | +0.15 dB |
| #179 Android witness, 2.35 units away at +111.9° | `breath_fuck` | 0.578 | 0.062 | −17.28 dB |

The Wolf’s screamer was centred on each victim. The original detective vocal was nearly balanced for the iPhone witness, who faced the distant victim. The right channel was stronger for the Android witness, who had the nearby victim to the rear right. Both witnesses’ matched signals exceeded the off-time controls. The recordings capture the mixed game output, so these two attacks alone cannot separate attenuation due to distance from other sounds or obstructions.

On RC9 the Wolf first attacked the Android host. The iPhone retained its first-person view of the corridor and saw its partner fall. The Wolf then caught the iPhone guest. Both victim recordings show the Wolf approaching the camera and opening its jaws before the respawn dialog. The iPhone player confirmed movement after respawning. The session ended with the Android life counter at 9 and the iPhone counter at 3, both alive. Eleven successive respawns on a single device, a complete campaign, and headphone listening remain open for this prerelease.

### Outstanding scenarios

Repeat the complete suite with iPhone hosting RC9, including guest-initiated pickups, reconnects and sustained gameplay on an isolated LAN. The handsets exercised several shared objectives and two separate deaths during this run. The simultaneous-death and full-campaign scenarios still need a dedicated pass.
