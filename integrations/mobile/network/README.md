# Native LAN transport

This C ABI builds a linkable Go implementation of the CASECOOP/1 protocol. An iOS application links the ARM64 static archive. Android links the ABI-matched shared library. The native library performs its own socket I/O and interoperates with the Unity package. Its public API uses UTF-8 JSON and opaque per-session handles. [C header](case_net.h) · [Managed protocol](../../../Packages/com.casecoop.lan/Runtime/Net/LanSession.cs)

Create a handle with `case_net_new()`. Pass each request to `case_net_call` and poll `case_net_next` on the game thread. A null event pointer means the queue is empty. Release every returned string with `case_net_free` and release the handle with `case_net_close`. Requests are thread-safe. Route gameplay only from the game thread.

| Operation | Additional JSON fields |
| --- | --- |
| host | name, room, optional password and port. Port 0 chooses an available TCP port. |
| join | IPv4 address, name, optional password and port. Default TCP port is 47772. |
| start, reconnect, leave | No additional fields. Reconnect retains the previous identity in the current handle. |
| command | data, a UTF-8 string delivered to the host with the authenticated player ID. |
| world | data, a full snapshot published by the host. Joining and reconnecting players receive the latest snapshot. |
| discover | Starts IPv4 UDP discovery on Android and desktop. iOS uses the native Bonjour browser. |
| reportRoom | address, port, room, players, started, locked. Supplies a resolved Bonjour/NSD result. |
| state | Optional brief=true omits latestWorld for UI refreshes. |
| panel | Reads the roster and event journal from the host, with locally measured FPS, tick frequency and transport metrics. |
| kick | player, the signed-in seat ID of a connected guest. Host only. The identity remains excluded until the room closes. |

Successful calls return `{"ok":true,"state":{...}}`. The state contains host, connecting, connected, started, locked, localId, status, room, port, players, addresses and rooms. Each player has id, name and online. An error returns ok=false and error. Events have kind changed, command or world. Command events contain player and data. World events contain data. A changed event tells the UI to read the latest state. Session events coalesce repeated state and snapshot updates.

## Original station pause menu

In a co-op station the checkpoint button in the original pause menu opens **Мультиплеер**. Opening the panel resumes the stock simulation. Guests can return their character to a safe spot. The host can confirm a shared checkpoint rollback. Single-player retains the stock button. The four portraits use the same Rocketbox characters as the investigation.

The host records the most recent 40 membership, life and story changes in memory. The native guest requests this information once per second while the panel is visible. Ping is measured by round trips over the current TCP connection. An unmeasured value is shown as a dash. The panel shows the percentage of outgoing TCP segments retransmitted when both kernel counters are exposed. The host displays its outgoing direction for each guest. On a guest, the host row shows the guest’s outgoing direction. End-to-end IP packet loss remains unavailable. Objective divergence counts connected, ready actors reporting a different story index from the host.

## Build and test

Use a Go toolchain with CGO, a full Xcode installation and Android NDK r27c or compatible. These commands run from this directory. Set CASE_NATIVE_OUT to an output directory and ANDROID_NDK_HOME to the NDK root. Select a full Xcode developer directory for xcrun. The reference build used Go 1.27.1, Android API 24 and an iOS 13 deployment target.

```sh
python3 build.py --out "$CASE_NATIVE_OUT" host ios-arm64 android-arm64 android-arm
python3 tests/link.py --out "$CASE_NATIVE_OUT" --ndk "$ANDROID_NDK_HOME"
dotnet run --project tests/Interop.csproj -- "$CASE_NATIVE_OUT/host/libcasecoop_net.dylib"
```

The mobile checks compile and final-link ordinary C consumers into three mobile executables and verify Android ELF page alignment. The macOS test runs both hosting directions against the actual C# session over UDP and TCP. Device execution, OS permissions and the game scene are separate integration checks.

## Runtime measurements and snapshot traffic

During an investigation, the Android and iOS game adapters emit a `CASE metrics` JSON line every five seconds. Android uses the `CASE-Coop` log tag. The iOS host writes through its ordinary console logger. The record includes Unity frame count, average frame time, sampled frame-time p95 and maximum, network ticks per second, local and authoritative story indices, the latest per-player progress and station diagnostics. A delayed game callback can miss an individual Unity frame-time sample. The average FPS uses the Unity frame counter and elapsed monotonic time.

Both supported station builds drive the frame limit from `LunarConsoleActions.Update`. The adapter reads the active writer’s original `DebugVariables.fpsLimit` and keeps explicit player caps. With the original default of -1 and a display reporting at least 60 Hz, it temporarily suspends that writer and requests a refresh divisor of 60 FPS or higher, such as 60 on a 120 Hz panel. The console value and saved settings remain owned by the game. Two consecutive five-second intervals averaging below 80% of target or exceeding 1.9 target frame intervals at p95 release the override. Leaving the station also returns control to the game. If no active writer can be read, Android can use the native get-target binding, while iOS retains its existing limit. `displayHz`, `coopFrameTarget` and, on fallback, `restoredFrameTarget` record the decision. [Unity mobile frame pacing](https://docs.unity3d.com/2021.3/Documentation/ScriptReference/Application-targetFrameRate.html)

The native session's `metrics` request returns cumulative post-authentication framed bytes, framed messages, coalesced outgoing worlds, differential frames and ping samples for current peers. RTT comes from a timestamped round trip on the same TCP stream. Jitter is a smoothed absolute change between consecutive RTT samples. Read RTT and jitter together with `rttSamples`. TCP hides link-layer packet loss, so `packetLoss` is null. A skipped snapshot revision records a presentation update that was superseded. Link loss requires a packet capture or OS-level transport instrumentation.

During a session with compatible peers, the guest requests a UDP probe after the native capability handshake. The host returns its per-peer ephemeral port and 128-bit token on the established stream. Both endpoints check the token and TCP peer IP and pin the UDP port. The request and echo are each 24 bytes; each sender emits at most one request per second. The local counters `udpProbes` and `udpReplies` cover probes at least three seconds old within the last 32 seconds. `udpProbeLossPercent` is the fraction of those round trips without a timely reply and is null without mature samples. A firewall that drops all probes can produce 100% while TCP gameplay still works. These probes carry no world state.

Native guests opt into differential snapshots after the ordinary authenticated start. New or reconnected sockets receive a full world. Each connection can coalesce pending updates to the newest full state. When the writer sends its next update, it refers only to the last complete state chosen by that writer. Repeated spans are copied from the baseline, changed spans carry literal bytes, and length and CRC checks guard reconstruction. The original full-frame protocol remains available to the managed Unity package and previous native builds. TCP head-of-line delay still applies on a congested link.

On Android, iOS and macOS the metrics sample also asks the kernel for each connected TCP socket's cumulative retransmission counter. `tcpRetransmissions` sums available counters, and `tcpObservedSockets` counts successful reads. A count of zero on an observed socket means the kernel reported zero retries. The sum is null when no socket could be measured. Counters describe live connections and can drop when a player disconnects. The percentage divides retransmitted segments by the total outgoing segments, weighted by traffic. It is unavailable with a zero denominator or on older kernels missing the transmit count. Spurious TCP retransmissions also count. [Darwin TCP counters](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/netinet/tcp_usrreq.c) · [Linux TCP counters](https://github.com/torvalds/linux/blob/master/net/ipv4/tcp.c)

The game interpolates remote transforms between timestamped snapshots at the display callback cadence. Local input remains in the original Unity controller. Death, hidden-state changes, teleports and respawns clear the remote interpolation buffer. The host corrects scene entry and checkpoint placement. Gameplay uses the authority pose directly. This follows Mirror's separation of snapshot arrival and presentation. LiteNetLib's UDP protocol reports packet retransmission/loss from lower-level delivery information that our TCP stream cannot provide. [Mirror snapshot sampling](https://github.com/MirrorNetworking/Mirror/blob/ff17fbdad17dd9229a9fb1e1ffd7ee58ce33e1f8/Assets/Mirror/Core/SnapshotInterpolation/SnapshotInterpolation.cs) · [LiteNetLib transport statistics](https://github.com/RevenantX/LiteNetLib/blob/f5a2ed752597b45e16e4afc575a98d331dfbbe2f/LiteNetLib/NetStatistics.cs)

Run the native compatibility and regression checks in this directory with `go test -race ./...`. To benchmark differential frames from two locally captured JSON payloads, set `CASE_BASE_WORLD` and `CASE_NEXT_WORLD` to their paths and run `go test -run '^$' -bench WorldDelta -benchmem`. The result measures the machine running the benchmark.
