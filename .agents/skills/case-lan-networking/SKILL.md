---
name: case-lan-networking
description: Work on CASE phone-hosted discovery, room identity, reconnect behavior and mobile transport compatibility.
---

Use `integrations/mobile/network` for the shipped transport. The Android and iOS binaries share its Go C ABI. Bonjour/Android NSD advertise `_casecoop._tcp`. Direct IPv4 uses the advertised TCP port, normally 47772. Keep Unity object access on the game thread.

Record the host’s room identity, participant identity and station generation. Reconnecting to a previously used address can reach a new investigation. Exercise reconnect to the original room and a fresh room at the same address as separate tests. Inject delay or discontinuities in controlled tests. TCP delivers an ordered stream; application sequence gaps and probe timeouts need their own metric names.
