# Architecture

Last verified against `HEAD` `17d226ce` on 2026-10-13.

Automatia is an application-level testing and runtime extension around the
base Barony game and editor:

```text
Barony gameplay/editor
        +
Playable-Z, persistence, S.A.M., multiplayer, VR, Automatia
        +
CTest, deterministic replay, capsules, evidence, and runner orchestration
```

The implementation is intentionally not a process-memory snapshot system and
does not expose a remote debug-control service.

## Runtime ownership

### Bounded detached candidate maps

`AutomatiaDetachedWorld::CandidateMap` is a bounded offline construction owner for an independent `map_t`, geometry, entity and inventory lists, UID registry, and local allocator cursors. A scoped Entity registration context directs the production Entity constructor to candidate-owned state. It does not register a `WorldState::MapInstance`, swap global pointers, or promise full capsule reconstruction. Candidate destruction explicitly avoids the global deferred-deletion queue.

Do not treat this candidate owner as an activation transaction. `WorldState::loadDetachedMap()` currently operates on shared registries and process-global map/context, while `WorldState::activate()` has mutations and potentially allocating work after the map swap without a complete rollback journal. Full restore capability remains 0 until isolated staging and a verified commit/rollback boundary cover Player, all lists, map/floor geometry, allocators, RNG, and canonical state. Detailed audit: `docs/AUTOMATIA_DETACHED_WORLD_CONSTRUCTION.md`.

- **Gameplay and persistence** own players, entities, maps, world state,
  character saves, parties, quests, and normal input/render/audio behavior.
- **Playable-Z** separates authored structural map layers from playable floor
  identity. Floor-aware geometry, collision, navigation, entities, stairs,
  lighting, serialization, and editor data use the mapping instead of treating
  a structural layer as a player slot.
- **Multiplayer** keeps the server authoritative. The dedicated automation
  server has no local player character; remote clients occupy slots 1..14.
  Listen-server slot-0 plus fourteen remote active characters is a separate
  acceptance topology.
- **S.A.M.** provides catalogs, namespaced/stable item identity, runtime
  lookup, custom-item retention, monster inventory templates, and mod metadata.
- **VR** is an optional Windows OpenXR path. OpenXR supplies runtime poses;
  application code maps HMD/controllers into eye, hand, weapon, HUD, and audio
  behavior. SteamVR is a runtime/provider use case, not a separate replay
  format.
- **ZED/editor** edits authored layers, stairs, entities, properties, and
  serialized map data. Spatial/pointer interaction still needs manual
  verification.

## Automatia data flow

```text
logical input / pose / network event
              |
              v
       application runtime
              |
       checkpoint + replay tail
              |
              v
   evidence snapshot and hashes
              |
              v
 runner result + suite aggregation + Bug Capsule
```

Replay and capsule formats are versioned JSON application documents. Evidence
contains result metadata, timeline events, logs, assertions, optional
screenshots, snapshots, category hashes, and first-known divergence details.
The runner launches native processes only for explicitly requested tests,
drains their output, terminates them on all result paths, validates child
artifacts, and aggregates required/optional/expected-failure states.

## Safety boundaries

Normal launches do not start evidence, replay, capsule, VR-recording, UI
control, or network-test channels. UI control is opt-in and local stdin/local
only. External networking requires an explicit allow flag and does not change
firewall, router, or credential state. Steam automation has no login, password,
auth-ticket persistence, or account-switching path.

## Verification boundaries

The current automated proof is strongest for deterministic source,
serialization, headless local multiplayer, and synthetic VR. It is not proof
of a display-dependent game loop, headset tracking, a real Steam second party,
an external second machine, WAN/NAT behavior, or a 15-active-player
listen-server.

See [STATUS.md](STATUS.md), [TESTING.md](TESTING.md), and
[AUTOMATIA_FORMAT_COMPATIBILITY.md](AUTOMATIA_FORMAT_COMPATIBILITY.md) for the
evidence and format details.
