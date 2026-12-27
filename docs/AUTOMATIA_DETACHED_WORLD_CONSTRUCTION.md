# Detached Map Construction Isolation Checkpoint

## Verified transaction boundary map, 2026-11-13 23:58 UTC

This section supersedes historical statements below about current test availability and bounded Player binding. **PARTIAL:** native whole-world restoration is not implemented. This is a source-to-implementation map, not authoritative replay acceptance.

| Captured contract | Current reconstruction owner/path | Remaining production acceptance boundary |
|---|---|---|
| Full-state metadata: format/schema, capture scope, exact UID strategy, map instance, tick, map, level, seed, hash version | `validateFullRuntimeState()` validates the versioned canonical projection. `automatiaPrepareBugCapsuleRestore()` validates v2 and the registered graph, then rejects whole-world restore. | No complete startup transaction consumes and publishes this metadata with the world. `complete: true` describes the captured contract, not all engine memory or gameplay state. |
| Player slot/entity identity, position/rotation/velocity, floor/layer | `CandidateMap::restoreRuntimeGraph()` resolves the exact candidate Entity and checks projected transforms and floor ownership, constructs a detached production Player and binds its candidate-owned Stat. | One candidate-owned Player is not complete global player-slot restoration or MapInstance publication. Preserve fifteen-player support without claiming all slots restored. |
| HP/MP, primary attributes, mutable Stat identity/vitals/random values/flags/level bonuses/proficiencies/effect accretion/attributes/defense, effects and timers | Candidate copies the explicit `mutable_stat` projection and fixed-size effect arrays into a real detached Stat. | This is the serialized projection, not proof of complete `Player`/`Stat` gameplay state. Inventory ownership, UI/controller/global bindings and all simulation dependencies need publication and lifecycle evidence. |
| Player last position, shoot/control flags, quick-turn state/settings, normal/magic/alternate hotbars and selection/toggle state | Candidate restores production Player fields and validates hotbar UID ownership against candidate inventory/equipment. | Real movement sub-update equivalence is covered, not complete `actPlayer()` or `gameLogic()` equivalence. |
| Entity state/ages, identity, relationships and list ordering | Registered graph v6 reconstructs supported objects and explicit Entity/creature/world-UI ownership. Candidate validates exact registry/list identity and floor ownership. | Narrow supported graph is not arbitrary entity-behavior restoration, every runtime relationship, or multi-map reconstruction. |
| Inventory Item identities and equipment slot references | Registered graph restores inventory. Candidate separately constructs projected equipment Items and binds Stat equipment pointers. | The core canonical equipment projection alone does not attest to all Item metadata; however, the versioned Player runtime projection captures, hashes, serializes, restores, and compares `Item::ownerUid` through `InventoryState`. No owner-UID defaulting gap remains on this bounded candidate path. Full roster publication and independent Phase 3E acceptance remain outstanding. |
| Geometry, authored floor data, exclusions, ambience/light metadata, room definitions | `CoreMapGeometry` and graph reconstruction own bounded geometry/floor data in CandidateMap. | A detached map is not a registered `WorldState::MapInstance`. Navigation, lighting, audio, visibility, chunks and other world dependencies are not all staged for publication. |
| Entity/Item allocator next values | Candidate-local registration context and cursors preserve restored identities without advancing globals. | No complete collision-checked world/global allocator publication transaction. |
| Five core RNG streams and Entity streams | Candidate-owned `BaronyRNG` instances restore serialized state and compare canonical RNG hashes. | No complete global stream publication, all-owner RNG lifecycle, or independent replay advancement proof. |
| `map_features`, `playable_z_features`, `gameplay_timers`, world timing | Full-state schema captures these canonical arrays, while graph/geometry restores only its explicit bounded fields. | Do not treat canonical arrays as executable restore instructions. Map each semantic field to a production owner, restore simulation time/ages consistently, and prove recapture plus production advancement. |
| Canonical category hashes | Candidate tests compare supported categories, and offline evaluator tests validate evaluator behavior. | Independent source recording, captured input replay and authoritative Phase 3E acceptance are still absent. |

### Rejected activation reprepare must revoke prior publication readiness

**VERIFIED:** `PreparedWorldActivationPlan::prepareDetachedCandidate()` used to validate a replacement before clearing its prior prepared tile index. A valid prepare followed by an incomplete candidate returned failure but left `tileIndexReady()` true and could publish the old candidate's nodes. A new production-linked regression reproduced four assertion failures, including actual stale publication into an empty destination. Preparation now releases prior staged ownership before candidate validation can exit.

The updated regression also covers an already-prepared candidate changed to reference an unowned floor, checks readiness and tile nodes are cleared, preserves the active Entity's original tile node, and verifies valid preparation can recover. Release production build succeeded. The configured safe CTests passed 36 enabled tests with one explicitly disabled interactive test. The final expanded Player/Stat test was rebuilt and passed five consecutive runs. Offline Phase 3E evaluator tests passed 24/24. No game or replay was launched, and no MCP execution gate was changed.

Production executable SHA-256 after this increment: `900e75475075cd1d39f9e86ee7e691f88677c88064d1229648791a1943038e06`. This build does not inherit acceptance from historical binaries. `completeForWorldPublication()` remains false, native capability remains zero, Phase 3E remains FAILED/not accepted, and Phase 3F/S6 remain NOT TESTED.


## Current bounded Player/Stat schema-v8 restoration, 2026-11-13

Production Player candidate restoration now round-trips quick-turn rotation, start tick, active state, and the Player quick-turn direction/speed settings in full-state schema 8. The production Player/Stat fixture runs actual `PlayerMovement_t::handlePlayerMovement(false)` for source and detached candidate, comparing velocity, but is not `actPlayer()`/`gameLogic()` equivalence and still uses global fixture map context. The oversized `TileEntityListHandler` fixture is heap-owned with a compile-time size guard. Focused native CTests passed 4/4, the Player/Stat CTest passed one run plus five repeats, and the updated fixture directly rejects NaN, infinity, maximum-real, and negative coordinates without tile-index mutation. All 35 enabled safe Release CTests passed (one disabled; legacy deletion target excluded for 242 unresolved symbols), and the offline evaluator passed 24/24. One initial attempt failed because the test retained malformed coordinates in the candidate map; resetting fixture coordinates fixed it. This is safe malformed-input coverage, not reproduction/root-cause resolution of historical crashes. Current Release `barony.exe` SHA-256: `dcb3f72643b8e7895c34319fa9a3ca0023f5f78cf981023ff832985c0fac3b53`. CMakeCache verifies Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON, EOS OFF, and PlayFab OFF. No game launch. These bounded fields do not establish complete Player/Stat/world restoration or simulation equivalence. Native capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Historical tile-index crash evidence remains preserved and unresolved; the size guard does not reproduce or root-cause it. All-target Release build separately fails linking the editor target; the game and focused native targets built successfully.

## Previous integrated two-authored-floor CandidateMap test, 2026-11-13

The linked production regression combines bounded map geometry with the default floor and two authored floors (IDs 1 and 2), two registered production Entities assigned across authored floors, candidate Player/Stat/Item state, and per-Entity RNG identity by persistent ID and runtime UID. Production graph/full-state capture and `CandidateMap::restoreRuntimeGraph()` are exercised together. The reconstructed candidate matches PLAYER, ENTITIES, INVENTORY, and PLAYABLE_Z canonical hashes; both authored floor tile arrays/attributes and Entity associations are verified; exact Entity RNG state and next output bytes match. Production `CandidateMap::validate()` checks that every registered Entity's floor belongs to that candidate map. Invalid runtime floor ownership and duplicate serialized floor IDs reject without active-world mutation. Focused Release CTest 5/5, evaluator 24/24, MCP bridge 31 pass/1 Windows symlink-privilege skip, execution 21/21, game-control 89/89, targeted MCP capability checks 3/3. This remains bounded candidate construction only, not arbitrary multi-floor restoration, map publication, or live simulation. Current Release executable SHA-256 `9bcabde8904fa94e23ce457fc66bc53fc285d078634c2fb0c1918bd1ac44d497`. Capability remains 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. No launch.

## Candidate-owned RNG identity extension, 2026-11-12

The existing `CandidateMap::restoreRuntimeGraph()` now restores the five core RNG streams and Entity-owned `BaronyRNG` streams through persistent-ID or runtime-UID identity mapping. Mapping checks the candidate Entity list/registry, persistent uniqueness, runtime UID bounds and duplicate ownership. Entity lifetime owns the restored stream. Canonical RNG comparison includes the candidate Entity streams as well as core streams. The linked regression verifies exact state and next output and rejects unknown or missing-owner streams with active globals unchanged. No process-global stream swap, activation, or simulation update is performed. Other RNG owner classes, full startup restoration, and capability remain unsupported/0.


## Process-isolated Phase 3E startup boundary, 2026-11-09

The Windows MCP route launches a fresh owned process into a unique per-session CWD/evidence directory and manages it through a kill-on-close Job Object. Capsule native restore finishes before gameplay-loop/UI_READY; native failure now disables automation input and playback, stops the loop after evidence finalization, and reports `FAILED`, which the MCP supervisor handles as startup failure and terminates. This can contain failed startup restoration without rolling back into a previously running world, but ordinary `WorldState::activate()` remains non-transactional. Session CWD isolation is established for this MCP path; arbitrary external writes are not universally ruled out.

This does not implement full world restoration. Native capability remains 0, v2 stays fail-closed, and Phase 3E remains FAIL. Focused Release CTest 4/4; Python evaluator 24/24, bridge 31 passed/1 skipped, execution 21/21, game-control 89/89. Release executable SHA-256 `573acc6c8c67ed70dc6b32117b5da76f3043b5a84429e0134cf41728f5f3d457`. No game launch or MCP authorization change. See `docs/AUTOMATIA_PROCESS_ISOLATED_RESTORE.md` for lifecycle and caveats.

## Latest activation-preparation verification, 2026-11-09

`WorldState::activate()` now prepares and ownership-validates destination Player bindings before publication, stages the current-instance binding map, and applies the validated destination pointers after the map exchange. Focused Release CTest passed 3/3. Executable SHA-256: `1c17cf7c902756ea9f07ec982be2e5eced9a391e274f3668005042586bee82b1`. This is not a complete commit: post-publication lightmap/ambient, audio, visibility/chunk and path-map operations remain fallible. Native capability remains 0; no launch.

## Superseding bounded activation preparation: 2026-11-09

The normal `WorldState::activate()` path now prepares the destination tile index in isolation using the actual `TileEntityListHandler`, and stages both instances' map references, dimensions, playable-floor ID vectors, and vertical-navigation graph data before changing active-world storage. After publication, runtime reference vectors/graph are swapped into their owners; tile-index buckets transfer after the old index is cleared. Registry identity strings and optional shop-mask allocation also remain pre-staged. The strict pending-deletion guard is unchanged.

This moves a subset of fallible work ahead of map publication. It does not activate `CandidateMap`, make `loadDetachedMap()` isolated, or make `WorldState::activate()` atomic. Player rebind, lightmap/ambient preparation and initialization, audio ambience, visibility buffers, GL chunks, and global path maps remain post-publication. Full rollback/no-fail commit is still BLOCKED. Focused CTest 3/3; Python evaluator 24/24, MCP 31 passed/1 privilege skip, MCP execution 21/21, game-control 88/88. Current Release hash `adc3b390fa6fbc67fafed378f881cd62028705f39c0edf11c28eda576aca6ac4`. No launch; capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding activation publication preflight: 2026-11-09

`WorldState::activate()` now uses `PreparedMapActivationPublication`. Before the first map publication mutation, it verifies that the existing `loadedMaps` entries correspond to the current and destination identities and prepares replacement strings. After the map-state swap and pointer updates, it updates both existing registry values and `activeKey` with `std::string::swap`; activation no longer erases and reinserts those keys. The optional destination shop-area allocation is also staged before map publication. A native regression exercises the production helper's prepare/commit and rejection paths. A restore-lifecycle source-order regression verifies the helper is wired before the map swap and that the strict pending-deletion guard remains.

This removes registry node allocation from the publication portion only. It does not establish whole-activation atomicity: `refreshRuntimeReferences()` may allocate vectors/graph data; lightmap sizing and initialization, ambience synchronization, visibility/chunk rebuilding, tile-index insertion, path-map generation, and player bindings remain after publication. There is no complete rollback journal. The independent CandidateMap is still not converted into or registered as a `MapInstance`, and no actual activation fixture was run. Do not claim candidate activation or a no-fail WorldState transaction.

Verification: Windows Release `barony`, restore-lifecycle and entity-deletion-lifecycle targets built; focused CTest passed 3/3; capability-gate tests 4/4; evaluator 24/24; `git diff --check` passed. Executable SHA-256 `f6199a8393c053ac08c86aae5a5f37fa6fd4b9afa2fc69f8d387c9b50ea4212d`. No game process launch or permission enablement. Capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

Date: 2026-11-09

## Scope and result

A production-owned `AutomatiaDetachedWorld::CandidateMap` now creates and owns a bounded `map_t` candidate without temporarily swapping global map pointers or registering the candidate in `WorldState`. This is construction and discard infrastructure only. It is not a `WorldState::MapInstance`, does not implement full Bug Capsule reconstruction, and has no activation/commit API. Native deterministic restore capability remains `0`; MCP normal replay remains fail-closed. Phase 3E remains FAIL. Phase 3F and S6 remain NOT TESTED.

The candidate currently owns:

- A `map_t` value, bounded zero-initialized geometry (width and height up to 128, `MAPLAYERS` tiles per map), and the default playable-floor table.
- Separate entity, creature, world-UI, and inventory lists.
- The candidate map's entity UID registry.
- Candidate-local next-entity and next-item UID cursors.
- Real `Entity` and `Item` objects constructed through the production Entity constructor / engine types.
- Entity parent-child relationship list nodes when explicitly attached by the caller.

This bounded API does not load authored map geometry, initialize all map metadata, construct a `WorldState::MapInstance`, register Player ownership, restore complete equipment/hotbar state, support multiple Playable-Z floors, restore RNG, or establish canonical full-world equivalence. The Item factory is a candidate-local `Item{}` allocation and inventory-node owner, not the ordinary gameplay `newItem()` path or a complete inventory restore path.

## Engine mutation and ownership inventory

| Path | Mutations and owners | Isolation/rollback status |
|---|---|---|
| `CandidateMap::initializeGeometry()` | Allocates candidate-owned tile storage and writes only candidate `map_t` width, height, layer count, and tile pointer. | Isolated and destructible. Bounded allocation failure leaves the candidate geometry uninitialized. |
| `CandidateMap::createEntity()` / `Entity::Entity()` | A thread-local, RAII-scoped registration context directs the actual Entity constructor to candidate entity/creature lists, candidate `map_t::entities_map`, and a candidate-local UID cursor. The normal path still uses MapInstance or global `entity_uids`. Candidate scope is matched to the exact entity-list pointer and restored on scope exit. | Candidate ownership is explicit. Constructor UID/registry failures unlink partially inserted non-owning list nodes before propagating. Candidate discard detaches entity tombstone markers before destruction, clears candidate registry, and destroys only candidate lists/objects. |
| Candidate Item construction | Allocates a real `Item` object, assigns the candidate-local item UID, inserts it into the candidate inventory list, and sets its owner node. It does not call the global gameplay item factory or advance global `itemuids`. | Candidate-local allocation and destruction. This is not yet the complete gameplay inventory/equipment/hotbar reconstruction contract. |
| `list_RemoveNode()` / `Entity::~Entity()` | `list_RemoveNode()` has special effects when the list equals global `map.entities`, including the global map registry and player/follower cleanup. `Entity::~Entity()` checks global `players`, may clear matching Player pointers, and queues deferred deletion when an Entity still has a list node. | Candidate entity lists are distinct from global `map.entities`; candidate teardown nulls each candidate entity's `mynode` before list destruction, preventing global deferred-deletion tombstones. Candidate entities are not Player-bound. The strict deletion behavior for ordinary attached entities is unchanged. |
| `WorldState::loadDetachedMap()` | Allocates map/list storage, inserts or updates shared `instances`, `loadedMaps`, and `ownedMapStorage`; captures global active context and player entity pointers; clears the active tile index; swaps global map and visual state; changes active key, Player entity binding, dungeon/map globals, path-map globals, counters, UID cursors, and load flags; calls `physfsLoadMapFile()` against the process-wide workspace. It later tries to reactivate the source instance. | Not an isolated constructor. Failure can occur after shared/global mutation. The source-reactivation attempt is not a complete rollback journal. It must not be used as a detached staging primitive. |
| `WorldState::activate()` | Enforces the pending-deletion guard, ensures visual state, captures current context and Player pointers, clears the global tile index, swaps visual and map state, mutates `loadedMaps`, MapInstance storage pointers and `activeKey`, rebinds Players, applies global simulation context, and updates lightmap, ambience, visibility, chunks, tile index, and path maps. | Some failure-prone work occurs before the swap, but allocations and runtime side effects also occur after the swap. There is no complete rollback journal or proven no-throw commit boundary. It remains unchanged and the strict pending-deletion guard is preserved. |
| RNG | Candidate construction preserves the active global streams. CandidateMap full-state restoration restores five core named streams and per-Entity streams keyed by validated persistent/runtime identity, then verifies canonical RNG hash. | Candidate-owned only. No global RNG publication, process startup restore, or simulation continuation. Other RNG owners and complete world RNG lifecycle remain unsupported. |

`destroyOwnedMapStorage()` is not a generic rollback primitive. Its established teardown retires owned entities and drains the process-wide deferred-deletion list, so using it to roll back arbitrary failed activation could alter unrelated pending state.

## Regression coverage

`testDetachedCandidateConstructionIsolation()` in `tests/automatia_entity_deletion_lifecycle_tests.cpp` uses an active global map fixture with real bounded geometry and one registered Entity. It constructs a separate candidate with its own geometry, two registered real Entities, a parent-child link, and one real Item. It validates private map/list/registry ownership and local allocator movement. It compares active map pointer and geometry, entity list/registration, entity/item allocator cursors, Player binding pointers, global deferred-deletion queue, and production RNG state before and after candidate construction and destruction.

The same test injects failures at geometry allocation, Entity list insertion, Entity UID allocation, Entity registry insertion, Item allocation, and Item list insertion. It verifies errors are reported, no partial Entity or Item registration remains, the candidate remains safely destructible, and live-world invariants still match after candidate destruction. The test does not claim fault injection for every system allocator call or an activation rollback guarantee.

Release result: `automatia_entity_deletion_lifecycle` CTest passed 1/1 after the isolation and failure tests were added. Existing focused object-graph tests remain separate and do not become full-world restoration evidence.

## Commit boundary decision

No safe activation commit is established. Strategy A is not proven because `WorldState::activate()` executes map/global mutations and potentially allocating runtime work after the storage swap. Strategy B is unavailable because no journal reverses every MapInstance registry, Player binding, global context, rendering/path-map, and entity-list side effect; ordinary storage teardown can also drain the global deletion queue. Strategy C, a lifecycle split that prepares all fallible resources before a narrow ownership transfer and defers post-commit work with explicit recoverable semantics, remains the next engine-level design/implementation milestone.

Until that exists, do not activate CandidateMap as a replay restore, register it into active WorldState, or describe the construction path as atomic.

## Compatibility and safety

- Existing checkpoint v2 graph/preflight remains separate and does not gain full native restore capability from this candidate API.
- `WorldState::loadDetachedMap()` pending-deletion refusal and Entity deletion semantics are unchanged.
- No changes were made to historical capsule/reference artifacts or results.
- No Barony process was launched and no MCP game-control/test-execution permission was enabled.
- Steamworks and 15-player support remain ON; EOS and PlayFab remain OFF.
- Any new executable hash is a new build identity and cannot inherit compatibility with historical or frozen references.

## Next milestone

Implement an engine-supported `WorldState` preparation boundary that can validate and stage a complete `MapInstance` plus all runtime dependencies without touching active globals. Then define a commit boundary with either a demonstrated non-throwing ownership transfer after all fallible preparation, or a complete tested rollback journal. Expand CandidateMap only with explicit ownership APIs for Player, item/equipment/hotbar references, authored/multiple playable floors, all required map metadata, allocator state, and RNG state. Keep capability at 0 until complete canonical restoration and lifecycle tests pass.

## Player ownership boundary, 2026-11-12

The detached candidate no longer keeps a `CandidatePlayerBinding` projection. `CandidateMap::restoreRuntimeGraph()` rejects any nonempty `player_bindings` array after schema validation and before constructing/publishing the candidate. Tests confirm rejection leaves global Player pointers, Player entity pointers, active map, and global allocators unchanged. This is intentional because exact UID resolution is not ownership transfer.

`Player::~Player()` deletes its `entity` after GUI cleanup. CandidateMap's entity list/registry and cleanup currently own candidate entities. Assigning that pointer before an explicit transfer could double-delete the Entity or leave a stale map registry/list entry. Player construction also depends on initialized global camera and GUI/controller systems, and the focused EDITOR lifecycle test target does not provide a linkable production Player lifecycle. The next milestone is an engine-supported candidate-to-active-world ownership transition for entities and inventory/Stat, then real Player construction/binding tests at that boundary. Until then no Player binding is restored and native capability remains 0.
