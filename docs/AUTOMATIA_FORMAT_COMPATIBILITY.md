# Automatia format compatibility

Last verified against `HEAD` `17d226ce` on 2026-10-13.

All formats below are application-level documents. Parsers reject malformed
required fields and future versions unless a listed compatibility path exists.

| Format | Version | Limits and behavior |
| --- | ---: | --- |
| Logical replay | 1-2 (current 2) | Ring default 1,500 frames (30 seconds at 50 ticks); disk maximum 36,000 frames (10 hours at 60 fps); 512 actions/frame; action names 128 bytes. Version 1 retains its original semantic action-only fields and round-trips as v1. Version 2 adds per-frame `Input::disabled` and per-action analog/binary/consumed/held-tick snapshots. Future versions reject. |
| Bug Capsule | 1 | JSON file limit 128 MiB; references supported logical replay v1 or v2; checkpoint/manifest/replay version agreement required; future capsule or replay versions reject. |
| Evidence result/hash | result 1, hash 1 | Result metadata, timelines, snapshots, assertions, screenshots, and category/root hashes. Exact hashes canonicalize ordering and normalize signed zero/NaN representation; diagnostic floats round finite values to four decimals. |
| UI state/control | state 1, control 1 | Semantic telemetry and local allowlisted commands; no network control service. Unsupported/malformed commands are rejected. |
| VR pose replay | 1 | Up to 1,000,000 samples and 128 MiB file size; HMD and optional grip/aim poses; malformed arrays, values, or future versions reject. |
| Network replay | 1 | Up to 1,000,000 events and inputs, 256 participants, 128 MiB file, 64 MiB metadata; typed wire messages and future versions reject. |
| Multiplayer session/result | descriptor 1, result 1 | Runner metadata, role/transport/topology, progress, artifact paths, and explicit statuses. Required child evidence and timeline consistency are enforced. |
| Steam session/result | descriptor 1, result 1 | Capability/lifecycle metadata only; no credentials or auth-ticket persistence. Unavailable Steam is requirement-gated. |
| Save schema | 1..4, current 4 | Current tests cover migration/compatibility and custom/unknown item retention. Future schema versions reject; all historical game saves/maps are not guaranteed. |

## Canonical hashing

Hashes cover the documented categories `PLAYER`, `WORLD`, `ENTITIES`,
`INVENTORY`, `PLAYABLE_Z`, `RNG`, `MAP`, and `GAMEPLAY_TIMERS`. Collections are
sorted by total keys that include every hashed field needed to break duplicate
identity ties. Pointer addresses, allocator order, unordered-container order,
OS/graphics/Steam handles, thread IDs, and wall-clock values are excluded.

## Compatibility rules

- Older supported versions are migrated only where the parser/writer and tests
  explicitly implement it; do not infer compatibility from JSON shape alone.
- Optional VR/network sections may be absent when the capsule or evidence does
  not use those subsystems.
- A versioned artifact that is truncated, too large, missing its manifest, or
  inconsistent with its child data must fail validation rather than becoming a
  partial pass.
- Format versions are not bumped for the current canonical-ordering fix; it
  preserves the v1 semantic contract while making duplicate-key ordering
  deterministic.

