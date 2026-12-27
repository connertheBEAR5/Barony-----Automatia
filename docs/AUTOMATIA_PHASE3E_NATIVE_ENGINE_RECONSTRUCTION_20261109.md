## Current continuation: schema v8 Player state and heap-backed tile-index correction, 2026-11-13

Candidate reconstruction in full-state schema 8 restores Player quick-turn direction and speed in addition to the schema-v7 rotation/start-tick/active state and earlier shoot-mode/hotbar fields, with explicit bounds validation. The linked Player/Stat fixture executes actual `PlayerMovement_t::handlePlayerMovement(false)` on source and detached candidate and compares velocity; production scheduler coverage separately executes real `actFlame` behavior on matching source/candidate Entities. Both remain bounded, not `actPlayer()`/`gameLogic()` or whole-world equivalence.

`TileEntityListHandler` no longer embeds its 256x256 compatibility grid: storage is heap-backed, class size is compile-time constrained below 64 KiB, and a stack-local handler regression inserts and cleans up a real Entity. Invalid coordinate rejection also remains covered. Focused native CTests passed 4/4; Player/Stat test passed 10 repeated runs; all 35 enabled safe Release CTests passed after this refactor (one disabled; legacy deletion target excluded due to link failure); offline evaluator passed 24/24. Current Windows Release `barony.exe` SHA-256 `52f374ff022cb8fc1fc906877bdcb32426b96a4d596366705e6441ad62d453d7`. CMakeCache confirms Steamworks/15-player ON and EOS/PlayFab OFF. Game and editor targets build. Legacy deletion target still fails linking with 244 unresolved externals and was not run. Read-only Automatia status reports game control/test execution disabled and unauthorized; no game process/session was launched.

The heap-backed correction removes the oversized stack object, consistent with the preserved `0xC00000FD` stack-exhaustion hazard, but the old crash was not reproduced; preserve both `0xC00000FD` and `0xC0000005` evidence and do not claim the latter cause is known. Native capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Full Player/Stat/Entity/Item/map/Playable-Z/world/UID/RNG/timer state, whole-world production simulation, and transactional startup initialization/publication remain incomplete. Replay stays blocked.

## Previous continuation: graph v9 authored/procedural room metadata restoration, 2026-11-13

Production engine graph schema 9 / map geometry schema 3 now captures authored room groups via the engine's canonical serializer and procedural-room metadata, restoring both into isolated CandidateMap. The linked real-object regression round-trips non-default values and rejects a malformed but byte-bounded room-group version before candidate mutation. The current Windows Release `barony.exe` SHA-256 is `19f51ff0dbc909926c53824aa4ebdffb2de7fc3936a84f648269449009da41a6`. Full safe Release CTest: 35 enabled pass, one disabled, legacy deletion target excluded due to 242 unresolved link symbols. The linked candidate regression passed 10 consecutive runs. Phase 3E offline evaluator 24/24; MCP execution lifecycle 21/21; `git diff --check` exit 0 with existing line-ending notices. Steamworks/15-player ON, EOS/PlayFab OFF; no game launch.

This remains bounded map restoration. Broader map runtime context and full Player/Stat/world/RNG/timer state, startup publication/initialization, and real `actPlayer()`/`gameLogic()` equivalence remain blockers. Runtime capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Historical tile-index crashes remain preserved, with the follow-on AV cause unresolved.

## Previous continuation: graph v8 map environmental-state restoration, 2026-11-13

Production engine graph schema 8 restored bounded `map_t` ambience properties, ambient-light fields, and sorted/validated liquid-SFX coordinate state. Map geometry schema was 2. Candidate reconstruction staged set allocation before candidate-local publication. The actual Windows Release game build at that checkpoint had SHA-256 `03006cc911c8a416d487a680556032008fa67a90e9e48d590c13c07d8657a187`. Full safe CTest: 35 enabled pass, one disabled, legacy deletion target excluded due to 242 unresolved link symbols. Evaluator 24/24, MCP execution 21/21. Steamworks/15-player ON, EOS/PlayFab OFF; no game launch.

## Previous continuation: graph v6 world-UI ordering and scheduler-boundary test, 2026-11-13

Production graph schema v6 now captures/restores world-UI membership and its exact contiguous list order in addition to registered entity/creature ownership and entity registration order. The linked real-object fixture checks candidate ownership, JSON permutation independence, missing/duplicate UI metadata rejection, and equality of the source and reconstructed canonical PLAYER/ENTITIES/INVENTORY/PLAYABLE_Z projections after each context passes through the same production scheduler routine in worldUI-then-entities order. Player behaviors were deliberately set null during this narrow pass to prevent `actPlayer()` from consulting unrelated process-global input/UI/world state; therefore this is a real scheduler-list/tick update test, not a real `actPlayer()` or full `gameLogic()` simulation proof. Focused Release CTest 5/5; evaluator 24/24; MCP full-state native capability-gate tests 2/2. Release executable SHA-256 `d75ce756a102f66a547c12cc4e089f31c8a78de222fb9ed81f190c6ee4d14a19`. Steamworks and 15-player ON; EOS/PlayFab OFF; `git diff --check` passed. No Barony launch and no MCP permission changes. Native deterministic restore capability stays 0 and prelaunch gate stays closed. Startup publication/normal initialization, full Player behavior state, global/world state, RNG publication, and historical Z/RNG attribution are outstanding. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Previous graph schema v5 continuation, 2026-11-13

The linked production graph round-trip now preserves registered Entity creature-list membership and exact entity-list traversal order. Capture rejects foreign/malformed creature list ownership; restore uses candidate-owned creature lists and validates reciprocal ownership. The explicit contiguous order is separate from identity (runtime UID) and is honored even when serialized records are permuted. `automatia_player_stat_binding` passes 1/1; focused Release CTests 5/5; Phase 3E evaluator 24/24; MCP native-capability gate tests 2/2. Release `barony.exe` SHA-256: `91b7f82550501a5ddf447bf2e784b478cb85b06d7349ca0f29de4cccb5e68bf0`. Required build flags verified: Steamworks/15-player ON, EOS/PlayFab OFF. No game launch. This does not exercise `gameLogic()` or startup publication. Native capability 0, Phase 3E FAIL, Phase 3F/S6 NOT TESTED. Next implement the production scheduler test seam and continue full startup restoration.

## Superseding integrated two-authored-floor CandidateMap round trip, 2026-11-13

The production-linked `automatia_player_stat_binding` regression exercises integrated bounded geometry and object graph capture/reconstruction: a 4x4 map with default and two authored Playable-Z floors (IDs 1 and 2); two registered production Entities assigned across those floors (one persistent-identity, one runtime-UID identity); production Player/Stat/Item candidate state; exact Entity UIDs and ages; and both Entity-local RNG streams. It uses `captureRegisteredObjectGraph()`, `makeFullRuntimeState()`, and `CandidateMap::restoreRuntimeGraph()`. The fixture compares complete authored-floor tile arrays/attributes and associations, exact RNG state and next 64 bytes, plus matching canonical PLAYER, ENTITIES, INVENTORY, and PLAYABLE_Z hashes. Production `CandidateMap::validate()` now checks map-owned floor association for every registered Entity. Negative cases reject an invalid runtime floor association, duplicate serialized floor IDs, invalid Player UID, missing RNG owner, unsupported/malformed RNG, and incomplete Stat payload without changing source-world bindings/map/allocators. Focused Release CTest 5/5; evaluator 24/24; MCP bridge 31 pass/1 environment skip; execution 21/21; game-control 89/89; targeted MCP gates 3/3.

This is not arbitrary full-world support: no global publication/startup initialization or genuine first simulation update is verified; all RNG owner classes and complete Player/world/floor state remain open. Two explicit authored floors in a bounded fixture do not complete multi-floor lifecycle support. Historical +2.25 Z and tick-583 attribution remain unresolved. Release executable SHA-256 after the production validation change is `9bcabde8904fa94e23ce457fc66bc53fc285d078634c2fb0c1918bd1ac44d497`. Steamworks/15-player ON, EOS/PlayFab OFF. No game launch. Native capability 0; MCP replay remains fail-closed; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding candidate Entity RNG restoration, 2026-11-12

CandidateMap now restores Entity-local RNG state in the same validated CandidateMap object-graph path. It recognizes production names `entity:persistent:<id>` and `entity:runtime:<uid>`, verifies each resolves uniquely to a candidate-owned registered Entity, validates the RNG state and exact round trip, and transfers the stream to Entity-owned lifetime. The reconstructed canonical `RNG` hash includes these Entity streams. The linked regression uses a real registered Entity with a persistent ID, compares the restored state and next 64 bytes, and rejects unknown stream names and missing Entity identities while preserving active map/player bindings and allocators.

Focused native CTest passed 5/5; evaluator 24/24; targeted MCP capability tests 3/3. Windows Release `barony` rebuilt; SHA-256 `b5c64c5e5c9133ccd26438bd048c56841a90cc5ff858a1194c61d6f3cfcac2b6`. Steamworks and 15-player ON; EOS/PlayFab OFF; no game process launched. Process-global RNG publication, other RNG owner classes, full world/floor state, startup initialization and genuine first-update equivalence remain missing. Historical tick-583 RNG and +2.25 Z attribution remain unresolved. Native capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding production Player source-capture integration, 2026-11-12

`automatiaBuildEvidenceSnapshot()` now invokes `AutomatiaDetachedWorld::capturePlayerRuntimeProjection()` for the actual source Player/Stat pair after the existing diagnostic extraction. The shared helper records Player last position and the supported mutable Stat payload introduced in full-state schema 2, along with the canonical projection, after checking a valid player slot and that `Entity::getStats()` returns the exact supplied Stat. The same production snapshot is passed to `AutomatiaBugCapsule::makeFullRuntimeState()`. If the binding check fails, the runtime payload stays incomplete and full-state creation rejects rather than silently accepting a partial snapshot. Candidate reconstruction consumes the same schema fields. The integration compiled in the Windows Release `barony` target and linked Player regression target.

Focused native Release CTest: 4/4 passed (`automatia_bug_capsule`, `automatia_restore_lifecycle`, `automatia_evidence`, `automatia_player_stat_binding`). A first run exposed that the detached fixture resolves its source Stat through the established `Entity::getStats()` lookup rather than an explicit detached binding; validation was corrected to verify the actual returned pointer, and the final rerun passed 4/4. Python tests: evaluator 24/24; MCP bridge 31 passed/1 skipped for unavailable Windows symlink privilege; execution lifecycle 21/21; game-control 89/89. Total 166, 165 passed, 1 skipped, 0 failed. `git diff --check` passed with line-ending warnings only.

Release `barony.exe` SHA-256: `47cabee2395faf050fe600a1013bc197b14f1d6910a66306794d52142ffde43e`. Build flags: Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15-player support), EOS/PlayFab OFF. No Barony launch occurred. The legacy `automatia_entity_deletion_lifecycle` link issue was not exercised in this focused run; prior 241 unresolved symbols remain an outstanding distinct test-target limitation. No real `gameLogic()`/`actPlayer()` update was executed. Broad Player/Stat runtime fields, full world and multiple floor state, RNG restoration, startup publication and full post-update canonical equivalence remain unsupported. Native capability stays 0; MCP gate remains fail-closed; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding Player/Stat production-link result, 2026-11-12

An opt-in production-engine test harness now links real engine sources and passes `automatia_player_stat_binding`. It exercises actual production Entity/Player/Stat construction, production capture, `CandidateMap::restoreRuntimeGraph()`, and production Player projection hashing. Candidate Player is bound to its exact candidate Entity and Stat, map-file/instance identity is checked correctly, and candidate staging/destruction preserve active global Player/Stat bindings and source map/allocator observables. The bounded PLAYER projection hash matches. This is not complete Player runtime restoration and does not run a genuine `gameLogic()` update.

The earlier 241 unresolved symbols remain in the legacy lightweight `automatia_entity_deletion_lifecycle` link target, which was not produced and therefore did not run. Focused CTest: 5 pass, 1 not run, 1 disabled. Native restore capability remains 0. Full Player fields, startup publication/initialization, world/floor/RNG completeness, first-update equivalence, and historical Z/RNG divergence remain blockers. No launch. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Player/Stat reconstruction follow-up, 2026-11-12

CandidateMap source now constructs detached production `Player`/`Stat` objects and validates supported state projections, but the isolated target that compiles `player.cpp` cannot link because 241 engine/UI/global symbols are unresolved. The test attempt therefore provides a BLOCKED result, not a passing production Player round trip. Entity gameplay resolves Player stats through global `stats[playerIndex]`, which staging intentionally does not mutate. Full state capture, startup publication, normal initialization, and first post-simulation equivalence remain outstanding. A defensive missing-owner validation fix was added and compiled.

Verification: Release build passed, SHA-256 `6309df910f585d8a08964daa04e8d322c4c88a7c16ed1f99c8d8e1e54f034337`; focused independent CTests 3/3; evaluator 24/24; MCP capability/identity tests 8/8; execution lifecycle 21/21; diff check passed with only line-ending notices. Steamworks/15-player ON, EOS/PlayFab OFF. No Barony launch or MCP permission change. Native capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding activation-preparation verification, 2026-11-09 04:52 UTC

`WorldState::activate()` now also prevalidates destination Player-to-Entity bindings against destination entity/creature list ownership before map mutation, stages current-world player entity bindings in a prepared map, then publishes the validated `Player::entity` pointers after map publication. Runtime reference/floor/navigation data and tile index are also staged before publication. This is preparation only, not a complete transaction.

Focused Release CTest: 3/3 passed (`automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, `playable_z_characterization`). Release `barony` built successfully. SHA-256: `1c17cf7c902756ea9f07ec982be2e5eced9a391e274f3668005042586bee82b1`. Steamworks and 15-player support ON; EOS/PlayFab OFF. Both MCP config files match. No Barony process found. `git diff --check` passed (Git emitted only line-ending normalization warnings).

Activation still has fallible post-publication lightmap/ambient, audio, visibility/chunk, and path-map work. No complete rollback or genuinely non-failing commit has been established. Native deterministic restore capability remains 0; MCP remains fail-closed; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. No game launch or permission change.

# Phase 3E P0 Native Engine Reconstruction Update

Date: 2026-11-09

## Superseding bounded activation-preparation result

The production `WorldState::activate()` now stages destination tile-index buckets using the actual `TileEntityListHandler` before map mutation. It also precomputes both map instances' map-owned pointer/dimension references, playable-floor ID vectors, and `VerticalNavigationGraph` data against their respective map storage. Preparation catches allocation/build failures before the active-world transition; the post-map-swap publication of runtime vectors/graph uses swaps, and the prepared tile buckets transfer after the old active index is cleared. Existing map-registry identity and active-key swaps, optional shop-mask staging, and strict deferred-deletion guard remain.

Focused Windows Release CTests passed 3/3: `automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, and `playable_z_characterization`. The barony Release target compiled successfully. SHA-256: `adc3b390fa6fbc67fafed378f881cd62028705f39c0edf11c28eda576aca6ac4`. Build configuration verified: Steamworks ON, 15-player support ON, EOS/PlayFab OFF. Both MCP configs compare byte-identical; no Barony process exists. No launch or permission changes.

**This is not complete activation preparation, a successful atomic activation, or full restore.** Player binding, active lightmap sizing, ambient lightmap initialization, audio ambience state, visibility buffers, graphics chunks, and legacy global path-map generation remain after map publication. Path generation depends on global `map`, `TileEntityList`, zone/tile globals and GateGraph; graphics require renderer/GL state; audio touches an external backend. No no-throw commit or complete rollback has been proven. Native restore capability remains 0 and MCP remains fail-closed. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Verification: focused Release CTest 3/3. Python: evaluator 24/24; MCP bridge 31 passed/1 Windows symlink privilege skip; MCP execution lifecycle 21/21; game-control 88/88. `git diff --check` passed with only existing autocrlf notices. Executable SHA-256 `adc3b390fa6fbc67fafed378f881cd62028705f39c0edf11c28eda576aca6ac4`. Native capability 0; no launch or permission change.

## Superseding safe activation-boundary update

The real `WorldState::activate()` path now prepares the active/detached `loadedMaps` registry exchange before map publication. New `AutomatiaWorldStateStorage::PreparedMapActivationPublication` validates the two existing map-to-identity entries and allocates all replacement strings before mutation. Its commit swaps the already-existing mapped strings and `activeKey` without inserting or erasing registry entries. The optional shop-area allocation is staged before publication, then ownership transfers after the map swap. The strict pending-deletion guard was preserved.

The helper's native regression proves preparation has no registry/active-key effect until commit, that the committed identities exchange correctly, and that mismatched/stale identity input fails without mutation. A restore-lifecycle source-order regression checks this helper is used before the swap and confirms the deletion guard remains. This is real production-helper coverage, **not** an end-to-end `WorldState::activate()` or `CandidateMap` activation test.

**Activation is still not atomic.** After publication, `refreshRuntimeReferences()` rebuilds per-instance vectors and vertical navigation and can allocate; then active lightmap sizing/Playable-Z maps, ambient lightmap initialization, ambience synchronization, visibility reset, graphical chunk clear/rebuild, global tile-index insertion, path-map generation, and player rebinding execute without a complete rollback journal. `loadDetachedMap()` still registers into shared WorldState and invokes legacy map loading against process-wide context. A true prepare-then-commit path must stage these derived/render/path resources and define recoverable post-commit effects before candidate activation can be considered safe.

Release `barony`, restore-lifecycle, and entity-deletion-lifecycle targets built successfully. Focused CTest: 3/3 passed. Prelaunch capability gate: 4/4; authoritative evaluator: 24/24; `git diff --check`: pass. Executable SHA-256: `f6199a8393c053ac08c86aae5a5f37fa6fd4b9afa2fc69f8d387c9b50ea4212d`. Steamworks and 15-player support ON, EOS/PlayFab OFF. Native capability remains 0. No game launch or permission change. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding independent candidate construction result

Implemented bounded production `AutomatiaDetachedWorld::CandidateMap` construction and disposal. It owns a private `map_t`, bounded zeroed geometry, entity/creature/worldUI/inventory lists, entity UID registry, local entity/item UID cursors, and real Entity/Item instances. A scoped registration context routes the actual Entity constructor to the candidate owner without swapping globals. The test constructs two registered Entities with a parent-child link and an Item, validates them, destroys the candidate, and confirms the live map fixture, allocator cursors, Player bindings, deferred-deletion queue, and production RNG state remain unchanged.

Failure injection passed at geometry allocation, Entity list insertion, Entity UID allocation, Entity registry insertion, Item allocation, and Item list insertion. This is a construction-isolation milestone, not a complete detached `WorldState::MapInstance`, Player/world restore, activation, or canonical-equivalence test. Item creation is a candidate-local object/list insertion and does not restore gameplay equipment/hotbar references.

**Commit remains BLOCKED.** `loadDetachedMap()` mutates shared `WorldState` and process globals during map loading. `WorldState::activate()` swaps map/context storage before later potentially allocating visibility/chunk/path/lightmap work and has no complete rollback journal. No safe atomic/no-throw commit exists in this checkpoint. The strict pending-deletion guard remains unchanged. Native deterministic restore capability remains 0; MCP normal replay must stay blocked.

Verification: Release `barony` target succeeded; focused CTest 5/5; prelaunch native-capability regressions 4/4; authoritative Phase 3E evaluator 24/24. Executable SHA-256: `0fe99f80d196860548d04a19dc679710ffecf44721e93ea2f07b9f58637e9b87`. Steamworks/15-player ON; EOS/PlayFab OFF. No game process launch or permission change. Detailed dependency table: `docs/AUTOMATIA_DETACHED_WORLD_CONSTRUCTION.md`. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Detached-world transaction assessment: 2026-11-09

The requested detached-world staging and commit transaction is **not implemented**. No production checkpoint restore entry point exercised a candidate world, and no player/map binding, first-update equivalence, or transaction fault-injection test passed. The v2 graph validator remains production-integrated before mutation; the actual bounded graph reconstruction helper remains limited to an empty isolated Entity/Item context.

Reason for stopping short of an unsafe commit: `loadDetachedMap()` registers the candidate in shared `WorldState` and calls `loadMap()` using global engine state. `WorldState::activate()` begins swapping process-wide `map_t`, visual state and legacy simulation context before subsequent setup that can allocate or mutate path/render state, without a rollback journal. The current checkpoint payload also omits actual tile/map geometry, full creature/worldUI ownership, Player/Stat/equipment/hotbar state, complete Playable-Z state and RNG. There is therefore neither a complete staged candidate nor a proven commit/rollback boundary. `destroyOwnedMapStorage()` is not a safe generic rollback because it destroys owned entities and drains the global pending-deletion queue.

The next safe implementation prerequisite is an independently owned detached `map_t` builder covering geometry, every runtime list and registry, floor structures, player/item references, allocator state and required RNG, followed by full candidate validation and either a non-throwing swap or a tested rollback journal. Until then native capability remains 0 and v2 production preparation fails closed before world mutation. The pending-deletion guard is unchanged. No game launch or MCP permission change occurred.

## Superseding production integration update

The production `automatiaPrepareBugCapsuleRestore()` path now runs `AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload()` for v2 `runtime_state.engine_object_graph` after v2 envelope validation and before persistent-world snapshot staging or character/save initialization. The side-effect-free validator applies the same schema, completeness, map, UID uniqueness/range, allocator, entity relationship, item identity/reference, and bounded-record checks used by reconstruction. Malformed or unsupported graph evidence fails before those world mutations. A valid graph still stops with `version-2 engine graph is structurally valid but whole-world native reconstruction is unsupported`.

This integrates graph validation into the actual capsule-prepare lifecycle, not actual whole-world restoration. There is still no safe commit path from the narrow isolated graph into a loaded detached `MapInstance`: map loading has already created/registers authored entities, entity ownership spans multiple engine lists and possible Stat/resource graphs, the helper requires an empty map/inventory and refuses any live Player, and captured payload covers only one inventory. Destroying/replacing loaded map objects could leave UID conflicts, dangling relationships, untracked deferred-deletion markers, or partially changed WorldState. No native mutation/rollback transaction covering those invariants exists, so v2 remains rejected before staging.

Additional payload-validator regressions use the actual production object graph and reject incomplete payload, wrong inventory owner, unsupported schema, duplicate entity UID and allocator collision while verifying allocator globals remain unchanged. Source-order lifecycle regression verifies validation and unsupported return precede persistent world staging. Latest verification: Release build of `barony`, `automatia_restore_lifecycle_tests`, and `automatia_entity_deletion_lifecycle_tests` exit 0; focused Release CTest 5/5 passed; post-build lifecycle+graph subset 2/2 passed. Python: evaluator 24/24; MCP 31 passed/1 Windows symlink privilege skip; execution lifecycle 21/21; game-control 88/88. Build flags Steamworks/15-player ON, EOS/PlayFab OFF. Current executable SHA-256: `69c4493dd63c36f09cf7a8579141ac53ff6953abba7a74673c63227234d5425c`. The active process query found no Barony; both MCP configs byte-compare equal. No game launch or permission enablement occurred.

Z and RNG status is unchanged: static source review found no explicit +2.25 mutation in `swapLoadedMapState` or the visible `WorldState::activate` field swap; this does not identify the mutation elsewhere in loading/first simulation. The tick-583 4-byte local RNG advance remains consistent with, but does not prove, a 32-bit draw; no callsite is established. Bounded runtime stage tracing is not yet wired. Native capability remains 0; Phase 3E remains FAIL / STATE_DIVERGENCE; Phase 3F and S6 remain NOT TESTED.

## Outcome

A bounded production C++ Entity/Item graph capture and reconstruction helper now exists and passes a real-object offline round trip. The graph validator is integrated into production capsule-prepare; the reconstruction helper is not. It is intentionally not advertised as complete deterministic capsule restoration. Full-state capsule restore remains blocked, the native capability remains 0, and Phase 3E remains FAIL / STATE_DIVERGENCE. Phase 3F and S6 remain NOT TESTED.

No Barony process was launched. No game-control or test-execution permission was enabled. The Windows process query found no `barony.exe`. The two MCP configuration files remain byte-identical and point at the configured Release build and licensed data path. This work did not reload or claim a live MCP authorization-status response.

## Implemented production path

New files: `src/automatia_runtime_graph.hpp` and `src/automatia_runtime_graph.cpp`.

The graph format is `barony-automatia-engine-object-graph`, schema version 1, scope `registered_entities_and_one_inventory_v1`. Capture walks actual registered `map_t::entities` nodes and verifies that each Entity points back to its node and that the map UID registry points to the same node. It captures exact runtime Entity UIDs, persistent ID as data, sprite, map-instance identity, Playable-Z floor and authored layer, age/ticks, position, rotation, velocity, parent and child UID references, skills, floating skills, flags and bounded text. It captures one actual inventory list with exact Item UIDs and selected item payload/ownership/trading fields, plus entity and item allocator cursors. Limits are explicit: 4,096 entities, 16,384 items, 4,096 bytes of Entity text. Schema and completeness checks reject malformed, duplicated, unresolved, out-of-range, truncated-by-limit, map-mismatched and allocator-conflicting data.

Reconstruction is restricted to an empty isolated map/list plus one empty inventory. It refuses live Player pointers and does not mutate a populated WorldState. It first validates the entire payload, including reciprocal parent-child identity references and valid floor/layer assignments. It constructs actual Entity objects through the production constructor, rekeys each through a checked exact-UID helper that validates map-list and UID-registry ownership, restores selected captured state and age, rebuilds non-owning child links, creates actual Items in the isolated inventory, validates registration/count/floor invariants, then restores allocator cursors. On failure it removes child links, detaches Entity nodes before destruction to avoid deferred deletion markers, frees owned Items, clears the isolated registry and restores allocator values.

Entity construction now handles an exception during UID-registry insertion by removing its non-owning primary and creature-list nodes before rethrowing. Duplicate registration is rejected rather than leaving an unregistered object in a linked list. The checked UID rekey path inserts the destination mapping before removing the old mapping, so a collision or allocation failure does not erase the original identity.

The existing checkpoint v2 format now uses the graph helper's side-effect-free validator during production restore preparation, before world/character staging. The bounded graph reconstruction helper is not invoked by native capsule restoration. The checkpoint continues to report `runtime_restore_supported:false`; MCP native full-state capability remains 0. This integration does not change the normal replay gate, canonical hash contract, detached-map guard, or deletion cleanup policy.

## Production-linked regression

`tests/automatia_entity_deletion_lifecycle_tests.cpp` now creates three real registered Entities with a parent and two children, differing runtime UIDs and nonzero ages, actual transforms/skills/flags, and one real Item with a runtime UID and populated fields. It captures and reconstructs them through the production graph APIs in the production global-map registration context.

The test verifies:

- Exact Entity and Item UID preservation, map list registration and UID registry ownership.
- Parent/child links and reciprocal-reference validation.
- Captured transform, skill, flag, age, item payload and allocator state.
- Rejection before mutation for duplicate UID, missing child, inconsistent parent/child links and wrong map identity.
- Collision-safe rejection of a post-restore UID rekey attempt.
- Entity age 579 is restored as 579 and advances to 580 through the production age-increment method, with no constructor-global behavior change.
- Production canonical ENTITIES, INVENTORY and PLAYABLE_Z category hashes match between this bounded source graph and its reconstruction.

This verifies only the fixture's captured fields and those three categories. It does not prove complete canonical world equivalence, full Capsule restoration, or live startup success. The test does not inject allocator exhaustion, so the constructor exception cleanup path is code-reviewed and compiled but not fault-injection tested.

## Remaining unsupported state and unresolved findings

The bounded schema does not capture/reconstruct the complete runtime contract. Unsupported items include Player and Stat bindings, complete equipment/hotbar ownership and references, all Entity classes and all engine ownership lists, complete detached or multi-map WorldState lifecycle, every authoritative hash input, transient/resource ownership, complete authored Playable-Z geometry, and RNG stream state plus consumed-byte position. A single inventory is not equivalent to the complete player inventory/equipment graph. The helper is not integrated into native capsule restoration.

Static source inspection narrows, but does not resolve, the spatial/RNG findings. `WorldState::loadDetachedMap()` validates identities and pending deletion, then delegates entity construction/loading to `loadMap()`. `WorldState::activate()` swaps loaded `map_t` fields, applies the destination simulation context, rebinds registered players, rebuilds spatial indices and rendering/path state. The explicit `swapLoadedMapState()` swaps entity lists/registry and Playable-Z structures without directly changing Entity `z`. No single +2.25 assignment from this path can be attributed to the five captured entities: the exact entity identities/types and stage snapshots needed to isolate loadMap/deserialization, activation helpers and first `gameLogic()` are unavailable in the preserved diagnostic projection. A repository-wide search finds numerous unrelated 2.25 presentation, velocity, and monster-specific uses, which are not evidence of causality. Do not infer a shared cause from the numeric offset.

`BaronyRNG::getBytes()` increments `bytes_read` once per output byte. Therefore the observed source/replay difference of four bytes is consistent with one 32-bit draw, one `getF64()` implementation draw, or another combination totaling four bytes, but does not identify the callsite. RNG snapshots preserve seed/buffer/index and byte count, but existing source/replay evidence has no per-draw caller fingerprint. Determining the consumer requires bounded instrumentation around local RNG draws (or equivalent per-operation attribution) and a new authorized run of the matching independent recording/replay pair. No RNG consumer can be responsibly named from the present evidence.

The historical tick-579 age defect is reproduced and corrected only within this fixture round trip. It is not fixed in the full capsule path. The five map entities with a +2.25 Z offset have not been traced to a specific lifecycle stage. The local RNG divergence at tick 583, source bytes_read 48 versus replay 52, still has no identified consuming operation. No speculative coordinate offset, RNG adjustment, hash-field exclusion, or deletion cleanup was added.

Because the executable was rebuilt, its identity differs from the earlier source/reference binary. Historical capsule, source, reference, and verdict artifacts remain unchanged. Do not assert compatibility. After complete full-state capture/restoration work, freeze a new binary and create a separately authorized independent source recording and subsequent replay pair.

## Build and verification

Windows Release build command:

`cmake --build build-codex-master-steam-p3b --config Release --target barony automatia_entity_deletion_lifecycle_tests`

Result: exit 0. The build emitted existing third-party `strncpy` deprecation warnings and existing numeric-conversion warnings; no build errors.

Focused native Release CTest command:

`ctest --test-dir build-codex-master-steam-p3b -C Release -R "automatia_(bug_capsule|restore_lifecycle|entity_deletion_lifecycle|evidence)|playable_z_characterization" --output-on-failure`

Result: 5/5 passed, 0 failed, 0 skipped.

Relevant Python regression command:

`python -B tests/automatia_phase3e_acceptance_tests.py && python -B tests/automatia_mcp_tests.py && python -B tests/automatia_mcp_execution_tests.py && python -B tests/automatia_game_control_tests.py`

Result: exit 0. Suite totals: evaluator 24/24; MCP bridge 31 passed and 1 Windows symlink-privilege skip; MCP execution lifecycle 21/21; game-control 88/88. No full native CTest suite was run or claimed.

Configuration verified from the active CMake cache: `STEAMWORKS=ON`, `BARONY_SUPER_MULTIPLAYER=ON` (15 total player slots), `EOS=OFF`, `PLAYFAB=OFF`.

Current Release executable:

`build-codex-master-steam-p3b/Release/barony.exe`

SHA-256: `69c4493dd63c36f09cf7a8579141ac53ff6953abba7a74673c63227234d5425c`

The previous local native build identity is superseded by this binary. It is not approved for a game launch, and no launch is requested here. Both MCP configuration files compare byte-identical. `git diff --check` completed without whitespace errors; Git printed line-ending normalization warnings for existing mixed-line-ending files. The authoritative worktree remains intentionally dirty and was not reset, cleaned, stashed, checked out, committed or pushed.

## Readiness

**BLOCKED** for supervised source recording or deterministic replay. The bounded helper is a verified native milestone, not a full-state capsule capability. Complete the remaining canonical state and lifecycle coverage, integrate it into capsule restore, add end-to-end tests for full graph rollback/restore and RNG, investigate the Z and RNG differences, then freeze a new binary and prepare a new independent source/reference pair. No live authorization is active.
## Superseding process-isolated startup finding, 2026-11-09

The Windows MCP replay workflow starts a fresh owned Barony process in a unique session CWD/evidence root and uses a kill-on-close Job Object. Native capsule preparation/finish occurs before the gameplay loop and UI_READY. Fatal restore failure now disables automation input/playback, finalizes native failure evidence, stops the loop, and emits `FAILED`; the MCP reader does not signal readiness and terminates the process tree. This makes rollback into a prior active world unnecessary for failure containment in this disposable startup workflow, subject to the documented external-write caveat. It does not make ordinary `WorldState::activate()` atomic.

Full deterministic restoration is still absent. Capability remains 0 and the v2 path fails closed, so Phase 3E is BLOCKED/FAIL. Focused Release CTest: 4/4. Python: evaluator 24/24; MCP bridge 31 passed/1 skipped; execution lifecycle 21/21; game-control 89/89 (166 total, 165 passed, 1 skipped, 0 failed). Release executable SHA-256 `573acc6c8c67ed70dc6b32117b5da76f3043b5a84429e0134cf41728f5f3d457`. Steamworks/15-player ON, EOS/PlayFab OFF; no game launch or permission change. Full lifecycle and limitations: `docs/AUTOMATIA_PROCESS_ISOLATED_RESTORE.md`. Phase 3F/S6 NOT TESTED.
# Superseding bounded geometry milestone, 2026-11-09

## Implemented

The production runtime-graph capture path now records bounded core map geometry from an actual `map_t`: dimensions/layers, skybox and map identity fields, flags, tile values, map tile attributes, Playable-Z floor geometry and attributes, and per-floor exclusion bitmaps. Capture checks geometry limits, floor lookup/index consistency, unique IDs, and deterministic ordering. The serialized projection declares the exact supported scope, a scope-specific completeness marker, and explicit omitted fields (`room_groups`, procedural room metadata, ambience, ambient light, and liquid-SFX played-tile state). It is not a claim that the entire map/world is captured.

The production parser can reconstruct the geometry into an independently owned `AutomatiaDetachedWorld::CandidateMap`. Reconstruction validates dimensions and bounded lengths, map attributes, floor IDs/default-floor semantics, and exclusion data; allocation and parsing are completed before candidate publication. It does not touch active map globals, register a `WorldState::MapInstance`, bind a Player, or activate the candidate. The test fixture verifies real map capture, geometry/floor reconstruction, candidate-owned Entity/Item creation, malformed and truncated projection rejection, and allocation-failure isolation. It does not yet exercise a complete source graph plus geometry as one canonical whole-world round trip.

## Verification

- Windows Release build: `barony` and `automatia_entity_deletion_lifecycle_tests` completed successfully.
- Focused Release CTest: 4/4 passed (`automatia_bug_capsule`, `automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, `automatia_evidence`), 0 failed, 0 skipped.
- Python authoritative evaluator: 24/24 passed.
- MCP bridge: 31 passed, 1 skipped because Windows symlink privilege was unavailable.
- MCP execution lifecycle: 21/21 passed.
- Targeted native-capability/prelaunch regressions: 3/3 passed.
- Release executable SHA-256: `3d8867001aeedb3342203f2e6313095d5c9d4c10737d8e5b5edf40bd8b057e16`.
- Build settings: Steamworks ON; `BARONY_SUPER_MULTIPLAYER` ON (15 total player slots); EOS and PlayFab OFF.

## Limitations and next milestone

No Barony process was launched. Native deterministic restore capability remains 0; `runtime_restore_supported:false`; normal replay remains fail-closed. This does not implement complete startup-only native restoration, Player/Stat/equipment/hotbar state, all entity/item classes and ownership lists, complete multi-floor/authored map state, RNG state restoration, full runtime initialization, or first-post-update canonical equivalence. External writes outside the owned session root are not proven contained. Historical entity-age/identity findings are not promoted to full-world acceptance; the five-entity +2.25 Z origin and tick-583 RNG consumer remain unresolved. Historical source/reference artifacts and verdicts remain unchanged. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

Next implementation milestone: reconstruct the supported registered Entity/Item graph into the same detached candidate as core geometry, then add complete Player/map ownership and RNG state in independently verifiable increments. Do not activate or advertise full deterministic capability until the complete required graph, ordinary engine initialization, and canonical comparison at equivalent `post_simulation` boundaries are proven. Fresh source recording/replay approval will be required after a final executable is frozen; no live authorization is requested here.

## Superseding integrated checkpoint round-trip, 2026-11-12

### Implemented and exercised

The actual production runtime graph capture serializes the bounded core geometry projection and registered Entity/Item graph into one payload. `CandidateMap::restoreRuntimeGraph()` validates and reconstructs both components into one independently owned staged candidate. The focused Release CTest exercises that combined path, rather than invoking geometry and object-graph helpers as unrelated fixtures.

The regression verifies 4x4 geometry, floor data, entity list and UID-registry ownership, exact entity/item UIDs and allocator cursors, parent-child links, inventory owner/NPC references, entity age 579 before and 580 after one fixture update, and equality of ENTITIES, INVENTORY, and PLAYABLE_Z category hashes. Invalid Player-binding identity is rejected without accepting a partial candidate; candidate teardown is tested and source/active fixture observables remain unchanged.

### Player boundary

Capture now reads the real `players[]` entries whose map/Entity identity belongs to the captured map and records a bounded `player_bindings` projection: slot, exact entity UID, map file/instance/revision, control/connection/splitscreen flags, and last position. Candidate reconstruction resolves that UID to the actual reconstructed Entity, and the test checks that candidate-local Entity/list/map relationship. The positive fixture record is controlled test input. No actual production `Player` object is constructed, restored, or rebound by this candidate helper. Full Player/Stat/equipment/hotbar reconstruction is not implemented and remains a blocker.

### Verification and disposition

- Windows Release `barony` target build: succeeded, no game process launched.
- Focused Release CTest subset: 4/4 passed (`automatia_bug_capsule`, `automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, `automatia_evidence`), 0 failed, 0 skipped.
- Phase 3E authoritative evaluator: 24/24 passed.
- New-reference capability/prelaunch regressions: 8/8 passed; unsupported native restore remains blocked before process creation.
- `git diff --check`: passed; Git emitted existing LF/CRLF normalization notices only.
- Executable SHA-256: `b6373b56c9ebade8ae1ace48f35ede1f74b56054979260f4a630fac18ce4bf68`.
- Build configuration: Steamworks ON, 15-player support ON, EOS OFF, PlayFab OFF.

Native capability remains 0. This bounded round trip does not establish full checkpoint v2 restoration, ordinary activation safety, RNG restoration, all canonical fields, or equivalent live `post_simulation` state. The historical +2.25 Z cause and tick-583 RNG consumer remain unresolved. No Barony launch or permission change occurred. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. The next blocker is complete production Player/world/floor/RNG reconstruction and required derived startup initialization with canonical equivalence after the first update.

## Production Player-state restoration follow-up, 2026-11-12

No actual Player-state restoration was implemented. The earlier `CandidatePlayerBinding` only stored a candidate entity pointer and several booleans/coordinates; it was not a production `Player` instance and did not restore `Stat`, canonical Player fields, inventory/equipment, or hotbars. That projection and its positive-looking reconstruction test were removed. `CandidateMap::restoreRuntimeGraph()` now fails closed on nonempty `player_bindings` before any candidate reconstruction. The native regression verifies that candidate geometry stays empty and active map, allocator, `players[]`, and `Player::entity` observables remain unchanged.

The concrete ownership blocker is that `Player::entity` is lifecycle-owned: `Player::~Player()` calls GUI cleanup and deletes the entity. A detached candidate also owns its reconstructed entities via registered map lists/registry. Direct assignment without a tested transfer changes ownership and can produce double deletion or dangling map registry/list entries. `Player` construction additionally initializes GUI/HUD/inventory/movement/hotbar subobjects and binds a camera through global `cameras[playernum]`. The focused EDITOR lifecycle executable does not link a usable production Player constructor/destructor; prior direct linkage attempts require broad game/UI globals and leave unresolved dependencies. No fabricated Player references or direct live-global mutation were added. A real object-binding regression must follow, not precede, a production candidate-to-active-world/inventory ownership transfer and initialization context.

Verification on 2026-11-12: Release `barony` build exit 0; focused CTest `automatia_bug_capsule`, `automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, `automatia_evidence`: 4/4 passed; Phase 3E evaluator 24/24; new-reference gate 8/8. Executable SHA-256 `083cc9c279b4ebe8bc13509f06b3504837664e299dd0d1f964f64ac547e47c0b`. Steamworks and 15-player support ON, EOS/PlayFab OFF. No game process launched. Native capability remains 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Next milestone is a tested ownership-transfer mechanism plus real Player/Stat integration, not another Player projection.

## Superseding candidate-owned canonical Player-state increment, 2026-11-12

### Scope implemented

The previous rejection-only candidate path is extended to accept the existing full runtime-state schema in the same `CandidateMap::restoreRuntimeGraph()` call that restores bounded map geometry and registered real Entity/Item graph. `parseFullRuntimePlayerState()` validates and parses the existing checkpoint-v2 representation; this is not a second Player serializer. The source evidence builder already captures canonical Player values from live Player/Stat/Entity state, and the production `makeFullRuntimeState()` emits the corresponding schema.

The candidate resolves the Player's exact Entity UID in its own reconstructed entity registry and retains canonical Player state under candidate ownership. It validates map filename and instance identity, floor/layer ownership, Player-to-Entity transform agreement, inventory owner identity, hotbar references, equipment/inventory UID uniqueness and allocator bounds. Canonical equipment projections are reconstructed as candidate-owned Item objects. Stored PLAYER/INVENTORY hashes are checked, and the integrated fixture compares PLAYER, INVENTORY, ENTITIES, and PLAYABLE_Z category hashes.

### Production-linked evidence and limits

The positive test passes a controlled Player snapshot through the production `makeFullRuntimeState()` serializer/parser and real combined geometry/Entity/Item candidate restore helper. It is **not** a capture from an instantiated production `Player`/`Stat` object. No `Player` object is constructed, no global `players[]` or `Player::entity` is published, and no first `gameLogic()` update is run. The candidate stores canonical `PlayerState` and only the item fields present in the canonical projections; runtime-only `Stat` slot pointers, Player-owned GUI/controller state, and omitted Item fields such as runtime owner/interactor are not rebuilt. Therefore this is candidate-owned canonical-state reconstruction, not full Player restoration.

Negative cases reject missing full runtime Player state, invalid Player UID, transform mismatch, invalid floor, invalid hotbar UID, and inconsistent PLAYER hash. Rejected reconstruction leaves the candidate empty and preserves active Player/map/global allocator observables. The earlier exact Entity/Item UID, age 579→580, ownership, parent/child, geometry, and three-category canonical checks remain passing.

### Verification

- Windows Release build: `barony` and `automatia_entity_deletion_lifecycle_tests`, exit 0.
- Focused Release CTest: 4/4 passed, 0 failed, 0 skipped (`automatia_bug_capsule`, `automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, `automatia_evidence`).
- Phase 3E evaluator: 24/24 passed.
- Read-only MCP bridge: 31 passed, 1 skipped because Windows symlink privilege is unavailable.
- MCP execution lifecycle: 21/21 passed.
- Production game-control/prelaunch suite: 89/89 passed.
- Configuration: Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots), EOS OFF, PlayFab OFF.
- Release executable SHA-256: `b0b4223d4927344b8456b5f5e56be9512b743f1cc3517be31e03c36858493964`.
- `git diff --check`: passed; Windows emitted existing LF/CRLF normalization notices. Tasklist found no `barony.exe` process.

### Disposition

Native deterministic-restore capability remains 0; MCP prelaunch remains fail-closed; no game launch or permission changes occurred. Full Player/Stat ownership, production global binding, remaining full-world and multi-floor state, RNG capture/restoration, derived startup initialization, and first-post-update canonical equivalence remain unsupported. The historical five-entity +2.25 Z cause and tick-583 RNG consumer remain unresolved. Phase 3E remains FAIL; Phase 3F and S6 remain NOT TESTED. Next blocker is safe production Player/Stat construction and ownership transfer, followed by full world/RNG integration and first-update equivalence. The historical source/reference pair is not repinned or modified; any future native binary needs its own compatible independent source/reference pair.
## Superseding Player/Stat staging checkpoint, 2026-11-12

The existing `CandidateMap::restoreRuntimeGraph()` path now attempts partial construction of a real detached `Player` and `Stat`. The candidate Player is non-owningly attached to the exact reconstructed, map-owned Entity. The candidate Stat takes ownership of the already reconstructed inventory nodes; supported equipment slot pointers and hotbar item UIDs are restored and validated against candidate-owned Items. The actual detached Player/Stat projection is re-captured and checked against canonical `PLAYER` and `INVENTORY` hashes. Candidate construction does not write process-global `players[]`/`stats[]`. A `DetachedCandidate` Stat initialization mode skips random/default gameplay initialization so staging does not advance the live RNG; ordinary Stat construction keeps its default behavior.

This does **not** establish complete Player-state restoration. Engine behavior resolves a player Entity's Stat through global `stats[slot]`, so the detached candidate's real Stat is not yet the Stat observed by normal entity gameplay. No validated startup publication, full Player/Stat fields, required initialization, first simulation update, or post-simulation equivalence exists. `Player::hotbar.magicHotbarActive` and other nonprojected Player/runtime fields are not represented by the current canonical PlayerState projection. The existing canonical projection is not proof of complete gameplay state.

Build/verification: Windows Release `barony` compiled successfully; SHA-256 `a4f44b993c098da278e6f821db7217aa69ec1f5451dd12b93105c7e6e6b853d1`; Steamworks ON, 15-player ON, EOS/PlayFab OFF. Focused independent CTests 3/3, authoritative evaluator 24/24, targeted MCP capability/identity tests 8/8. The attempt to build the production CandidateMap Player lifecycle test fails at link with 241 unresolved engine/UI/global externals from `player.cpp`; no Player object round-trip test passed. `git diff --check` passed before doc updates. No game launch, no MCP permission change. Native capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

Next blocker: factor actual Player candidate construction and ownership-sensitive teardown into a production lifecycle boundary that can be tested without pulling the full GUI/game global surface, then provide a validated startup-only binding for `players[]`/`stats[]` and preserve all hash-required Player/Stat fields. Only after a real Player+Stat candidate test and first post-simulation comparison can this advance.
## Candidate RNG round-trip checkpoint, 2026-11-12

`CandidateMap` now owns and reconstructs the five supported core RNG streams with production `BaronyRNG::restore()`. The candidate checks the existing canonical RNG category hash and exact state before adoption; the linked test checks that the next 64 bytes also match. Candidate-owned streams do not replace active globals. Additional and entity-local streams are rejected, so this is bounded support and is not the full runtime RNG contract. Native capability remains 0.

Windows Release `barony` build passed, SHA-256 `83a846a8fc18637fb08768cab458c3ae05fb1f15b1803ed070ac19d865be7a4d`. Focused CTest 5/5, evaluator 24/24, targeted fail-closed MCP capability tests 3/3. Required flags remain Steamworks/15-player ON, EOS/PlayFab OFF. No launch. Remaining blockers include local entity RNG identity and publication, all other required world/player/floor state, startup world initialization, a genuine first update and canonical equivalence, plus historical RNG and Z divergence. Phase 3E remains FAIL; Phase 3F/S6 NOT TESTED.
## Runtime graph v5 ownership/order progress, 2026-11-13

Production capture/reconstruction now includes explicit creature-list registration and exact entity-list order. UID remains the identity key; order is validated state, not an identity-matching heuristic. Candidate validation checks creature nodes against registered candidate entities in both directions. A real-engine regression permutes serialized records and verifies the explicit order is rebuilt, rejects duplicate/missing order and missing creature ownership, and passes 1/1. No genuine simulation update has yet been run. The next technical task is creating a safe active-world disposable fixture for the production scheduler/update path, without temporarily swapping globals or substituting manual tick advancement.
## Superseding graph-v7 checkpoint, 2026-11-13

Graph v7 adds explicit capture, validation and restoration of production `actFlame` behavior identity. The production-linked Release fixture runs the authentic behavior on source and CandidateMap-restored Entities through the production scheduler, then drives real expiry. It verifies movement/lifetime/age, floor-aware tile-index node cleanup, entity/worldUI membership removal, source/candidate owner-map UID erasure, post-deletion CandidateMap validation, and bounded canonical equality before deletion. A stale candidate registry defect was found because `list_RemoveNode()` recognized only the global map list; it now resolves detached owner maps through `EntityRegistrationContext`. The same CTest also exercises production `PreparedWorldActivationPlan` tile-index staging, uncommitted teardown, refusal to overwrite a nonempty destination, partial insertion cleanup with an invalid coordinate, and successful index publication. Ten repeated Release runs passed. The plan still reports incomplete for full world publication. A separate null-deconstructor UB fix is regression-tested, but no historical call stack proves it caused the old tile experiment's `0xC0000005`; `0xC00000FD`/`0xC0000005` remain preserved and the latter cause is unknown. This is not complete Player/gameLogic equivalence. Focused Release CTests 4/4; additional core/replay/navigation/Playable-Z 6/6; VR unit 6/6; MCP bridge 31 pass/1 Windows symlink-privilege skip; execution lifecycle 21/21; game-control 89/89; evaluator 24/24; runner classification 10/10. `git diff --check` exits 0 with line-ending notices. Registered deletion-lifecycle target build fails with 242 unresolved externals. Release executable SHA-256 `82eb90dff5e83b39ba61282ec8ed84be85b5c450430a6fdc2805922d1dac3e09`; required build flags verified, no game launched. Native capability 0, Phase 3E FAIL, Phase 3F/S6 NOT TESTED. Broader Player/Stat/world/RNG/timers, startup initialization/publication and authoritative replay remain outstanding.
