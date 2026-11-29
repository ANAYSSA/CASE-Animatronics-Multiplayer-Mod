# The supplied Android packages

The supplied CASE build 104 and Granny build 93 both contain IL2CPP ARM64 and ARMv7 libraries. Neither metadata image table lists Photon PUN. The supplied EscapeHauntedHouseOnline build 155 (GMM reference) adds a separate asset pack and names PhotonUnityNetworking, PhotonRealtime, Photon Voice and related assemblies.

Its gameplay assembly defines room callbacks on `launcher` and `PhotonRoomsManager`. Both `NavMeshAgentSynchronizer` and `DroppedItemNetworkSync` implement `OnPhotonSerializeView`. This is direct evidence that navigation and item components expose network serialization. It does not establish how every enemy chooses a target, or who owns each enemy at runtime. For the meanings of observed PUN callbacks see [Photon's component synchronization documentation](https://doc.photonengine.com/pun/current/gameplay/synchronization-and-state).

CASE co-op uses the mobile host to own decisions and existing scene objects; joining adds a detective avatar, not a second set of enemies. It uses local sockets and has no dependency on the reference game's networking SDK, remote service or assets.

The reproducible comparison lists archive hashes, architectures, network assemblies and named game class callbacks. Run with Python 3.11+:

```sh
python3 tools/compare_packages.py /path/to/case.xapk /path/to/granny.xapk /path/to/gmm.xapk
```

[Recorded output](package-comparison.json)
