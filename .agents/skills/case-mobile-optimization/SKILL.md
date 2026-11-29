---
name: case-mobile-optimization
description: Profile CASE frame pacing, host workloads, memory, bandwidth and remote rendering on actual phones.
---

Record the game revision, room direction, live peer count, scene, warm-up and measurement window. Compare the same test workload before and after. Android Unity renders a separate SurfaceView: obtain present timestamps from the game’s BLAST surface and discard zero or pending entries. The UI thread’s Choreographer or app callback frequency measures different work. For iOS, attach a supported Xcode Instruments template to the exact device and game process.

Record bytes and messages per second by direction, observed ticks, queued/coalesced updates, RTT and jitter. Lower packet traffic can coexist with unchanged FPS. Mark unavailable loss or retransmission counters explicitly. Preserve the original player and target architectures. File-size comparisons, emulator fps and display refresh settings do not establish phone performance.

Use the iOS process console for complete telemetry lines. On the development phone, unified logging truncated large JSON samples close to 1 KB. For Android use logcat and measure presentation separately with tools/mobile/android_frames.py. Run tools/mobile/session_report.py against one process log at a time for weighted FPS and stable-roster byte rates.
