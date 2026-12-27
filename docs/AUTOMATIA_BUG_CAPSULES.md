# Automatia Bug Capsules

## Full runtime-state schema v8 and tile-index stack-safety correction, 2026-11-13

Player runtime schema v8 serializes and validates quick-turn rotation, start tick, active state, configured direction, and speed, layered over earlier `Player::shootmode` and normal/magic hotbar selected slots, active mode, and toggle latch. Invalid rotation/tick/activity/direction/speed and stale versions 2-7 reject. Candidate projection verifies exact restoration. Linked coverage executes a production Player movement sub-update and actual `actFlame` behavior through the production scheduler, but not whole-game simulation equivalence.

The `TileEntityListHandler` 256x256 compatibility grid is now heap-backed. A compile-time size guard and stack-local real-handler insertion/cleanup regression pass; invalid coordinates reject before node/index mutation. This removes the oversized inline stack allocation consistent with the recorded stack-overflow hazard, but does not reproduce historical crash evidence or establish the follow-on access violation's cause. Focused native CTests passed 4/4; Player/Stat test passed 10 repeats; all 35 enabled safe Release CTests passed (one disabled; legacy deletion target excluded due to link failure); offline evaluator 24/24. Release executable SHA-256 `52f374ff022cb8fc1fc906877bdcb32426b96a4d596366705e6441ad62d453d7`; Steamworks/15-player ON, EOS/PlayFab OFF. Game and editor targets build. The legacy deletion lifecycle target still fails linking with 244 unresolved externals and was not run. Read-only Automatia status reports capability 0 and both game control and test execution disabled/unauthorized. No game launched. Phase 3E FAIL, Phase 3F/S6 NOT TESTED.

## Runtime graph v9 authored/procedural room metadata restoration, 2026-11-13

The internal engine-object graph is now schema 9, separate from outer capsule/checkpoint schemas; bounded map geometry is schema 3. In addition to previously restored environment and geometry fields, capture/reconstruction now covers authored room groups encoded with `serializeAuthoredRoomGroups()` and procedural-room enabled/category/weight/levelset/custom-category metadata. Validation bounds the serialized bytes, decodes groups against map dimensions and layer count, and validates procedural fields/string capacity. The production-linked CandidateMap test round-trips non-default metadata and rejects a malformed but byte-bounded group version before candidate mutation. At that graph-v9 checkpoint the Release executable hash was `19f51ff0dbc909926c53824aa4ebdffb2de7fc3936a84f648269449009da41a6`; the superseding current schema-v3 build hash is recorded in the progress checkpoint. The full safe Release CTest for the current schema-v3 build passed 35 enabled tests (one disabled and the known 242-symbol legacy target excluded), linked restoration test 10 consecutive passes, evaluator 24/24, MCP execution 21/21. Steamworks and 15-player support ON, EOS/PlayFab OFF. No game launch.

The geometry scope still omits broader map runtime context. This extension does not establish full Player/Stat/world/RNG/timer restoration, startup publication/initialization, or `actPlayer()`/`gameLogic()` equivalence. Native capability 0; replay remains fail-closed; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Previous runtime graph v8 map environmental-state restoration, 2026-11-13

The internal engine-object graph was schema 8 and bounded map geometry schema 2. Capture/reconstruction covered ambience settings, ambient-light enable/RGB, and sorted `liquidSfxPlayedTiles`, with strict coordinate validation and candidate-local staging. Release executable at that checkpoint: `03006cc911c8a416d487a680556032008fa67a90e9e48d590c13c07d8657a187`. Full safe Release CTest 35 enabled pass, one disabled, legacy 242-symbol target excluded; evaluator 24/24; MCP execution 21/21. No game launch.

## Previous runtime graph v7 behavior and Entity expiry, 2026-11-13

The internal bounded graph schema is now v7, separate from outer capsule/checkpoint schemas. It adds a closed mapping for production `actFlame` behavior so a candidate Entity does not silently lose that function identity. The linked test captures/restores the real function pointer, runs actual behavior and expiry on source/candidate Entities through production scheduling, then verifies list/tile cleanup, owner-map UID removal, and candidate validation. It found and fixed a stale detached UID registry: `list_RemoveNode()` now resolves the correct detached owner through the scoped registration context. Ten repeated Release runs passed. Unknown behavior remains rejected. This does not cover all Entity callbacks or complete Player/world restoration, startup activation, or authoritative replay. Capability remains 0 and Phase 3E remains FAIL. Focused Release CTest 4/4 and evaluator 24/24 pass. The separate deletion-lifecycle target fails to link with 242 unresolved externals.

## Runtime graph v6 world-UI ordering, 2026-11-13

The internal bounded engine-object graph is now v6 (separate from outer capsule/checkpoint schema). In addition to runtime identity, age, Entity registration order, and creature-list ownership, each Entity records `world_ui_registered` and a unique contiguous `world_ui_order`. This preserves the exact engine traversal order for both worldUI and Entity passes. Source capture verifies actual map/list/node ownership. Candidate reconstruction restores UI nodes with non-owning destructors and CandidateMap validates backreferences. Invalid/missing/duplicate UI metadata rejects. Linked production regression passes 1/1; focused native CTests 5/5. Scheduler comparison suppresses behavior callbacks, so it is not full Player/gameLogic equivalence. Capability 0; replay gate fail-closed; Phase 3E FAIL.

## Previous runtime graph v5 ownership/order correction, 2026-11-13
The bounded engine graph embedded in full-state checkpoint work now uses graph schema v5, separate from the outer checkpoint schema. It preserves each Entity's explicit membership in its owning map's creature list and its exact entity-list registration order. Capture validates creature node list/element ownership; reconstruction uses the candidate-owned creature list; candidate validation verifies reciprocal ownership and rejects unregistered/duplicate creature nodes. `registration_order` must be a unique contiguous value and restoration honors it even if the serialized JSON records are shuffled. Runtime UID remains the entity identity. This closes a bounded object-graph omission and possible traversal-order/RNG sequencing discrepancy, but does not establish that historical +2.25 Z or tick-583 RNG differences are caused by it. Linked production CTest `automatia_player_stat_binding` passed 1/1. Full startup restore remains unsupported, native capability 0, Phase 3E FAIL.

## Latest bounded two-authored-floor CandidateMap evidence, 2026-11-13

The production test path combines bounded geometry (default floor plus two authored Playable-Z floors, IDs 1 and 2), registered production Entities assigned across those floors, and real candidate Player/Stat/Item reconstruction. Entity RNG stream ownership is validated for both persistent-ID and runtime-UID identities, with exact restored state and next 64-byte continuation. Canonical PLAYER, ENTITIES, INVENTORY, and PLAYABLE_Z hashes match for this bounded fixture; invalid runtime floor association, duplicate serialized floor IDs, Player identity, RNG owner/state, and incomplete Stat payload are rejected. `CandidateMap::validate()` now independently requires every registered Entity floor to exist in its map. No canonical fields were removed or normalized. This does not establish complete capsule restoration, all-floor lifecycle support, global RNG publication, startup initialization, or first-update equivalence. Checkpoint v2 remains non-deterministic-restore-capable; native capability 0 and MCP replay gate fail-closed. Focused native CTest 5/5, evaluator 24/24, MCP bridge 31 pass/1 environment skip, execution 21/21, game-control 89/89, targeted MCP gates 3/3. Release executable SHA-256 `9bcabde8904fa94e23ce457fc66bc53fc285d078634c2fb0c1918bd1ac44d497`; no game launch. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Candidate-owned RNG identity restoration checkpoint, 2026-11-12

Candidate full-state reconstruction restores five core named streams and Entity-owned RNG records identified by `entity:persistent:<id>` or `entity:runtime:<uid>`. Identity mapping requires unique registered candidate ownership; runtime UID range, persistent-ID uniqueness, duplicate stream ownership and exact state representation are validated. Restored Entity RNG objects follow normal Entity destruction ownership. The unchanged canonical RNG hash is recomputed over core plus Entity streams. Linked tests verify exact state and next 64 output bytes, and fail closed for unknown stream and missing Entity owner. This is isolated candidate state only, not process-global publication or simulation continuation. Other RNG owner types and required world/startup state remain unsupported, so schema v2 is not deterministic-replay capable and native capability stays 0.

Verification: focused native CTest 5/5; evaluator 24/24; targeted MCP capability-gate tests 3/3; Windows Release build passed. Executable SHA-256 `b5c64c5e5c9133ccd26438bd048c56841a90cc5ff858a1194c61d6f3cfcac2b6`. No game launch. Historical tick-583 RNG consumption divergence and five +2.25 Z differences remain unresolved. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding production capture-path status, 2026-11-12

The real `automatiaBuildEvidenceSnapshot()` source path now calls the shared production Player/Stat projection capture helper. Full-state schema-v2 construction receives the supported mutable Stat fields and Player last position alongside the canonical projection; exact Player slot and `Entity::getStats()` binding are validated. Invalid binding leaves the payload incomplete, which `makeFullRuntimeState()` rejects. This closes the previous mismatch between candidate fixture capture and production source snapshot capture. It does not mean all Player runtime state is covered: action/input state, other mutable Stat-owned collections, full map/floor state, RNG restoration, startup publication, and post-update equivalence are outstanding. Focused native Release CTest passed 4/4. Executable SHA-256: `97ece7facda22ddd06d4391285440590e1d05134221edd1346e09dbb58103b72`. Capability remains 0 and deterministic replay remains blocked. No launch; Phase 3E FAIL.

## Player/Stat verification follow-up, 2026-11-12

The candidate path includes real detached `Player` and `Stat` construction code, but production runtime behavior is not verified because the isolated lifecycle test fails to link `player.cpp` with 241 unresolved game/UI/global externals. `Entity::getStats()` still relies on global `stats[slot]`, and staging does not publish that array. Do not treat the projected PLAYER hash comparison as proof of full Player/Stat restoration. Checkpoint v2 remains `runtime_restore_supported:false`, native capability 0, and deterministic replay fail-closed. Latest Release hash: `6309df910f585d8a08964daa04e8d322c4c88a7c16ed1f99c8d8e1e54f034337`. No launch occurred.

## Superseding real Player/Stat candidate staging status, 2026-11-12

The v2 candidate restore path now stages real detached `Player` and candidate-owned `Stat` objects alongside the existing map/entity/item graph, restores supported canonical projection fields, transfers inventory nodes into `Stat::inventory`, and checks supported equipment/hotbar Item references and canonical Player/Inventory hashes. The Player-to-Entity reference is non-owning; `CandidateMap` retains the Entity. Global `players[]`/`stats[]` are intentionally untouched during staging.

This is partial staging, not a complete capsule Player capture/restore implementation. `Entity::getStats()` depends on global `stats[slot]`; complete Player/Stat fields and the startup publication/first-update validation are absent. The production Player lifecycle regression currently cannot link because `player.cpp` references 241 unresolved game/UI/global symbols in the isolated test target. Therefore v2 remains `runtime_restore_supported:false`, native capability 0, and the MCP replay gate fail-closed. No game launch occurred. Release executable hash: `a4f44b993c098da278e6f821db7217aa69ec1f5451dd12b93105c7e6e6b853d1`.

## Superseding bounded Player-state candidate support: 2026-11-12

The existing checkpoint-v2 `runtime_state` Player projection can now be parsed and validated by `CandidateMap::restoreRuntimeGraph()` alongside the bounded map geometry and registered Entity/Item graph. Candidate-local validation checks Player Entity UID, map/floor/transform consistency, inventory/equipment/hotbar references, allocator bounds, and canonical PLAYER/INVENTORY hashes. The integrated offline fixture compares PLAYER, INVENTORY, ENTITIES, and PLAYABLE_Z hashes. This reuses the existing versioned runtime-state schema; it does not add or silently upgrade a capsule schema.

This remains candidate-owned canonical projection state, not construction/restoration of a production `Player` or `Stat`, not global Player binding, and not first-update/live restore evidence. The positive fixture supplies a controlled PlayerState through the production serializer/parser. Runtime-only Player/Stat/Item ownership and full world/floor/RNG state remain incomplete, so checkpoint v2 retains `runtime_restore_supported:false`, native capability 0, and fail-closed deterministic replay. See the superseding checkpoint in `docs/AUTOMATIA_PHASE3E_NATIVE_ENGINE_RECONSTRUCTION_20261109.md`.

## Superseding detached construction boundary: 2026-11-09

`AutomatiaDetachedWorld::CandidateMap` now supplies bounded, independently owned `map_t` construction for offline engine infrastructure tests. It does not load a Bug Capsule payload, register a WorldState instance, restore complete map/player/item/floor/RNG state, or activate the candidate. The real Entity/Item construction test demonstrates construction/discard isolation only. It does not change checkpoint v2 compatibility, `runtime_restore_supported:false`, or native capability 0. Capsule replay remains fail-closed. See `docs/AUTOMATIA_DETACHED_WORLD_CONSTRUCTION.md` for exact scope and commit blocker.

## Superseding v2 graph preflight: 2026-11-09

Production capsule preparation now validates the nested `engine_object_graph` schema through `AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload()` before persistent-world staging. Validation checks declared scope/version/completeness, exact runtime UIDs, bounds, map identity, parent-child reciprocity, inventory references and allocator consistency without mutating live engine objects. This is only a preflight boundary. The graph schema remains `registered_entities_and_one_inventory_v1`, not a complete Bug Capsule state format. A valid bounded graph is still rejected by the v2 production restore path because Player/Stat/equipment/hotbar, all maps/owner lists, complete canonical state and RNG restoration/atomic activation are unsupported. `runtime_restore_supported:false`; native capability 0.

## Superseding implementation status: 2026-11-09

A bounded production engine-object graph helper is now implemented in `src/automatia_runtime_graph.{hpp,cpp}`. Capture traverses actual registered `map_t::entities`, validates list/UID registry ownership, and serializes selected real Entity fields, parent/child links, one real inventory list, item UIDs/payload, map/Playable-Z floor identifiers, and allocator cursors. Schema `barony-automatia-engine-object-graph` v1 declares its narrow scope (`registered_entities_and_one_inventory_v1`), explicit entity/item/text bounds, and fail-closed completeness and identity validation.

The matching reconstruction helper creates real Entity and Item objects only in an empty isolated map/inventory context with no live Player bindings. It prevalidates scope, map, exact runtime UIDs, ranges, references and allocator bounds, then restores selected state/age, UID registry links, child relationships, one inventory and allocator cursors. Rollback removes non-owning relationships, detaches Entity nodes to avoid deferred-deletion tombstones, frees owned Items, clears the isolated registry and restores allocators. Checked UID rekeying validates actual list/registry ownership and rejects collisions. Constructor registry-insertion exceptions unlink their non-owning list registrations before rethrowing.

A production-linked Release regression constructs real registered Entities, a parent/two-child graph and a real Item, captures and reconstructs through these helpers, validates identity/list/relationship/item/allocator state, verifies age 579 becomes 580 after one production age increment, rejects corrupt identities before mutation, and compares production canonical ENTITIES, INVENTORY and PLAYABLE_Z category hashes for this fixture. This is meaningful bounded graph round-trip coverage, not full capsule or world restoration: Player/Stat/equipment/hotbar rebinding, all entity classes/resources/owner lists, detached multi-map worlds, every canonical field, RNG stream restoration/consumption, and complete authored Playable-Z state remain unsupported. Do not generalize the fixture hash result to full engine state.

Checkpoint v2 still states `runtime_restore_supported:false`; MCP native deterministic-restore capability remains 0 and the production bridge blocks deterministic replay. Legacy diagnostic/no-playback capsules remain separate. The canonical hash contract and strict detached-map/deletion guards are unchanged. The age mismatch mechanism is known, but this helper is not integrated into full capsule restoration. The five +2.25 Z offsets and tick-583 RNG consumer remain unresolved. The latest native build/hash and offline verification are recorded in `docs/AUTOMATIA_PHASE3E_NATIVE_ENGINE_RECONSTRUCTION_20261109.md`. Any rebuilt binary needs a new independent source/reference pair; old evidence is not repinned. No game launch or permission change occurred. Phase 3E FAIL; Phase 3F and S6 NOT TESTED.

## Checkpoint v2 capture envelope: partial implementation, native restore unsupported

### Offline gate regression closeout (2026-11-08)

The bridge and test fixture update passed game-control tests 87/87, evaluator
tests 24/24, MCP bridge 31 passed/1 skipped (Windows symlink privilege), and
execution lifecycle tests 21/21. Focused native Release tests passed 4/4 in the
preceding verification; no native code or executable was rebuilt for this
closeout. Synthetic v2 fixtures in orchestration tests do not constitute a
native full-state round trip. Production native capability remains version 0,
so v2 normal replay remains blocked. `git diff --check` passed.

Capsule inspection now separates structural eligibility from actual restore
capability: `static_replay_candidate` describes a well-formed capsule/action
stream, while `native_deterministic_restore_supported`,
`deterministic_replay_ready`, and `replay_ready` require a supported full-state
checkpoint. Legacy v1 may remain usable for diagnostic restore, but is no
longer reported as deterministic replay-ready.

The current checkpoint v1 is a persistent-world/player/RNG restore format. It is
not a complete runtime entity snapshot and is diagnostic-restore-only for
deterministic acceptance. The production MCP prelaunch gate now rejects v1
capsules for NORMAL replay. Diagnostic restore remains available under its
explicit no-playback mode. A checkpoint v2 must not be emitted or accepted for
replay until native capture, restoration, validation, and production-linked
round-trip tests are implemented. The bridge currently declares native full-
state restore support version 0, so even a structurally plausible v2 is blocked
before process creation.

### Identity decision and version envelope

The proposed schema selects **exact runtime UID preservation**, not hash
normalization or silent cross-world translation. Canonical entity/item hashes
include runtime IDs and their relationships. Restoring other IDs and merely
reporting a translation would change the existing canonical state contract.
This strategy is a design decision, not an implemented capability. It is only
safe if restoration can construct the complete graph, atomically assign every
source UID in the correct map/global scope, and prove there are no collisions.
If any record cannot be reconstructed or validated, restore must fail before
playback. Never match by list order, sprite, coordinates, or non-unique
`persistent_id` alone.

The checkpoint envelope is `checkpoint_version: 2` with a `runtime_state`
object:

```json
{
  "format": "barony-automatia-full-runtime-state",
  "schema_version": 1,
  "complete": true,
  "capture_boundary": {"tick": 0, "phase": "checkpoint_boundary"},
  "identity_strategy": "exact_runtime_uid_preservation",
  "map_instance": "<canonical map-instance identity>",
  "allocators": {
    "global_entity_uid_next": 0,
    "global_item_uid_next": 0,
    "map_instances": [{"map_instance": "<identity>", "entity_uid_next": 0}]
  },
  "entities": [],
  "inventories": [],
  "player_bindings": [],
  "rng_streams": {},
  "dynamic_world": {},
  "completeness": {"entity_count": 0, "item_count": 0,
                    "truncated": false, "omitted": 0}
}
```

The shape above is a contract proposal, not an example checkpoint that can
currently be replayed. A v2 producer must populate and validate at least:

- **Entity graph:** exact scoped runtime UID, persistent ID as data (not assumed
  unique), map-instance identity, source map/type/sprite, age/ticks, position,
  orientation, velocity and other canonical transform fields; Playable-Z floor,
  authored layer and spatial revision; parent and child identity references;
  every canonical skill/flag/text-digest input; and explicit logical owner-list,
  registration and creature/tile/UI membership. Raw pointers, node addresses,
  renderer resources and behavior function pointers are not serialized. They
  must be reconstructed from validated type/map data, registered into actual
  production lists, and checked before references are linked.
- **Multipart/generated entities:** serialize each separately owned entity and
  every canonical child relationship. Record whether an entity is authored,
  generated, temporary or linked; reject duplicate IDs and unresolved required
  relationships. Temporary unlinked objects are not promoted into the saved
  world graph.
- **Inventory:** exact runtime item UID, owner player/entity identity, complete
  canonical item payload, list membership/order where the engine contract uses
  it, and equipment/hotbar references by validated item UID. Validate ownership
  and UID uniqueness globally. The current save format regenerates item UIDs and
  uses list indices for some bindings, so v2 restoration requires a deliberate
  change to this behavior, not an assumption that the existing save path
  preserves IDs.
- **Allocators:** global entity/item next-ID values plus per-map-instance entity
  allocator values. Validate the cursor is beyond every restored allocation in
  its scope and that no live registration collides. Do not reset or advance a
  cursor until the whole graph has passed preflight.
- **Player/world/RNG:** player slot and entity UID binding, character/stat/effect
  state, map/floor associations, dynamic world state used by canonical hashes,
  logical tick/timing, map seeds, and every named RNG stream's seed, buffer,
  indices and consumed-byte position. Derived map geometry may be regenerated
  only from the hash-pinned fixture and must be compared before simulation.
- **Completeness/provenance:** schema version, exact tick/phase, counts,
  truncation/overflow status, fixture/map identities, executable identity and
  component hashes. Any omitted required state or unsupported schema makes the
  capsule diagnostic-only or unusable for deterministic replay.

### Required restore ordering and present implementation boundary

The intended atomic order is: validate capsule and fixture identities; load the
map's non-entity geometry; construct/recreate every serialized entity; assign
exact UIDs and validate per-scope allocators; register each entity in its real
owner lists; resolve parent/child, player and inventory references in a second
pass; restore world/player/timing/RNG state; verify complete canonical state at
the pre-simulation boundary; then perform the first simulation update and verify
the exact expected age increment and canonical sample. Any failure rolls back
staged state and does not start playback. The strict pending-deletion guard
remains mandatory and is not bypassed by this proposal.

No native v2 serializer/restorer currently implements this contract. Entity
ages, exact source-to-restored identity, map Z transformation stage, and the
tick-583 RNG consumer therefore remain unresolved at code level. The frozen
source/replay executable SHA-256 `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`
was not rebuilt. A future native implementation changes executable identity;
the existing source/reference pair must not be assumed compatible and a new
independent source recording will be required unless cross-build compatibility
is separately proven.

Offline regression coverage for the bridge gate verifies legacy v1 rejection
before process creation and rejection of a schema-v2-shaped checkpoint while
the native capability remains unsupported. It does not prove entity graph
serialization or restoration. Phase 3E remains FAIL / STATE_DIVERGENCE; Phase
3F and S6 remain NOT TESTED.

Project baseline HEAD was `17d226ce` on 2026-10-13. This documentation was updated in the intentionally dirty working tree on 2026-11-08; source changes are not implied by the HEAD label.

Bug Capsules are application-level checkpoint/restore documents. They are not
raw RAM or process snapshots and do not promise restoration of OS, GPU, Steam,
thread, or external network state.

## Workflow

```text
reproduce once
  -> capture checkpoint and short replay tail
  -> capture Capsule
  -> rebuild or switch test binary
  -> load the old Capsule
  -> restore application state
  -> replay and compare evidence/hashes
```

## Captured state

Where the scenario uses it, the v1 manifest/checkpoint/replay bundle covers:

- player and character state;
- world/map/persistent entity state and identity fixups;
- named RNG streams and gameplay timing;
- Playable-Z floor/layer data;
- logical replay tail;
- optional VR pose replay;
- optional typed multiplayer/network replay and participant/session data.

Manifest version, replay version, checkpoint metadata, and child data must
agree. JSON input is bounded at 128 MiB; missing, malformed, oversized, or
future versions reject.

## Current verification

Single-system capsule format tests, multiplayer capsule tests, late-join
capsule tests, evidence hashing, and local replay paths pass. Cross-build
graphical dungeon capture, physical VR capture, Steam capture, and external
network capture remain live/manual acceptance work.

## Limitations

Capsules restore application state only. Wall-clock scheduling, external packet
arrival, Steam identity/session state, OpenXR runtime state, GPU resources, and
unserialized operating-system state are outside the contract.

## Checkpoint v2 bounded core-geometry projection, 2026-11-09

The runtime graph's bounded geometry subprojection captures core map dimensions/layers, map identity strings, flags, tile values, map tile attributes, Playable-Z floor tile/attribute data, and floor exclusion bitmaps. It carries an explicit scope and completeness marker and explicitly lists omitted room/procedural metadata, ambience/ambient-light state, and runtime liquid-SFX state. Capture rejects unsupported dimensions, incomplete/invalid floor lookup relationships, duplicate/noncanonical data, and over-limit geometry. The production reconstruction helper restores this scoped geometry into an independently owned detached candidate only; it does not register or activate that candidate.

This projection is not a complete Bug Capsule world image and must not be treated as replay-ready. It does not supply the complete Player/Stat state, all entity/item ownership lists and runtime references, complete authored world/map state, RNG restoration, derived initialization, or a verified canonical post-update comparison. `runtime_restore_supported` and native deterministic restore capability therefore remain false/0; the MCP prelaunch gate remains fail-closed.

## Integrated bounded geometry and runtime graph round-trip, 2026-11-12

The production graph payload now combines its scoped core-map geometry with registered Entity/Item state, and `CandidateMap::restoreRuntimeGraph()` reconstructs the combined payload into one isolated candidate. The native regression validates UID/allocator state, age, parent/child and inventory references, ownership, geometry, and ENTITIES/INVENTORY/PLAYABLE_Z hash equality. This remains a bounded candidate fixture, not a complete world image or replay-ready capsule.

An optional `player_bindings` projection is captured from matching real global Player entries. Candidate restoration resolves the recorded Entity UID to the candidate's actual Entity and validates map identity. It is not full Player restoration: the test uses a controlled binding record and does not construct a production Player object; Player/Stat/equipment/hotbar state remains unsupported. The native capability is 0 and the MCP gate remains fail-closed.

## Player-state restoration fail-closed boundary, 2026-11-12

The candidate `CandidatePlayerBinding` projection has been removed. Structural graph validation may still validate a `player_bindings` record, but `CandidateMap::restoreRuntimeGraph()` rejects any nonempty binding array before candidate allocation or publication. This prevents a UID-to-Entity projection from being reported or consumed as actual Player restoration. A real Player restore must include the canonical `PlayerState`, associated `Stat`/inventory/equipment ownership, hotbar references, map/entity binding, and a safe ownership transfer from candidate map storage into the active world. Current `Player` destructor deletes `Player::entity`, so direct binding while the candidate owns that Entity is unsafe. Native deterministic capability remains 0 and v2 restore remains blocked.
