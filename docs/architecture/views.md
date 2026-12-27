# 4. One world, different views

The camera asks what is visible. The simulation asks what can collide. A monster asks how much shared light reaches a tile. Those answers need not match. A player can see a faint personal glow on a dark floor without making a distant guard see the same brightness.

```text
world -> visible geometry and actors -> camera lighting -> scene + HUD
      -> shared light sample ---------------------------> AI or script
      -> sound sources -> listener position ------------> speakers
```

A lightmap stores illumination samples. Independent FLOR grids can have separate buffers. Floors derived from one authored stack share a volume sampled at different structural heights. Compare the correct slice and slot before calling a difference leakage. Camera work, smoothing, extra views and evidence collection can all cost time. Time spent waiting to present a frame is not a pure GPU measurement. See [presentation](../knowledge/modules/presentation.md).

## Headset view

OpenXR connects the Windows build to a runtime. Head pose drives eye views. A grip describes where an object sits in a hand. Aim describes a direction. An offset adjusts the held model. A weapon can look correct yet fire along an unexpected route. Compare its start, flight and impact with desktop play. Verify status effects, wheel selection, persistent slots and torch overlay separately. Physical tracking loss and sound recovery require a real device. [VR references](../knowledge/modules/vr.md).

## Who gets to decide?

```text
private clients -> requests -> authoritative host -> accepted updates -> clients
                               |
                               +-- listen: also plays in slot 0
                               +-- dedicated test: no local character
```

Steam lobby entry helps people find and join a session. It does not by itself prove that the correct actor, items and floor arrived. Late joiners need current state, then subsequent changes. Compare roster, actor ownership and spatial revision after reconnecting. A disconnected slot with an existing map actor is not an active player.

The configured limit is 15. Local dedicated tests previously exercised 14 remote clients. Getting a playing host plus 14 simultaneous people is a different observation. Local deterministic UDP does not reproduce real Steam timing, external LAN or a routed Internet connection. See [network](../knowledge/modules/network.md).

Next: [memory](memory.md) · [contents](README.md)
