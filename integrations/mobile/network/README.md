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

Successful calls return `{"ok":true,"state":{...}}`. The state contains host, connecting, connected, started, locked, localId, status, room, port, players, addresses and rooms. Each player has id, name and online. An error returns ok=false and error. Events have kind changed, command or world. Command events contain player and data. World events contain data. A changed event tells the UI to read the latest state. Session events coalesce repeated state and snapshot updates.

## Build and test

Use a Go toolchain with CGO, a full Xcode installation and Android NDK r27c or compatible. These commands run from this directory. Set CASE_NATIVE_OUT to an output directory and ANDROID_NDK_HOME to the NDK root. Select a full Xcode developer directory for xcrun. The reference build used Go 1.27.1, Android API 24 and an iOS 13 deployment target.

```sh
python3 build.py --out "$CASE_NATIVE_OUT" host ios-arm64 android-arm64 android-arm
python3 tests/link.py --out "$CASE_NATIVE_OUT" --ndk "$ANDROID_NDK_HOME"
dotnet run --project tests/Interop.csproj -- "$CASE_NATIVE_OUT/host/libcasecoop_net.dylib"
```

The mobile checks compile and final-link ordinary C consumers into three mobile executables and verify Android ELF page alignment. The macOS test runs both hosting directions against the actual C# session over UDP and TCP. Device execution, OS permissions and the game scene are separate integration checks.
