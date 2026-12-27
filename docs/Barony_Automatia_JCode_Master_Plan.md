# BARONY AUTOMATIA — JCODE AUTONOMOUS DEVELOPMENT MASTER PLAN

## Current continuation: schema v8 Player restoration and heap-backed tile index, 2026-11-13

Production Player schema v8 captures/validates/restores quick-turn rotation, start tick, active flag, direction, and configured speed in addition to schema-v6 `Player::shootmode` and hotbar fields. Linked tests exercise real `PlayerMovement_t::handlePlayerMovement(false)` on source and detached candidate, and separately execute actual `actFlame` through the production entity scheduler with source/candidate lifecycle and canonical state comparisons. These are authentic but bounded production paths, not `actPlayer()`/`gameLogic()`, full-world simulation or authoritative replay.

The formerly inline 256x256 `list_t` grid in `TileEntityListHandler` is now heap-backed. A compile-time guard requires the handler to remain below 64 KiB, and a stack-local handler regression inserts/cleans a real Entity. Invalid coordinates reject before tile-node/index mutation. Focused native Release CTests 4/4; Player/Stat CTest 10 repeated runs; all 35 enabled safe Release CTests passed (one disabled; legacy deletion target excluded due to link failure); offline Phase 3E evaluator 24/24. Current Release `barony.exe` SHA-256 `52f374ff022cb8fc1fc906877bdcb32426b96a4d596366705e6441ad62d453d7`; Steamworks and `BARONY_SUPER_MULTIPLAYER` 15-slot ON, EOS/PlayFab OFF. Game and editor targets build. `git diff --check` passes with LF/CRLF notices. Legacy deletion test remains failed-to-link/not-run with 244 unresolved externals.

Heap-backed tile storage removes the oversized inline stack allocation consistent with the historical `0xC00000FD` stack-overflow hazard, but does not reproduce the historical crash; preserve both `0xC00000FD`/`0xC0000005` outcomes, and the access violation cause remains unknown. Read-only Automatia status confirms native restore capability 0; game control and test execution are disabled/unauthorized and no process/session exists. No game launch. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Remaining: complete Player/Stat/world state, genuine broader simulation, safe startup publication/initialization, and authoritative reference-bound replay. Keep replay disabled.

## Previous continuation: runtime graph v9 authored/procedural room metadata, 2026-11-13

Production graph schema 9 and map-geometry schema 3 now include authored room groups via the engine's canonical serializer and procedural-room metadata, extending the bounded map environment/geometry projection. CandidateMap restores both metadata sets. The real production-linked round-trip verifies non-default values and rejects a malformed byte-bounded room-group serialization before candidate mutation. Current Release executable SHA-256 `19f51ff0dbc909926c53824aa4ebdffb2de7fc3936a84f648269449009da41a6`. Full safe Release CTest passed 35/35 enabled tests, with `playable_z_runtime_characterization` disabled and the unlinked deletion-lifecycle target excluded; the production-linked harness passed 10/10 repeated runs. Phase 3E evaluator 24/24 and MCP execution lifecycle 21/21 pass; `git diff --check` exits 0 with existing LF/CRLF warnings. Build flags verified: Steamworks and `BARONY_SUPER_MULTIPLAYER` 15-player support ON; EOS/PlayFab OFF. No game launched or process present.

Prior real `actFlame` source/candidate scheduler execution and prepared heap-owned tile-index tests remain bounded and pass. This still does not exercise `actPlayer()`/full `gameLogic()`. Historical tile-index `0xC00000FD`/`0xC0000005` remain preserved; stack overflow is consistent with large stack-local grids, exact AV cause unknown. Broader map runtime context, complete Player/Stat/world/RNG/timers, startup publication/initialization remain incomplete. Capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Do not run replay while unsupported.

## Previous continuation: graph v8 map environmental state, 2026-11-13

Implemented a production-linked bounded capture/restore extension for map ambience, ambient-light properties, and liquid-SFX tile coordinates. Internal engine graph was schema 8, embedded map-geometry schema 2. The actual game binary at that checkpoint had SHA-256 `03006cc911c8a416d487a680556032008fa67a90e9e48d590c13c07d8657a187`. Full safe Release CTest was 35/35 enabled pass; one runtime characterization was disabled and the legacy deletion target was excluded due to 242 unresolved link symbols. Evaluator 24/24 and MCP execution 21/21 passed.

## Previous continuation: graph v7 behavior, tile expiry, detached UID cleanup, 2026-11-13

The process-isolated Release fixture now round-trips explicit production `actFlame` behavior and advances original/candidate Entities through the production scheduler. Besides movement, lifetime, age, and tile bucket movement, it drives the real self-deletion path and checks worldUI/entity nodes, tile buckets, UID registries, and CandidateMap validation afterward. This exposed a real detached-world bug: `list_RemoveNode()` only removed UIDs when `node->list == map.entities`, leaving a CandidateMap registry stale after its Entity was deleted. The cleanup now resolves the owning map from the active `EntityRegistrationContext`, removes that map's UID, and only touches active-player follower UI for the active global map. Source and candidate deletion coverage passes 10 consecutive Release runs. This remains narrow Entity behavior/deletion verification, not `actPlayer()` or full `gameLogic()`.

The old tile-index experiment's recorded first failure was stack overflow `0xC00000FD`, consistent with two stack-local 256x256 `TileEntityListHandler` grids; the attempted heap variant then produced `0xC0000005`. Current production-linked coverage now uses heap-owned active indexes and exercises `PreparedWorldActivationPlan` staging, uncommitted cleanup, refusal to overwrite a nonempty index, partial insertion cleanup for an out-of-range Entity, and successful publication. Ten repeated Release CTest runs pass; the test explicitly asserts that this tile-only plan is not complete for world publication. A separate null-deconstructor undefined-behavior fix is regression-tested, but no preserved stack trace ties it to the historical AV, whose exact cause remains unverified. `list_RemoveNode()` also removes CandidateMap UIDs through the scoped owner map and avoids detached global follower UI mutation; real `actFlame` expiry/deletion passed 10 repeated runs. Release executable SHA-256: `82eb90dff5e83b39ba61282ec8ed84be85b5c450430a6fdc2805922d1dac3e09`. CMake cache verified Steamworks and `BARONY_SUPER_MULTIPLAYER` ON, EOS/PlayFab OFF. Focused Release CTest 4/4; extra core/navigation/Playable-Z 6/6; VR unit 6/6; MCP bridge 31 passed/1 Windows symlink-privilege skip; execution 21/21; game-control 89/89; evaluator 24/24; runner classification 10/10. `git diff --check` exits 0 with line-ending notices. The separate registered `automatia_entity_deletion_lifecycle_tests` target still fails to link with 242 unresolved externals and is not counted as passing. No game process/launch. Native capability 0, replay gate fail-closed, Phase 3E FAIL, Phase 3F/S6 NOT TESTED. Next: safe authentic Player update initialization, then broader Player/Stat/world/floor/RNG/timer restoration and startup publication.

## Previous continuation: graph ownership and deterministic list order, 2026-11-13

The production graph schema is now v5 and explicitly preserves Entity creature-list ownership and registered entity-list order. The previous graph capture reordered records by UID, which could change simulation traversal order and RNG consumption. Runtime identities remain UID-based, not positional: `registration_order` is separately validated as unique/contiguous ordering metadata and reconstruction honors it even if the JSON entity array is permuted. Real-engine tests verify creature-list node ownership, reconstructed list order, and rejection of missing/duplicate metadata. `automatia_player_stat_binding` passes 1/1; the focused native Release selection passes 5/5. Phase 3E evaluator passes 24/24 and MCP full-state capability gate checks pass 2/2. Release executable SHA-256: `91b7f82550501a5ddf447bf2e784b478cb85b06d7349ca0f29de4cccb5e68bf0`. CMake flags: Steamworks ON, BARONY_SUPER_MULTIPLAYER ON (15 slots), EOS/PlayFab OFF. `git diff --check` passes with line-ending notices only. This is further bounded candidate reconstruction, not a full update or startup restore. Native capability stays 0, Phase 3E FAIL, Phase 3F/S6 NOT TESTED. Next: provide a safe production-linked disposable active-world test that exercises the actual scheduler/update path, then extend missing gameplay/world state and startup initialization. No game launch has occurred.

## Latest bounded two-authored-floor candidate checkpoint, 2026-11-13

The linked production fixture exercises bounded map-geometry and real Entity/Item/Player/Stat candidate restoration together with the default floor and two authored Playable-Z floors (IDs 1 and 2), two registered Entities assigned across them, exact UIDs/ages, and Entity-local RNG keyed by persistent ID and runtime UID. Captured and reconstructed PLAYER, ENTITIES, INVENTORY, and PLAYABLE_Z canonical hashes match; both Entity RNG streams preserve state and next 64 bytes. Production candidate validation now checks that each registered Entity refers to a floor owned by its map; tests also cover invalid runtime floor ownership and duplicate serialized floor identities without active-world changes. This remains bounded two-authored-floor candidate coverage only. It does not establish arbitrary floor state, startup publication, normal world initialization, all RNG ownership, or a genuine first simulation update. Focused Release CTest 5/5, evaluator 24/24, MCP bridge 31 pass/1 Windows symlink-privilege skip, execution 21/21, game-control 89/89, targeted MCP gate 3/3. Rebuilt Release executable SHA-256: `9bcabde8904fa94e23ce457fc66bc53fc285d078634c2fb0c1918bd1ac44d497`. Steamworks/15-player ON, EOS/PlayFab OFF. No launch. Capability 0, Phase 3E FAIL, Phase 3F/S6 NOT TESTED. Next: find a production-safe startup initialization seam that can publish and initialize the candidate before UI_READY, without changing ordinary transitions, and verify one genuine first `post_simulation` update.

## Superseding candidate RNG identity restoration, 2026-11-12

Extended `CandidateMap::restoreRuntimeGraph()` to restore per-entity RNG records named `entity:persistent:<id>` or `entity:runtime:<uid>` in addition to five core streams. Runtime IDs must fit the engine registry representation and resolve to an entity owned by the candidate map; persistent IDs must resolve uniquely. Duplicate/conflicting owners, malformed names, missing entities, unsupported streams, and incomplete RNG records fail closed. Entity owns the restored `BaronyRNG`, so candidate destruction follows normal Entity lifetime. The unchanged canonical RNG hash is recomputed over core plus candidate Entity streams. The linked real-object fixture verifies persistent-identity restoration and exact next 64 output bytes, while an unknown stream and missing persistent owner are rejected without active-world mutation.

Focused native Release CTest passed 5/5; Phase 3E evaluator passed 24/24; targeted MCP fail-closed capability tests passed 3/3. Windows Release `barony` build succeeded. SHA-256: `b5c64c5e5c9133ccd26438bd048c56841a90cc5ff858a1194c61d6f3cfcac2b6`. Steamworks/15-player ON, EOS/PlayFab OFF. No game process launched. This remains isolated candidate restoration, not global RNG publication or genuine simulation advancement. Other RNG owner types, complete world/floor state, startup initialization, genuine first-update equivalence, and historical tick-583 RNG/+2.25 Z attribution remain unresolved. Native capability 0; replay gate fail-closed; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding production Player capture integration, 2026-11-12

The actual `automatiaBuildEvidenceSnapshot()` path in `src/game.cpp` now invokes the shared production Player/Stat projection capture helper after validating `Entity::getStats()` returns the exact supplied Stat. This captures schema-v2 mutable Stat payload and Player last position into the same canonical snapshot used by `makeFullRuntimeState()`. If Player/Stat ownership capture fails, the payload remains explicitly incomplete and full-state capsule creation rejects it. Candidate capture and restoration use the same projection code. This closes the prior gap where only tests populated the new runtimeStat payload. The source-path integration was compiled in both `barony` and the production-linked Player test harness; focused native tests pass 4/4.

The helper also accepts the established detached-fixture source binding when `Entity::getStats()` resolves the exact Stat. This lookup can use the active array in that fixture, so the assertion is precise binding validation, not evidence that arbitrary candidate staging is published globally. Candidate construction still does not publish `players[]`/`stats[]`.

Release `barony.exe` SHA-256: `97ece7facda22ddd06d4391285440590e1d05134221edd1346e09dbb58103b72`. Python: evaluator 24/24; read-only MCP bridge 31 passed, 1 Windows symlink privilege skip; execution lifecycle 21/21; game-control 89/89 (165 pass, 1 skip, 0 fail). Steamworks and 15-player support ON, EOS/PlayFab OFF. `git diff --check` passed with existing line-ending warnings. No game process launched or permissions enabled. No real engine update was executed. Full Player/world/RNG/startup state remains partial, native restore capability 0, Phase 3E FAIL, Phase 3F/S6 NOT TESTED.

## Superseding Player/Stat payload and first-update checkpoint, 2026-11-12

Full runtime-state schema is now version 2. Production candidate capture/reconstruction includes `Player::player_last_x/y` and a bounded mutable `Stat` subset: MAXHP/OLDHP/MAXMP, EXP/LVL/GOLD/HUNGER, randomized stat modifiers, MISC_FLAGS, player level bonuses/timers, proficiencies, effect accretion timers, defending, and parrying. Schema validation requires all fields/array widths; reconstruction writes them onto the validated candidate-owned `Stat`. These are restoration payload fields, not added to canonical hashes. The real Player/Stat production-linked round trip passed with non-default values and incomplete-state rejection.

This is still partial Player state. Player input/action runtime, extensive Stat ownership state (followers, lootbags, magic/void-chest lists, attributes and other mutable fields), full world state, multi-floor Playable-Z, RNG restoration, startup publication/initialization, and canonical equivalence after a genuine simulation update are not complete. `gameLogic()` processes global input, map, player/stat arrays, timers, scripts/network and broad world systems; calling it against an unpublished candidate would require a broad global context and could cause unrelated side effects. No genuine update is claimed. The historical Z offset and RNG divergence remain unexplained. Native capability stays 0 and the prelaunch gate stays fail-closed.

Release build succeeded, SHA-256 `8277099d438d88c6347dddfdd5152e8c0696f36364e3e01f487f267e841f9ced`; Steamworks/15-player ON, EOS/PlayFab OFF. Focused native CTests: 4/4 passed (bug capsule, restore lifecycle, evidence, linked Player/Stat binding). Python: evaluator 24/24; MCP bridge 31 passed, 1 Windows symlink-permission skip; execution lifecycle 21/21; game-control 89/89. The old lightweight entity-deletion lifecycle test remains a distinct not-run target due its absent executable after the known 241-symbol link failure; it is not superseded by Player/Stat coverage. No game launch; no MCP permission change. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding Player/Stat linked-harness result, 2026-11-12

The production lookup boundary is now context-aware: an Entity with a validated detached-candidate binding resolves the candidate-owned `Stat`, while an Entity without that binding retains the ordinary global `stats[playerIndex]` path. Candidate staging does not publish through `players[]` or `stats[]`. The previous 241-symbol Player test link problem was bypassed legitimately by adding an opt-in full-production-engine test harness that compiles/links real engine sources rather than fake UI/global stubs. The new `automatia_player_stat_binding` test was executed and passed after fixing fixture prerequisites and correcting validation to compare map-file and instance ID components separately.

The test verifies a real production Player/Stat/Entity candidate round trip, candidate Stat resolution, Player-to-Entity identity, projected PLAYER hash equality, and preservation of active global Player/Stat bindings and allocator/map observables during candidate staging and destruction. It does not test a real `gameLogic()` update or complete Player gameplay state. The prior lightweight `automatia_entity_deletion_lifecycle` test target still fails to link with 241 unresolved Player dependencies and must not be counted as passing. A focused CTest run had 5 passes, 1 not-run due to that absent executable, and 1 disabled runtime characterization test.

Native deterministic restore capability remains 0. Complete Player/Stat capture, global startup publication, full-world initialization, first-update equivalence, RNG/other world state, and the historical Z/RNG divergences remain blockers. Release `barony.exe` SHA-256: `b7202b79b7ba6202ff78f86a64258f912aebdcd8345d243c71faa58c47af9fc3`; Steamworks and 15-player support ON, EOS/PlayFab OFF. Python Phase 3E evaluator passed 24/24 and MCP game-control passed 89/89. Focused CTests passed for bug capsule, restore lifecycle, evidence, playable-Z characterization, and the new linked Player/Stat CTest; the legacy entity deletion target still fails to link with 241 unresolved symbols and one runtime characterization remains disabled. No Barony launch or permission change. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Player/Stat verification follow-up, 2026-11-12

A defensive CandidateMap validation fix now checks that candidate-owned `Player` and `Stat` objects exist before following references. The Release rebuild succeeded with SHA-256 `6309df910f585d8a08964daa04e8d322c4c88a7c16ed1f99c8d8e1e54f034337`. Focused independent CTests passed 3/3, evaluator 24/24, MCP capability/identity tests 8/8, and MCP execution lifecycle 21/21. The actual Player/Stat lifecycle test still fails to link with 241 unresolved game/UI/global externals, so actual runtime round-trip correctness remains unverified. Native capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. No game launch.

## Superseding Player/Stat reconstruction checkpoint, 2026-11-12
Offline code now stages a real detached `Player` plus real candidate-owned `Stat` in the existing `CandidateMap` restore path. It binds the Player to the exact map-owned Entity without publishing global Player/Stat arrays, transfers real Item list ownership into `Stat::inventory`, restores supported projected stats/effects/equipment/hotbar references, and checks the canonical Player/Inventory projection. Detached Stat construction does not consume the process RNG or apply gameplay defaults. This is PARTIAL staging only.

The decisive remaining lifecycle blocker is that production `Entity::getStats()` resolves player state through process-global `stats[playerIndex]`; candidate staging deliberately leaves that binding alone. Full Player/Stat fields, global startup binding, normal initialization, and first-update comparison remain unsupported. Production Player test-linkage also fails in the isolated lifecycle test target with 241 unresolved engine/UI/global externals. Native capability remains 0 and Phase 3E FAIL. No game launch or MCP permission enablement.

Release executable SHA-256 `a4f44b993c098da278e6f821db7217aa69ec1f5451dd12b93105c7e6e6b853d1`; Steamworks and 15-player ON, EOS/PlayFab OFF. Offline checks: Release build succeeded; independent focused CTest 3/3; authoritative evaluator 24/24; targeted MCP capability/identity gate 8/8; candidate Player lifecycle test BLOCKED at link (241 unresolved). Phase 3F/S6 NOT TESTED. Next milestone: isolate production Player candidate construction/binding behind testable production lifecycle APIs, then capture/restore all hash-required Player/Stat state and prove pre-update binding plus post-simulation equivalence without mutating globals during staging.

## Superseding process-isolated restore checkpoint, 2026-11-09

The Windows MCP Phase 3E workflow starts a fresh owned Barony process in a unique per-session working/evidence directory and owns its process tree in a kill-on-job-close Job Object. Native capsule preparation/finish occurs before the gameplay loop and UI_READY; MCP does not enable gameplay control before UI_READY. A fatal native startup-restore error now disables automation inputs and queued playback, finalizes native failure evidence, stops the loop, then emits `FAILED`; MCP treats `FAILED` as not-ready and terminates the owned process tree. This provides a feasible failure-containment boundary for a disposable Phase 3E process, so rollback into a previous active world is not inherently required for that workflow. It does not make ordinary `WorldState::activate()` transactional and does not make unsupported state restoration correct. Session-local working-directory behavior is verified for the Windows MCP path, with external-write caveats documented in `docs/AUTOMATIA_PROCESS_ISOLATED_RESTORE.md`.

Full deterministic native restoration remains unsupported: native capability `0`, v2 full-state reconstruction explicitly fails closed, and no live launch occurred. Thus Phase 3E is still **BLOCKED / FAIL** pending complete state capture/restore and successful initialization/validation before UI_READY; process isolation alone is insufficient. Phase 3F and S6 remain NOT TESTED. Release executable SHA-256: `573acc6c8c67ed70dc6b32117b5da76f3043b5a84429e0134cf41728f5f3d457`. Steamworks and 15-player support ON; EOS/PlayFab OFF. Focused Release CTest 4/4 passed. Python suites: evaluator 24/24; MCP bridge 31 passed, 1 skipped (Windows symlink privilege unavailable); execution lifecycle 21/21; game-control 89/89. Aggregate: 166 tests, 165 passed, 1 skipped, 0 failed. `git diff --check` passed with line-ending normalization notices only. MCP configurations unchanged/byte-identical; no Barony process or permission change.

## Latest activation-preparation verification, 2026-11-09

Player binding is now prevalidated against destination entity/creature list ownership before active-world mutation; current-world player bindings are staged and destination `Player::entity` pointers are published from the validated array. Runtime references/floors/navigation and tile index are also prepared before publication. Focused Release CTest is 3/3. Current executable SHA-256: `1c17cf7c902756ea9f07ec982be2e5eced9a391e274f3668005042586bee82b1`. Build flags: Steamworks/15-player ON, EOS/PlayFab OFF. MCP configs match; no Barony process. `git diff --check` passed with line-ending warnings only. Activation remains non-transactional because lightmap/ambient, audio, visibility/chunk and path-map operations remain fallible after publication. Capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. No launch or permission change.

## Superseding bounded activation preparation: 2026-11-09

The production `WorldState::activate()` path now prebuilds the destination `TileEntityListHandler` from detached entity ownership before publication. It also stages both instances' tile/entity/creature/worldUI pointers, dimensions, playable-floor ID vectors, and derived `VerticalNavigationGraph` values. Preparation failure returns before active map publication. After map swap, staged vectors and graph contents publish by swaps, and the prepared tile index publishes after the old global index is cleared. Map registry identity strings, active key, and optional shop-mask storage remain preallocated as previously documented.

This moves tile indexing and per-instance navigation-reference allocations out of the post-publication path. Native tests cover tile-index preparation/disposal, injected handler/entity-insertion failures, invalid placement, refusal to overwrite a nonempty destination, successful bucket publication, and source ordering of runtime-reference preparation/publication. Focused Release CTest passed 3/3. The authoritative full activation is still **not transactional**: player rebinding, lightmap/ambient initialization, audio ambience synchronization, visibility reset, graphical chunk rebuild, and global path-map generation remain after publication and may allocate or mutate external/global state. No complete rollback or no-throw guarantee exists.

Current executable SHA-256: `adc3b390fa6fbc67fafed378f881cd62028705f39c0edf11c28eda576aca6ac4`. Steamworks and 15-player support ON; EOS/PlayFab OFF. MCP configurations are aligned; no Barony process was found. No launch or permission change. Native deterministic restore capability remains 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Python verification completed successfully: evaluator 24/24; MCP bridge 32 run, 31 passed and 1 skipped because Windows symlink privilege is unavailable; MCP execution lifecycle 21/21; game-control 88/88. `git diff --check` passed with only existing autocrlf notices. No failures. No game launch or permission changes.

## Superseding activation-boundary checkpoint: 2026-11-09

`WorldState::activate()` now prepares and validates the active/detached `loadedMaps` registry exchange before changing the legacy map, then publishes the two existing map identities and `activeKey` using preallocated `std::string::swap` operations. This removes the former post-swap `erase()` plus `operator[]` reinsertion/allocation path. The optional destination shop mask is also allocated before map publication and transferred only after the map swap. The strict pending-deletion guard is unchanged. The real production helper is regression-tested for unchanged state before commit, correct identity exchange, and rejection of stale/mismatched identities.

This is a **bounded preparation improvement, not an activation transaction**. After publication, `refreshRuntimeReferences()` can allocate/rebuild vectors and vertical-navigation state; lightmap sizing/Playable-Z lightmaps, ambient lightmap initialization, ambience synchronization, visibility/chunk rebuild, tile-index rebuilding, path-map generation, and player binding still have side effects and/or fallible work without complete rollback. `loadDetachedMap()` still uses shared WorldState/global legacy loading. No CandidateMap-to-MapInstance ownership transfer or full production activation test exists. Do not claim atomicity or raise native capability above 0.

Current Release verification: `barony`, restore-lifecycle, and entity-deletion-lifecycle targets built; focused CTest selection passed 3/3 (`automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, `playable_z_characterization`). Targeted native-capability gate tests 4/4 and authoritative evaluator 24/24 passed. `git diff --check` passed. Executable SHA-256: `f6199a8393c053ac08c86aae5a5f37fa6fd4b9afa2fc69f8d387c9b50ea4212d`. Steamworks/15-player ON; EOS/PlayFab OFF. No process launch or permission change. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. See `docs/AUTOMATIA_DETACHED_WORLD_CONSTRUCTION.md` and the detailed report.

## Superseding detached candidate construction checkpoint: 2026-11-09

Implemented `AutomatiaDetachedWorld::CandidateMap` as independently owned, bounded `map_t` construction. It owns bounded geometry, entity/creature/worldUI/inventory lists, a private entity registry, local entity/item UID cursors, and real Entity/Item objects. Entity registration is routed by a scoped thread-local context that matches the exact candidate entity list. Candidate construction and destruction do not alter active map geometry/list/registry, global UID cursors, Player bindings, deferred-deletion queue, or the production RNG state in the Release regression. Failure injection covers geometry allocation, Entity list insertion, Entity UID allocation, Entity registry insertion, Item allocation, and inventory-list insertion.

This is not a `WorldState::MapInstance`, full checkpoint reconstruction, canonical-equivalence proof, or activation transaction. `WorldState::loadDetachedMap()` still mutates shared `WorldState` and process-global map/context before map loading. `WorldState::activate()` swaps global storage and then performs potentially allocating/mutating lightmap, visibility, chunk, tile-index, path-map, and Player-binding work without a complete rollback journal. No safe commit boundary was established. Keep deterministic native restore capability at 0 and the MCP gate fail-closed. Detailed ownership inventory: `docs/AUTOMATIA_DETACHED_WORLD_CONSTRUCTION.md`.

Windows Release `barony` build succeeded. Focused Release CTest selection passed 5/5, including the new active-world isolation/failure-injection case. Four prelaunch-capability Python regressions passed 4/4; the authoritative Phase 3E evaluator passed 24/24. Executable SHA-256 is `0fe99f80d196860548d04a19dc679710ffecf44721e93ea2f07b9f58637e9b87`; Steamworks and 15-player support ON, EOS/PlayFab OFF. No Barony launch, MCP permission change, or repository cleanup operation occurred. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding detached-world transaction assessment: 2026-11-09

No production detached-world restoration transaction was committed in this checkpoint. Inspection confirms the existing v2 payload is only a bounded registered Entity/one-inventory graph. It does not contain map geometry/tiles, complete owner lists, Player/Stat/equipment/hotbar state, all Playable-Z structures, or RNG state required by the requested candidate. `WorldState::loadDetachedMap()` registers a candidate in the shared `worldState` and invokes legacy `loadMap()` against process globals, so it is not an isolated staging API. `WorldState::activate()` performs the global map/visual/context swap before later operations that can allocate or mutate rendering/path state, and has no rollback journal. Calling either as a claimed atomic checkpoint commit would therefore be unsafe and unproven.

The safe state remains: v2 graph payload is validated in production preparation before persistent-world staging, then rejected before mutation. The bounded graph capture/reconstruction helper is verified only in an empty isolated object context. No actual candidate map was staged or committed, no Player binding/first update transaction was exercised, and no failure-injection transaction tests exist. Do not raise native capability above 0. Next engineering prerequisite is a genuine detached `map_t` construction API that owns geometry, entity/creature/worldUI lists, UID registry, floors, player bindings, inventory and RNG independently of globals, followed by a prevalidated no-throw swap or complete rollback journal for every global/runtime side effect.

The existing activation path does preserve the strict pending-deletion refusal. Do not bypass it or use `destroyOwnedMapStorage()` as generic rollback because that routine retires owned entities and drains the global deferred-deletion list. Executable remains `69c4493dd63c36f09cf7a8579141ac53ff6953abba7a74673c63227234d5425c`; Steamworks/15-player support ON, EOS/PlayFab OFF. No game launch or permission change occurred. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding production graph-preflight integration: 2026-11-09

The real `automatiaPrepareBugCapsuleRestore()` path now validates the nested `engine_object_graph` using `AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload()` after validating the v2 runtime envelope and before staging persistent world/character state. It rejects absent, malformed, incomplete, map-mismatched, duplicate, dangling, or allocator-conflicting graph data before world mutation. A structurally valid bounded graph is still rejected with an explicit whole-world-native-restoration-unsupported reason. This is real production preflight integration, not a claim that v2 reconstruction has been enabled.

The side-effect-free validator and production lifecycle ordering regression were added; focused Release CTests passed 5/5, including the existing real Entity/Item object-graph round trip and the new preflight-order contract. The build succeeded for `barony`, `automatia_restore_lifecycle_tests`, and `automatia_entity_deletion_lifecycle_tests`. Current native capability remains 0; `runtime_restore_supported:false`; no Barony launch or permission change occurred. Complete Player/Stat/equipment/hotbar, all entity/item owning lists, multi-map atomic commit, full canonical state, and RNG restoration are still missing. The +2.25 Z offset and tick-583 RNG consumer remain unresolved. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Detailed evidence and latest hash/test totals are in `docs/AUTOMATIA_PHASE3E_NATIVE_ENGINE_RECONSTRUCTION_20261109.md`.

## Superseding native engine-object round-trip checkpoint: 2026-11-09

Actual production Entity/Item capture and isolated graph reconstruction now exist in `src/automatia_runtime_graph.{hpp,cpp}`. Schema `barony-automatia-engine-object-graph` v1 is narrowly scoped to registered entities plus one inventory. It preserves exact UIDs, selected canonical object state, age, map/floor IDs, parent-child links and allocator cursors. A production-linked test creates three real Entities and one real Item, performs capture/reconstruction, validates identity, registration, relationship, item and allocator state, checks age 579->580 on the first production age increment, exercises duplicate/missing/inconsistent relationships and map mismatch, and compares production ENTITIES/INVENTORY/PLAYABLE_Z hashes for that fixture.

This is not a full capsule restore: no Player/Stat/equipment/hotbar graph, all engine-owned lists/entity classes, complete detached multi-map state, all canonical fields, RNG stream restoration/advancement or full authored Playable-Z state. The helper is isolated-only and refuses live Player pointers. Checkpoint v2 remains `runtime_restore_supported:false`; MCP native restore capability remains 0 and normal replay remains blocked. Constructor registry insertion failure now unlinks non-owning list nodes before rethrow; detached-map/deletion guards and hash semantics are unchanged.

The age defect mechanism is exercised only within this bounded helper. The five +2.25 Z offsets and tick-583 RNG consumer remain unresolved. Any rebuilt binary is a new identity and cannot inherit compatibility with historical references. Finish full-state support, then create a new independent source/reference pair under separate authorization. Current Phase 3E FAIL; Phase 3F/S6 NOT TESTED; no game launch or permission enablement occurred. Exact build hash/test totals are in `docs/AUTOMATIA_PHASE3E_NATIVE_ENGINE_RECONSTRUCTION_20261109.md`.

## Superseding native v2 capture implementation update: 2026-11-09

A versioned checkpoint v2/schema-1 **capture envelope is now wired into the production capsule checkpoint path**. It records a projection of the existing canonical hashes, exact runtime UIDs as identity keys, persistent IDs separately, entity ages/transforms/skills/flags/relationships, player/map/floor fields, inventory/equipment/hotbar item references, allocator cursors, canonical category hashes, and five named RNG stream snapshots. Validation rejects unsupported/malformed versions, duplicate runtime identities, unresolved parent/child and item/hotbar references, invalid allocator bounds, and incomplete category/RNG sets. Native tests invoke the production snapshot-to-JSON serializer, validator, and capsule save/load with constructed `AutomatiaEvidence::Snapshot` fixtures; they do not instantiate or restore real game `Entity`/`Item` graph objects. `runtime_restore_supported` is deliberately false; this projection must not be described as a complete captured engine graph merely because its envelope validates.

Native identity-preserving restoration is **not implemented**. The C++ v2 restore path fails closed before mutation, and MCP native capability stays 0. No ages, entity/item UIDs, relationships, allocator state, or RNG are applied to runtime objects. This avoids unsafe entity matching where authentic captures include zero/duplicate persistent IDs and where registration/list ownership has not been mapped. Legacy v1 diagnostic/no-playback restoration remains separate. The prelaunch replay gate rejects the v2 capture-only envelope even if its native capability integer is overridden: explicit capsule evidence must also state native restore support. A production fake-process regression proves rejection before spawn.

The Windows Release build of `barony` and `automatia_bug_capsule_tests` completed successfully after the latest native changes. Focused Release CTest: 5/5 passed (`automatia_bug_capsule`, `automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, `automatia_evidence`, `playable_z_characterization`). Python: game-control 88/88; evaluator 24/24; MCP bridge 31 passed/1 Windows symlink-privilege skip; execution lifecycle 21/21. `git diff --check` passed. New executable SHA-256 `134e7b0adbbac81125efd97fe9026d09480410e40561e52d0cc64f2cf2c197f7`; Steamworks/15-player ON, EOS/PlayFab OFF. This replaces the local prior frozen build identity `b88ab...`; do not repin historical references. Keep old source/reference artifacts immutable and reject cross-build identity mismatch. Confirmed age defect remains source age 580 vs replay age 2 at tick579. The +2.25 Z transformation stage and tick583 RNG consumption callsite remain unlocated. No Barony launch or MCP permission enablement occurred. Any native runtime correction requires a new binary and an independent source/reference pair. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding full-state schema and deterministic replay gate: 2026-11-08

**Verification closeout:** the synthetic orchestration fixtures now explicitly represent a v2-shaped checkpoint and patch native capability only within fake-process tests; this is not evidence of native v2 support. Production capability remains 0 and unsupported normal replay is still blocked before process creation. Full MCP game-control suite passed 87/87; Phase 3E evaluator 24/24; MCP bridge 32 tests (31 passed, 1 Windows symlink-privilege skip); MCP execution lifecycle 21/21. Focused native Release CTests from the preceding verification passed 4/4; this turn changed no native code and did not rebuild the frozen executable. `git diff --check` passed. The initial post-gate run had 2 failures and 28 errors because legacy fixtures were correctly rejected; the fixture-only repair was followed by a clean complete run. Additional regressions cover static v2-envelope validation and pre-process rejection when native support is absent. 

The v1 capsule is now explicitly treated as persistent-world/player diagnostic restoration, not sufficient deterministic state restoration. The production MCP `GameSessions.start()` path validates the reference identity and then rejects legacy checkpoint v1 before process creation. It also rejects a structurally shaped v2 while native restore capability is version 0. Diagnostic restore of legacy capsules remains available only through its explicit no-playback mode. This changes MCP bridge behavior only; native executable was not rebuilt.

Proposed checkpoint v2 schema is documented in `docs/AUTOMATIA_BUG_CAPSULES.md`. The selected identity direction is exact runtime UID preservation because the canonical contract includes entity/item runtime IDs and references. This is not implemented: safe operation requires constructing the full graph, restoring IDs atomically in correct scopes, validating list/map/floor ownership and relationships, then restoring allocator cursors without collisions. Current source has 43 relevant entities with `persistent_id=0`; list order, sprite, or position cannot safely identify replacements. Inventory load currently regenerates item UIDs, so it also needs explicit exact-UID restore support while preserving equipment/hotbar/reference integrity.

No native v2 capture/restore or entity-age mutation was attempted. Age mismatch remains confirmed (source 580 vs replay 2 at tick579). The +2.25 Z mutation stage and tick583 RNG consuming operation remain unlocated. Therefore full-state deterministic restore remains unimplemented, and no current/new capsule is eligible for normal deterministic replay through the MCP bridge. This is an intentional fail-closed authorization gate, not a completed restoration fix.

Regression evidence for the bridge change includes matching-reference identity followed by no-spawn rejection for legacy v1, and a schema-v2-shaped checkpoint rejected while native support is absent. The fake-process finalizer tests opt into the simulated capability explicitly and test orchestration only. The frozen executable remains `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`; Steamworks/15-player ON, EOS/PlayFab OFF. No launch or permission enablement occurred. Next supervised session readiness remains **BLOCKED** until production full-state capture/restoration and real entity/list/inventory/RNG round-trip coverage are complete. Native diagnostic restore LIVE PASS; latest normal replay FAIL / STATE_DIVERGENCE; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding entity identity and restore-contract investigation: 2026-11-08

The immutable source/replay comparison at tick 579 (`post_simulation`) is a genuine canonical divergence with matching executable, map, tick/phase, and complete projections. The confirmed entity-age cause is that the capsule persists world/map deltas and player/session state, not the full runtime entity graph or per-entity ages. Newly constructed entities initialize `ticks=0` (`src/entity_shared.cpp:442`); simulation increments age in `src/game.cpp:23001`. Evidence shows source age 580 versus replay age 2 at tick579 (and supplementary tick578 post-simulation ages 579 versus 1). This is hashed gameplay state; do not filter it or patch ages onto entities without a verified identity mapping.

Identity contract findings: runtime entity UIDs are allocated during construction from map/global allocation paths and are not established as stable cross-world IDs. At the comparison point all 43 entity `persistent_id` values are zero. List order, sprite, and position alone do not establish identity. A valid restoration mapping must reject missing, duplicate, or ambiguous identities and verify map/floor, type, list registration/ownership, parent-child links, and inventory references before rebinding state. Parent UIDs and Playable-Z diagnostic identity references differ; no safe general mapping currently exists. No runtime correction was made.

Inventory UID findings: the engine assigns fresh `Item::uid` values in `newItem()` (`src/items.cpp:507+`). Save/load serializes inventory payload and uses inventory list indices for equipment/hotbar rebinding, rather than preserving runtime UIDs (`src/scores.cpp:2001+, 2968+`). Thus UID regeneration is an established persistence behavior, but the authoritative canonical hash still includes those runtime IDs. Do not remove identity fields from the hash. A compatible comparison needs a validated stable item-instance identity/translation contract, not a blanket omission.

Other differences remain unresolved. Five map entities differ by exactly +2.25 Z at tick579 and are already offset in the replay's supplementary tick578 `post_simulation` sample; there is no capture between deserialization, detached-map load/registration, activation/player binding, and first `gameLogic()` update, so the responsible stage is unknown. Structural Playable-Z floor/layer/feature geometry matches in diagnostic-only comparison once runtime references are removed; authoritative comparison remains unchanged. RNG is identical across all five streams at tick579. The earliest later RNG difference is tick583, where the local stream reports `bytes_read=48` in source and `52` in replay. The consumer/callsite and causal relationship to earlier state divergence are unproven.

Evidence and validation: source run `run-1794158738-1`, replay run `run-1794172908-1`; frozen executable SHA-256 `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac` remains unchanged. Native Release CTest selection (`automatia_bug_capsule`, `automatia_restore_lifecycle`, `automatia_evidence`, `playable_z_characterization`) passed 4/4. Python acceptance tests passed 24/24 and MCP game-control tests 84/84. These tests do not exercise a complete engine source-to-restored entity graph with stable identity mapping. No native code or binary was changed. `git diff --check` passed. Final read-only MCP status confirms game control and test execution disabled and unauthorized, no active session/job; independent Windows tasklist finds no Barony process. Both MCP configs are byte-identical.

Disposition: **BLOCKED** for another supervised session until an explicit, versioned, evidence-backed entity/item identity and full restoration-state contract is implemented and tested, or a justified new independent reference strategy is established. Any native correction changes executable identity and requires a new independent source/reference pair unless cross-build compatibility is proven. No launch occurred or is authorized here. Native diagnostic restoration remains LIVE PASS; latest replay remains FAIL / STATE_DIVERGENCE; Phase 3E FAIL; Phase 3F and S6 NOT TESTED.

## Superseding tick-579 canonical divergence investigation: 2026-11-08

Offline comparison of the immutable source sample `automatia-tests/results/mcp-game/1bfd352c-0ba8-42f5-9f93-825be97bb597/evidence/run-1794158738-1/state/tick_000000000579.json` and replay sample `automatia-tests/results/mcp-game/7cf6c209-d7e1-4376-9477-9482f56899a7/evidence/run-1794172908-1/state/tick_000000000579.json` confirms both are tick 579, `post_simulation`, map `automatia_recording_room_v1.lmp#world`, with complete diagnostics: 43 entities, 13 inventory entries, 43 Playable-Z entity rows, 44 features, and 5 RNG streams. The source and replay session/reference manifests pin the same frozen executable SHA-256 `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`; the original event playback evidence is not implicated.

Exact first-sample category findings: ENTITIES differs in 319 flattened paths; runtime identity/UID and parent UID/order fields differ, all 43 entity `ticks` differ (source 580, replay 2), and additional canonical fields differ. After diagnostic-only matching that ignores runtime IDs and age fields, five map entities still have a consistent +2.25 Z-coordinate shift: sprites 315 at [6,3], 634 at [6,3], 634 at [8,3], 656 at [8,-3], and 393 at [7,-3.5]. The local player position is the same, but its entity age and skill[12] are 580 versus 2. INVENTORY's 13 records have differing item UIDs/derived identities; their remaining projected payload fields match. PLAYABLE_Z differs in identity references, including 23 feature strings, but floor/layer/feature structure matches after diagnostic-only removal of runtime identity references. RNG state is exactly equal at tick579 (all five streams, seed/buffer/index); it diverges at later points. MAP, PLAYER, WORLD, and GAMEPLAY_TIMERS match at this first sample. None of these diagnostic normalizations changes or weakens authoritative canonical comparison.

Interpretation is bounded: this is an actual canonical state mismatch, not phase misalignment, missing projections, or hash-only evidence. The source uses the active world at checkpoint tick578 then records post-simulation tick579; replay captures the corresponding first post-restore post-simulation tick579. The prior checkpoint_restore count difference (1 versus 43) remains an intentionally distinct lifecycle sample and is not compared. Source code assigns entity UIDs through map-instance/global allocation paths (`src/entity_shared.cpp`); restore loads the detached map through `WorldState::loadDetachedMap` and then `WorldState::activate` (`src/game.cpp`, `src/world_state.cpp`, `src/world_state_storage.cpp`). The capsule persists map identity, next UID/persistent-ID metadata, player/RNG and persistent map deltas, but does not serialize a complete source runtime-entity graph and per-entity age snapshot. This explains why the existing artifacts cannot establish which load/reconstruction operation causes the age/Z differences. No runtime correction is justified yet.

Additional exact lifecycle evidence refines the age finding: `Entity` construction explicitly sets `ticks=0` (`src/entity_shared.cpp:442`), and simulation increments `entity->ticks` on each entity behavior pass (`src/game.cpp:23001`). A supplementary replay sample at tick578 `post_simulation` has 43 reconstructed entities at age1 while the source tick578 `post_simulation` sample has ages579; at tick579 the corresponding ages are 2 versus 580. Tick578 is not a pinned required comparison and its source/candidate lifecycle origins differ, so the authoritative first divergence remains tick579. Per-entity age loss is a confirmed contributor to the canonical mismatch and is not filtered. The five +2.25 Z shifts, runtime UID/parent/order differences, and inventory UID differences still lack a proven causal operation.

The first mismatch values are attributable, but the causal lifecycle boundary for the remaining differences is unresolved. A narrowly scoped future diagnostic would need paired, read-only samples for the same map at: source checkpoint; after capsule deserialization; after detached fixture load and entity registration; immediately before/after map activation and player binding; and after the first simulation update. Capture ordered entity stable/runtime IDs, parent references, entity tick/skills, exact XYZ, per-instance UID counters, map/instance identity, floor/layer/feature associations, inventory IDs/payload, and RNG state, with tick/phase and ownership provenance. Preserve every sample and the strict deletion guard. The conditional one-launch authorization is not exercised here; no launch occurred and desktop availability was not newly confirmed. Before any diagnostic launch, request/confirm current supervision and repeat all identity checks. Current disposition: historical Phase 3E FAIL / STATE_DIVERGENCE; Phase 3F and S6 NOT TESTED.

## Superseding live normal replay result: 2026-11-08

Exactly one supervised NORMAL replay was performed under the fresh single-launch authorization. The frozen executable remained `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac` with Steamworks/15-player ON and EOS/PlayFab OFF. Session `7cf6c209-d7e1-4376-9477-9482f56899a7` restored successfully, reached genuine UI_READY with positive focus and a living local player, and activated the original source action stream only after readiness.

Both required inputs passed exact accounting: W-down seq1 scheduled/dispatched/consumed at tick829; W-up seq2 at tick831. MCP playback terminal state was COMPLETE, 2/2 dispatched and consumed. Input terminal state was clean: zero held keys/buttons and zero pending releases. The independent reference comparison covered all 525 required `post_simulation` points (ticks 579–1103), but **all 525 canonical root states diverged**, beginning at tick579. Category divergences: ENTITIES 525/525, INVENTORY 525/525, PLAYABLE_Z 525/525, RNG 331/525; MAP, PLAYER, WORLD and GAMEPLAY_TIMERS matched 525/525. This is an established deterministic state contradiction, not a missing-evidence case.

The authoritative evaluator returned **FAIL / STATE_DIVERGENCE**. Immutable result: `automatia-tests/results/mcp-game/7cf6c209-d7e1-4376-9477-9482f56899a7/phase3e_acceptance.json`, artifact `root0/mcp-game/7cf6c209-d7e1-4376-9477-9482f56899a7/phase3e_acceptance.json`, SHA-256 `c8d099b002bdbf9f734a06ecb50b960ad3a8118d87db668f354c04cbd117dcdd`. Session manifest: `phase3e_session_manifest.json`, artifact `root0/mcp-game/7cf6c209-d7e1-4376-9477-9482f56899a7/phase3e_session_manifest.json`, SHA-256 `1e073165c417b02484a4b1b44cbd1de52674c38f81472422af6378c041cc2ae6`. Candidate timeline SHA-256 `84614dd1569f46450de09835f9731de4f144c57dfcc4dbb4ac2069e2be999dd3`; native restore runner result SHA-256 `b944bd7e80ae1e05d6597c5344cc3d76ef6af9cf503c7a318307e1ba6131f565`; native stdout SHA-256 `a965c390231708a7f707656529e77de73e46a7432d1c4133dc46008e8ffb0d87`. Native stdout protocol error list was empty. The evaluator output contains all 525 comparisons; MCP's compact response indicated reason truncation only in its returned summary.

Cleanup completed: supported stop reported STOPPED/process_alive=false (exit code 1 from explicit stop), independent Windows process check found no `barony.exe`, and input release was accepted. The active MCP connection was reloaded after both MCP configurations were restored byte-identically to disabled defaults. Status confirmed game control disabled/unauthorized, test execution disabled/unauthorized, and no active session/job. The single-launch authorization is exhausted. **No further launch is authorized.** Phase 3E remains FAIL; Phase 3F and S6 remain NOT TESTED. Earlier result artifacts and historical failures remain unchanged.

## Superseding new-reference compatibility verification: 2026-11-08

Offline verification completed; no game launch or permission change occurred. The frozen Release executable is unchanged at SHA-256 `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac` (Steamworks/15-player ON, EOS/PlayFab OFF). The new reference manifest SHA-256 is `838d67867acf82b272e6fe5faa186eefac15d20968171b392aa83bb88170ec5f`, pins that same executable identity, timeline SHA-256 `fbdd87695a787397ec9158122647d10a9784656ff10bd2c57b769a32d768aaf1`, fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`, and the six unchanged capsule component hashes recorded below. The timeline has exactly 525/525 required `post_simulation` points, ticks 579–1103; source checkpoint is tick 578 `checkpoint_boundary`, and first comparable point tick 579 `post_simulation`.

The authentic event schedule is W-down sequence 1 at simulation tick 829/source frame 838 and W-up sequence 2 at tick 831/source frame 839; both source events are recorded consumed. Capture boundary is tick 1103. The production prelaunch gate now requires an owned-session reference manifest ID and exact manifest SHA, checks reference/timeline/capsule/fixture/build identities and provenance, exact tick/phase coverage, category hashes, and every schema-v1 sidecar's phase/completeness/counts before process creation. It rechecks executable identity immediately before spawn. The event contract is checked for exact logical-tick dispatch, same-event consumption before the next required event, zero allowed consumption-tick delta, and source-frame/logical-tick separation. The actual new manifest passed direct production-validator verification. Mocked production-spawn regressions prove matching identity permits the gate and mismatch, missing identity/provenance, malformed sidecars, and altered timing contract block before process creation.

Verification: authoritative evaluator 24/24 PASS; complete MCP game-control 84/84 PASS; MCP bridge 31 PASS, 1 Windows symlink-privilege SKIP; MCP execution lifecycle 21/21 PASS; native `automatia_evidence` Release CTest 1/1 PASS; Python compilation and `git diff --check` PASS. Frozen executable hash rechecked unchanged. Both MCP configs are byte-identical and permission defaults remain disabled; active status reports no owned session/job and permissions disabled/unauthorized; Windows process check found no Barony process.

Readiness: READY for a future separately authorized single supervised NORMAL replay, subject to reloading the active MCP connection so it uses the verified bridge code and repeating exact preflight immediately before launch. No launch is authorized now. Source-only authorization is exhausted. Historical Phase 3E FAIL and prior result artifacts remain unchanged; Phase 3F and S6 remain NOT TESTED.

# BARONY AUTOMATIA — JCODE AUTONOMOUS DEVELOPMENT MASTER PLAN

## Superseding source-only recording result: 2026-11-08

Exactly one supervised source-only session was performed under the single-launch authorization. This was not a capsule replay and did not establish Phase 3E acceptance. The one launch request returned a transport timeout, but a subsequent read-only status check confirmed that the same request had started; there was no retry. Session `1bfd352c-0ba8-42f5-9f93-825be97bb597` reached UI_READY in the isolated recording room. The newly captured capsule is `root0/mcp-game/1bfd352c-0ba8-42f5-9f93-825be97bb597/bug-capsules/phase3e_source_20261108_1725_a91c/manifest.json`; bridge inspection reported static preflight valid and `replay_ready=true`.

Frozen executable SHA-256 before launch and rechecked afterward: `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`. Steamworks and 15-player support are ON; EOS/PlayFab OFF. Recording-room fixture SHA-256: `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. Capsule components: `manifest.json` `b088899e7372a6ee5371cdf402ea82b826ad222298c344954dc9584cfb5ee565`; `checkpoint.json` `d4054d4922b4c214c3c7c4eda9b1b34f854496f35b55ffd0220002d8d5d4e7c3`; `character.json` `d45a1cc344b614e20f9535542786c05b8fa7bb967f7064a5213f6e45c00d1fa3`; `replay.json` `0379c3d98477e9f14baba8a34a42febf1de0f3f79ebdf53d33f12079fd33d2ed`; `diagnostics.json` `8629bc6932fb5727ed01cdbb9501e64ffa59dedee930ecad545174fd6433860b`; `mcp_actions.json` `c3318e6209af835d122023060d99716088003a073db813a21a680c70f2a9f083`.

The capsule checkpoint is tick 578. The single W tap is down sequence 1 at logical tick 829/source frame 838 and up sequence 2 at logical tick 831/source frame 839; both were consumed (down through SDL_PollEvent, up through the runtime input-safety boundary). Source frames are not simulation ticks. Capture/failure boundary is tick 1103. Independent source timeline `root0/mcp-game/1bfd352c-0ba8-42f5-9f93-825be97bb597/evidence/run-1794158738-1/timeline.jsonl` SHA-256 is `fbdd87695a787397ec9158122647d10a9784656ff10bd2c57b769a32d768aaf1`. It has 525/525 required post-simulation coverage points at ticks 579–1103, each with complete schema-v1 projections for ENTITIES, INVENTORY, PLAYABLE_Z, and RNG; the checkpoint boundary at 578 is deliberately not substituted for the first comparable post-simulation point. Reference manifest `root0/mcp-game/1bfd352c-0ba8-42f5-9f93-825be97bb597/reference/manifest.json` SHA-256: `838d67867acf82b272e6fe5faa186eefac15d20968171b392aa83bb88170ec5f`.

Input cleanup reported zero held keys/buttons and zero releases needed. The owned session was stopped; the bridge reported STOPPED/process_alive=false (exit code 1 from the supported forced-stop path), and independent Windows tasklist showed no `barony.exe`. Both MCP configs were restored to disabled settings and byte-compared equal; reloaded status showed game control disabled/unauthorized, test execution disabled/unauthorized, no session/job/process. The source authorization is exhausted. Static `replay_ready=true` is not replay acceptance: a separate replay is not authorized, and production acceptance wiring/reference-manifest compatibility for this newly created source artifact must be confirmed before proposing a future replay. Historical normal replay and Phase 3E remain FAIL; native diagnostic restore remains LIVE PASS; Phase 3F/S6 NOT TESTED.

## Superseding canonical state diagnostics and fresh-reference checkpoint: 2026-11-08

The canonical hash v1 contract is unchanged. Persisted evidence snapshots now add a bounded, versioned `canonical_diagnostics` projection (schema v1) for ENTITIES, INVENTORY, PLAYABLE_Z, and RNG. It preserves deterministic ordering and exact fields used by existing category hashes, including runtime entity/item IDs where currently relevant, parent relationships, all captured entity skills/flags/transform fields, inventory/equipment item fields, Playable-Z feature/floor associations, and RNG seed/buffer/index state. Diagnostic truncation or record caps (128 entities, 128 items, 32 RNG streams, 512 Playable-Z features, 128-byte identity strings) set explicit incompleteness; entity text contents are not exported. These projections explain future differences only when both sides are complete; old historical artifacts remain hash-only or simplified and are not retroactively upgraded.

Phase semantics remain exact: source `checkpoint_boundary` is taken from an already-running populated world when arming; restore `checkpoint_restore` is taken after restore validation and player/map binding but before the first post-restore simulation update; `post_simulation` is captured at the end of `gameLogic()` before outer tick advancement. The immediate restore sample is not comparable to the source boundary. The first intended common comparison point is the exact same-tick `post_simulation` after the first restore update, with entity activation/registration complete. Matching phase/count is necessary but not sufficient; canonical hashes remain authoritative. Historical 43-versus-1 restore-stage counts are explained by lifecycle timing, but the 43-entity post-step hashes and broader 515/515 differences remain unexplained at field level.

Current Windows Release SHA-256: `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`. Steamworks and 15-player support are ON; EOS/PlayFab OFF. The old independent reference pins `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`; no cross-build compatibility contract exists and the production identity gate must reject it. Do not change the pin or downgrade. A new independent source acquisition is READY to propose only as a supervised source-only session; it must capture complete projections at explicitly comparable phases and pin the exact frozen executable/capsule/fixture/reference identities. A later replay requires a separate fresh authorization and the same frozen binary without rebuild.

Verification: Windows Release `barony` and `automatia_evidence_tests` targets build successfully; `automatia_evidence` CTest 1/1 PASS after rebuilding with Release assertions active; Phase 3E evaluator 24/24 PASS; production game-control suite 78/78 PASS. The phase regression uses production evidence capture/serialization but does not execute full native map activation. `git diff --check` passed. The current executable hash is recorded above; build flags, process absence, and config equality were rechecked. No game launch or MCP permission change occurred. Historical normal replay and Phase 3E remain FAIL; native restoration and two-event playback remain LIVE PASS; Phase 3F/S6 NOT TESTED.

## Latest Phase 3E phase-alignment investigation: 2026-11-08

No game was launched and no MCP permission was enabled. Production sampling order is now traced: `automatiaArmBugCapsuleCheckpoint()` captures a live source checkpoint and immediately records `CHECKPOINT_BOUNDARY` before action recording and the next `gameLogic()` step. Replay startup calls `doNewGame(false)`, then `automatiaFinishBugCapsuleRestore()` validates restored timing/RNG/player/map ownership and binding before the first main-loop simulation step. That restore-time snapshot previously reused `CHECKPOINT_BOUNDARY`, although its state projection contained only the registered player entity. The first subsequent `gameLogic()` produces the tick-1124 `POST_SIMULATION` sample with 43 entities. The source has both boundary and post-simulation records at tick1124, with different ordinals.

The 43-entity counts are not proof of equal state. Source and replay post-simulation samples share the same broad sampling boundary, but their exact root and category hashes differ. Preserved state projections expose map/instance, tick, limited player values, entity identity/kind/floor/layer, and category hashes, not complete hashed entity properties, item/inventory values, or RNG seed/buffer/index state. Source and replay map/player projections match; entity, inventory and playable-Z hashes differ, and RNG differs in the broader comparison. Exact field attribution is unavailable.

Correction: restored state is now labeled `CHECKPOINT_RESTORE`, not `CHECKPOINT_BOUNDARY`. The enum documents lifecycle semantics; native evidence tests assert distinct names and that comparing a restore sample against a source boundary fails closed. The evaluator remains exact on tick+phase. Historical artifacts were not relabeled. `POST_SIMULATION` is captured at the end of `gameLogic()` before the tick counter is incremented by the surrounding event-loop step; dispatch and consumption remain separate event records.

Release build succeeded with Steamworks and 15-player support ON, EOS/PlayFab OFF. New executable SHA-256: `ac9ed1a4fcb9ecf0cd6b0910099333167feabd14971412cb62b9735cf5bafc8c`. Original reference pin remains `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`; no evidence-backed cross-build compatibility contract exists, so the corrected production identity gate blocks the candidate. A new independent source recording is required after remaining state/phase semantics are settled, with one frozen executable shared by source and later replay.

Verification: focused Release CTest 1/1 PASS; evaluator 24/24 PASS; identity pre-spawn tests 6/6 PASS; MCP bridge 31 PASS / 1 Windows symlink-privilege SKIP; execution lifecycle 21/21 PASS. Existing full game-control suite previously passed 78/78; this task re-ran the six identity cases. `git diff --check` passed after documentation updates (Git emitted only existing LF-to-CRLF working-copy warnings). Active MCP is read-only, all permissions disabled/unauthorized, no session/job, configs identical, no Barony process. Historical Phase 3E remains FAIL; Phase 3F/S6 NOT TESTED. Readiness BLOCKED; no launch authorization requested.

## Superseding Phase 3E offline identity and baseline investigation: 2026-11-08

No Barony process was launched for this investigation. The production pre-launch gate in `tools/automatia_mcp.py::GameSessions.start()` now validates the pinned capsule/reference compatibility before creating a session root or calling `ProcessTree.spawn()`. It requires the immutable coverage-manifest identity, authentic reference timeline hash, capsule provenance and six component hashes, and candidate executable SHA-256 equal to the pinned reference build. A second executable hash immediately before `spawn()` rejects replacement during fixture/session preparation. The historical mismatch escaped because that production check was absent at the time of the authorized run; the evaluator detected it only after playback. Regression tests prove matching identity reaches the mocked spawn, while mismatched, missing, conflicting, and replaced identity cases are blocked before spawn.

The on-disk candidate remains `ba5803d32b857bd8e3fd01d46031c7504ec5bacfc6833c3c450f91e483685f2f`, while the authentic reference manifest pins `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`. Therefore the current build is correctly blocked for replay against that reference. Do not update the reference manifest to fit the candidate and do not downgrade to the older executable.

Read-only comparison of the preserved source and candidate timelines found 515/515 exact `(tick, phase)` pairs and 515/515 different root hashes, with `hash_version=1` on both. At tick 1124 `checkpoint_boundary`, the reference state projection contains 43 entities, while the candidate boundary projection contains only the player entity. The candidate's immediately following `post_simulation` sample at tick 1124 contains 43 entities, but its runtime identity sequence starts at `runtime:2` where the reference starts at `runtime:1`. The source capture path snapshots while arming a checkpoint in an already-running game; restore finalization snapshots immediately after restore validation, before the following simulation frame. Thus the same phase label does not represent the same fully initialized lifecycle boundary in these artifacts. This explains the first observed divergence as a capture/restore-stage mismatch, but does not alone explain all subsequent differences.

Across all 515 comparisons, `ENTITIES`, `INVENTORY`, and `PLAYABLE_Z` differ at every point; `RNG` differs at 289 points; `MAP`, `PLAYER`, `WORLD`, and `GAMEPLAY_TIMERS` match at every point. The state builder hashes actual entity properties, runtime/persistent IDs and relationships, item fields including item UID, and RNG stream identities. Persisted simplified state files do not expose all those inputs, so inventory/entity field-level attribution is incomplete. The evidence proves genuine differences in canonical hash inputs, not a hash-version mismatch or empty comparator. A runtime UID offset is observed, but whether it is harmless allocation-order variance or a gameplay-relevant restore defect is unresolved. Do not weaken canonical comparison or claim the entire divergence is fixed.

The previously noted contradictory `get_automation_state` values are not evidence of stale or cross-session telemetry. `bridge_terminal.json` belongs to session `c3dc9407-c1c0-4a66-b9f2-fa3cc42e9990`, PID 19928, and its nested gameplay sample carries the same session ID and a fresh UI_READY sample at tick 5580. In native `src/automatia_ui.cpp`, `action_stream_present`, `capsule_identity`, and `native_restore_status` are diagnostic-mode fields; normal mode reports `action_stream_status=NORMAL_REPLAY_MODE`. `playback_queue_activated` is only pending-or-active state and is expected false after terminal completion. The COMPLETE terminal and exact two-event accounting are therefore not contradicted by those diagnostic-only fields. Historical result bytes remain unchanged.

The original reference is not approved for this candidate and cross-build equivalence is not established. A legitimate next strategy is a separately authorized independent source-acquisition session with the intended corrected build: recreate and record the checkpoint/timeline through ordinary gameplay (not by evaluating its own replay output), preserve the new source run, capsule, event timing, executable hash and coverage manifest as a new provenance set, then evaluate a later separately authorized replay against that independent reference. Keep the original capsule, reference, and historical result unchanged. This is not ready for launch authorization: first resolve the checkpoint entity lifecycle/UID and inventory-state differences sufficiently to define the intended comparison contract.

Offline verification complete: evaluator regressions 23/23 PASS; focused production-start identity tests 6/6 PASS; full game-control 78/78 PASS; MCP bridge 31 PASS / 1 Windows symlink-privilege SKIP; MCP execution lifecycle 21/21 PASS; Python compilation and `git diff --check` PASS. Current executable SHA-256 remains `ba5803d32b857bd8e3fd01d46031c7504ec5bacfc6833c3c450f91e483685f2f`; no native runtime sources changed in this investigation. Steamworks and BARONY_SUPER_MULTIPLAYER are ON, EOS/PlayFab OFF. Original capsule six component hashes, room fixture `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`, and independent timeline `8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8` remain verified and unmodified. Active MCP is read-only; all permissions disabled/unauthorized, no session/job, configs byte-identical, no Barony process.

Disposition: historical normal replay remains **FAIL** (native restore PASS, MCP playback COMPLETE 2/2, reference comparison 515/515 DIVERGED); its immutable result and session manifest remain preserved. Native diagnostic restoration remains LIVE PASS. Phase 3E overall **FAIL**, Phase 3F and S6 **NOT TESTED**. Current replay readiness **BLOCKED** by the reference executable mismatch and unresolved real state divergence. No launch authorization is in force and none is requested.

## Offline performance audit checkpoint: 2026-11-08

The performance investigation found no replay-specific FPS or simulation throttle. The standard frame limiter/VSync remain in effect. The fixed-step loop removes whole elapsed steps before applying the five-step default catch-up cap, so excess whole steps can be discarded after a sufficiently long stall; at 1x a 50 ms frame interval is two 20 ms steps and does not itself exceed the cap. This policy was not changed. MCP input polling is nonblocking with respect to absent pipe data; screenshot GL readback/encoding and synchronous Automatia evidence snapshot/hash/serialization/file writes are plausible sources of frame-time spikes, but existing session evidence does not measure FPS/frame time or establish causation.

Opt-in bounded metrics (`--automatia-performance-metrics`, disabled by default) now report actual present intervals, FPS/frame-time percentiles, simulation TPS, catch-up/drop counts, accumulator backlog, snapshot/hash/JSON/write durations, event append, swap-call wall time, and screenshot readback/encoding. Samples are capped at 4,096 per ten-second window; summaries are periodic and disclose sample completeness. The existing catch-up policy is factored into a production helper with offline coverage, and duplicate event JSON serialization was removed without changing serialized bytes or replay timing.

Verification: Windows Release `barony`, `automatia_performance_tests`, and `automatia_evidence_tests` built successfully; focused Release CTest 2/2 PASS; evaluator 20/20 PASS; `git diff --check` PASS. Executable SHA-256 `ba5803d32b857bd8e3fd01d46031c7504ec5bacfc6833c3c450f91e483685f2f`; Steamworks/15-player ON, EOS/PlayFab OFF. No launch or permission change occurred. Detailed findings and a controlled, fresh-authorization-only comparison proposal are in `docs/AUTOMATIA_PERFORMANCE_TIMING_AUDIT.md`.

This checkpoint does not alter acceptance history or resolve the separate Phase 3E executable-identity mismatch and 515-point baseline-state divergence. Normal replay remains FAIL, native diagnostic restoration LIVE PASS, Phase 3F and S6 NOT TESTED. No live performance cause is established.

## Superseding live checkpoint: 2026-11-08, one normal replay evaluated FAIL

Exactly one normal replay was executed under the fresh, single-launch user authorization. Session `c3dc9407-c1c0-4a66-b9f2-fa3cc42e9990`, PID `19928`, used the explicitly approved Release executable SHA-256 `ae64d0926fae78669c5f8636070a0ac8e51f1b65c1f4c901cfd76f3c979bb872`. Native `bug_capsule_restore` returned PASS through checkpoint tick 1124 and capture/failure tick 1637; the recording room activated, UI_READY and fresh positive focus were observed, and the local player was alive. Action sequence 1 W-down and sequence 2 W-up were each queued, dispatched, and consumed at their exact logical ticks 1396 and 1397. MCP playback terminal was COMPLETE at tick 1397 with 2/2 dispatches, 2/2 consumptions, zero held keys/buttons, and zero pending releases. Source frame indices 1580/1582 remain distinct from logical ticks.

The sole authoritative evaluator `tools/automatia_phase3e_acceptance.py` returned **FAIL**, not PASS. It compared all 515 required reference points and found **515/515 divergences**, earliest at tick 1124 / `checkpoint_boundary`, latest at tick 1637 / `post_simulation`. Reasons are `EXECUTABLE_IDENTITY_MISMATCH` and `STATE_DIVERGENCE`. The candidate hash was the authorized `ae64…`; however, the pinned coverage manifest `tests/fixtures/phase3e_reference_coverage.json` still specifies approved executable SHA-256 `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`. This identity mismatch should have been detected as a prelaunch blocker by comparing the manifest pin with the candidate hash; that preflight gate was missed. The evaluator caught it, and this reference/build identity incompatibility must not be “fixed” by rewriting the preserved reference manifest or replay evidence. It may explain incompatibility but is not asserted as the sole cause of every state divergence.

The immutable session result is `root0/mcp-game/c3dc9407-c1c0-4a66-b9f2-fa3cc42e9990/phase3e_acceptance.json`, SHA-256 `c374ace863f36743a06598f1e4abda9c500b4fae7740a87b58127b81fd8c4cd4`; canonical manifest `root0/mcp-game/c3dc9407-c1c0-4a66-b9f2-fa3cc42e9990/phase3e_session_manifest.json`, SHA-256 `c122e339190b9bc43013dbe9dbc7bf5fa70ab51458f1ccce21f551304e96e203`. Evaluator reported 515/515 reference coverage, no missing manifest roles, and no native stdout protocol errors. Independently, sampled `get_game_state` telemetry reported `native_restore_status=NOT_STARTED`, `action_stream_present=false`, and `playback_queue_activated=false` despite the native runner and automation timeline reporting restoration and replay completion. Preserve this telemetry inconsistency for offline investigation; it does not override the evaluator FAIL.

Cleanup: the owned process was stopped, process absence was verified independently with Windows `tasklist`, no session/job remained after reloading the active MCP connection, and `.mcp.json`/`.jcode/mcp.json` were restored byte-identical to their disabled defaults. Game-control and test-execution enabled/authorized flags are all false. Stop receipt recorded exit code 1 while confirming `STOPPED` and `process_alive=false`; release reported zero inputs. The authorization is exhausted. **Do not launch or request another run under this grant.** Native diagnostic restoration remains LIVE PASS; full Phase 3E remains FAIL; Phase 3F and S6 remain NOT TESTED.

## Superseding preflight checkpoint: 2026-11-08, READY to request one supervised replay

The fresh offline preflight passed. The candidate `build-codex-master-steam-p3b/Release/barony.exe` SHA-256 is `ae64d0926fae78669c5f8636070a0ac8e51f1b65c1f4c901cfd76f3c979bb872`; Release cache confirms Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS OFF, PlayFab OFF. Licensed Steam data directory exists. The active Automatia MCP connection was reloaded from the identical `.mcp.json`/`.jcode/mcp.json` source path, and its read-only status reports game control disabled/unauthorized, no active session, test execution disabled/unauthorized, zero active jobs, and no process launched. Independent Windows process listing found no `barony.exe`.

The exact preserved capsule was inspected read-only: all required components present, checkpoint and action stream valid, static restore preflight true, `replay_ready=true`; native restore is not pre-asserted. The six pinned component hashes match `supervised_recording_observation.json`: character `2804b25f984c3896eb1650942b7d70852b67ad4b241fef79a7c8b2f920fdcd23`, checkpoint `1ed94c50a57c50434aebe4701d18e0de004ed29c6fb3eaddc9e44eca1e9b4fd2`, diagnostics `89cf5ee17eb07f403b1362f10a560025325ac1f5b46fa9909a263e0fa67e6429`, manifest `620f193cc3085b340846636d9e51dac6a60ba669cc4dcdae891819a479c8f06f`, actions `e0f293590d4154b042c903f2101e53410a5528bd14e34da6ee96b29387a61c30`, replay `ab9e06e9fa7eb31beb5063597f45b20659944bbc45f896f94adf7559a22868ea`. Room fixture SHA-256 remains `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. Independent reference timeline SHA-256 remains `8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8`; the authentic 515-point coverage regression passed. No reference or capsule artifact was regenerated or modified.

The active bridge source contains the nested owned-run evidence resolver, bounded SDL poll-drain playback terminal boundary, and corrected terminal JSON object; the active connection was reloaded from that workspace and MCP status read successfully. Production workflow tests still cover evaluator invocation, authoritative result persistence/response identity, full reference coverage, event accounting, and fail-closed cleanup. The supported launch schema has `startup_timeout_seconds` and `active_session_timeout_seconds`; the legacy `timeout_seconds` alias exists but must be omitted, as must optional null arguments. Intended values are 180 and 600 seconds.

To address the previous CTest coverage gap, a nondestructive build of only the 26 missing registered Release test targets succeeded. CTest command audit showed the only test that launches Barony is disabled (`playable_z_runtime_characterization`). The full Release suite then completed **34/34 PASS, 1 DISABLED, 0 failures**. Automatia evaluator 20/20, MCP bridge 32 PASS/1 platform SKIP, MCP execution lifecycle 21/21, game-control 72/72 also passed in the immediately preceding offline verification; `git diff --check` passes. The test-target build did not change the candidate executable hash, rechecked as above.

**Disposition:** preflight is **READY to request fresh authorization**, not authorization to launch. No game was launched and no permission was enabled. The previous live run remains playback FAILED with its immutable authoritative result INCOMPLETE. Native diagnostic restoration remains LIVE PASS; Phase 3E remains FAIL; Phase 3F and S6 remain NOT TESTED. The next action is to obtain new explicit one-launch authorization and desktop availability confirmation. Do not launch before that confirmation.

## Superseding offline checkpoint: 2026-11-08, replay finalization defects corrected

After the sole authorized replay (session `774f41b0-184d-45ca-a78b-6f9c8017a6d5`) ended with MCP playback `FAILED` and evaluator `INCOMPLETE`, offline tracing found that native `Controller::begin` writes to a unique `run-*` child under the session evidence root, but the bridge finalizer supplied root-level native paths. The finalizer now resolves only the unique direct `run-*` child of the currently owned session, checks path containment/symlink safety and matching run metadata/result IDs, and binds its queued action-stream record to the current owned session and the exact capsule action-stream session. It never searches other sessions or manufactures evidence; missing/corrupt/foreign artifacts remain non-PASS.

Playback terminal evaluation previously occurred as the action stream reached its end in `doFrames`, before the next `handleEvents` call could poll the final SDL event. The terminal check now runs at one bounded event-poll drain boundary after SDL polling and before simulation updates. It requires the expected dispatch/consumption acknowledgments and clean held/pending-release state there; absence remains failure, cancellation remains distinct, no missed tick is shifted, and later telemetry cannot reverse a committed failure. This establishes the ordering fix in offline production-path tests, not in a new live run.

The malformed native stdout record was caused by constructing the terminal JSON as an array containing the terminal object. It is now emitted as one object. The evaluator's bounded parser preserves malformed-record line/length/base64 evidence, continues parsing independent valid records, and marks protocol evidence incomplete. Evidence files are evaluated independently so an established playback `FAILED`/`CANCELLED` contradiction yields `FAIL / PLAYBACK_FAILED` even when native evidence is also missing; missing evidence reasons are retained. The historical attempt remains untouched and remains `INCOMPLETE`, with playback `FAILED`.

Verification on 2026-11-08: Windows Release `barony.exe` built successfully; SHA-256 `ae64d0926fae78669c5f8636070a0ac8e51f1b65c1f4c901cfd76f3c979bb872`. `STEAMWORKS=ON`, `BARONY_SUPER_MULTIPLAYER=ON` (15 slots/14 remotes), `EOS=OFF`, `PLAYFAB=OFF`. Release CTest `automatia_ui`: 1/1 PASS. Evaluator 20/20 PASS; MCP bridge 32 PASS, 1 platform SKIP, 0 FAIL; mocked execution lifecycle 21/21 PASS; game-control finalizer/orchestration 72/72 PASS. `git diff --check` passed. Full registered Release CTest limitation remains 8 PASS, 26 Not Run (missing built executables), 1 disabled, exit 8. `.mcp.json` and `.jcode/mcp.json` compare identical and fail closed by default; Windows process query found no `barony.exe`. No game was launched and no permissions were enabled. The code change cannot retroactively alter the prior result.

**Disposition:** native diagnostic restoration remains LIVE PASS; latest normal replay playback remains FAILED and its sole authoritative evaluator result remains INCOMPLETE; Phase 3E overall remains FAIL; Phase 3F and S6 remain NOT TESTED. New candidate live output and deterministic replay remain unverified. No new launch authorization is requested or in force. Preserve the reference timeline (`8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8`, 515 points), fixture (`254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`), capsule and historical result unchanged.

## Superseding live checkpoint: 2026-11-08, one normal replay completed

Exactly one supervised normal replay was launched under the user's single-run authorization. The approved executable hash was `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`; Steamworks and 15-player support were ON, EOS/PlayFab OFF. The original capsule, all six component hashes, independent reference timeline (`8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8`, 515 required points), and recording-room fixture (`254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`) passed preflight integrity checks.

Live evidence: native runner result was PASS for `bug_capsule_restore` (checkpoint tick1124 through logical tail1637); room `automatia_recording_room_v1.lmp`, genuine UI_READY, fresh positive focus, and a living local player were observed. Action sequence 1 W-down dispatched and consumed at tick1396; sequence 2 W-up dispatched and consumed at tick1397. However, MCP playback terminal was `FAILED` at tick1397 with dispatched=2, consumed=1, and pending_release=1 at that terminal observation. Later passive telemetry showed both consumption records and zero held keys, but does not erase the failed terminal or its pending release. The native timeline has 540 rows and was written beneath `evidence/run-1794105821-1/`.

The single persisted authoritative evaluator result is **INCOMPLETE**, not PASS. It reports `EVIDENCE_INCOMPLETE`: production finalized against the evidence-root timeline/result paths, while the actual native outputs were nested in `run-1794105821-1`; the stdout evidence also contains a malformed protocol record at line 659. No state-reference comparison was completed by the evaluator. Result artifact `root0/mcp-game/774f41b0-184d-45ca-a78b-6f9c8017a6d5/phase3e_acceptance.json`, SHA-256 `71f09c57791c0d0bd40f9958b3ab077689f97682673ede34de3674de73436432`; manifest artifact `root0/mcp-game/774f41b0-184d-45ca-a78b-6f9c8017a6d5/phase3e_session_manifest.json`. Preserve this one verdict, do not rerun/publish a competing verdict for this session, and do not reinterpret it as acceptance. Session `774f41b0-184d-45ca-a78b-6f9c8017a6d5`, owned PID 20680, was stopped with exit code 1 and process_alive=false. Independent Windows process check found no `barony.exe`; no session/job remains. Both MCP configurations were restored byte-identically to disabled defaults and the active connection reloaded with game control and test execution disabled/unauthorized.

**Disposition:** native restoration is observed live success; candidate deterministic replay is not accepted; Phase 3E remains **FAIL**; Phase 3F and S6 remain **NOT TESTED**. Full Release CTest limitation remains 8 passed, 26 Not Run, 1 disabled (exit 8). Exactly one launch occurred. No further launch is authorized. Offline follow-up should fix finalizer discovery of nested native evidence, preserve malformed stdout as an explicit evidence error, and add a production-path regression for timestamped evidence subdirectories. Do not change this session's result artifact or treat later consumption telemetry as successful playback.

## Authoritative checkpoint: 2026-11-08, MCP replay acceptance integrated offline

The P0 handoff blocker is corrected. Normal capsule replay sessions now flow through the one authoritative `tools/automatia_phase3e_acceptance.py` evaluator from the production MCP game-session lifecycle. Explicit stop and asynchronous watchdog/error/shutdown cleanup converge on one locked finalizer after owned-process cleanup, stdout reader completion, and a bridge terminal receipt. Diagnostic restore mode is excluded. Native evidence filenames were checked against production `src/automatia_evidence.cpp`: `timeline.jsonl` and `result.json`; MCP protocol output remains in `logs/automation.jsonl`.

Each session has a unique evidence directory and canonical `phase3e_session_manifest.json` with explicit provenance and SHA-256 references for the executable, six capsule components, staged room fixture, independent 515-point source reference/coverage manifest, native result, timeline, bridge terminal receipt, and stdout. Missing evidence is not defaulted. The evaluator produces the only PASS/FAIL/INCOMPLETE decision. A complete result is fsynced to a temporary file and exclusively published without replacing prior evidence; the MCP stop response returns that same persisted status, bounded reason detail, evidence ID/path, and result SHA-256. Evaluator/receipt/persistence errors produce INCOMPLETE and cannot become PASS; collisions preserve existing files.

Offline verification: evaluator 20/20 PASS; production MCP game-control suite 72/72 PASS, including a complete positive session handoff and 21 fail-closed scenario subtests (including receipt failure); MCP bridge 32 PASS, 1 platform SKIP, 0 FAIL; execution lifecycle 21/21 PASS. Full registered Release CTest command returned 8 because the build tree lacks 26 registered Release test executables: 8 passed, 26 Not Run, 1 disabled. The 6 focused Automatia native tests among the available tests passed. No native source changed in this integration; no game was launched. Python compile and `git diff --check` pass. Test fixtures replace only the external game/process boundary, so the real native process output is not newly proven by this offline run.

Current recorded candidate executable rechecked 2026-11-08 at SHA-256 `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`; Steamworks and `BARONY_SUPER_MULTIPLAYER` (15 slots/14 remotes) ON, EOS/PlayFab OFF. Authentic reference SHA-256 is `8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8` (515/515); room fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. The MCP response includes artifact-scoped `manifest_evidence_id` and `result_evidence_id` plus the persisted result hash. Original capsule hashes remain pinned and must be rechecked before any future run. No launch authorization is in force. Normal replay is READY ONLY for one newly authorized supervised acceptance attempt, not accepted; native diagnostic restore remains LIVE PASS; Phase 3E remains FAIL; Phase 3F and S6 remain NOT TESTED, including S6 focus-loss rejection.

## Authoritative offline acceptance update: 2026-11-07 (supersedes earlier readiness blocker)

The P0 fail-closed replay acceptance implementation is now in place. `tools/automatia_phase3e_acceptance.py` reconciles capsule integrity, authentic source reference coverage, native result/timeline, UI_READY/focus, MCP queue/start/dispatch/SDL consumption, exact event identity/ticks/order, successful MCP playback terminal, clean release state, and owned-session cleanup. Any missing evidence is `INCOMPLETE`; contradictions or explicit failure are `FAIL`. It writes result files exclusively and will not overwrite prior evidence. The native phase comparator also rejects missing and duplicate mandatory `(tick, phase)` samples.

An authentic source timeline is preserved at `automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/evidence/run-1793922719-1/timeline.jsonl`, SHA-256 `8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8`. The pinned coverage manifest requires 515 exact phase points (checkpoint boundary tick1124 plus post-simulation ticks1124–1637 as defined) and authentic consumed-action records. The W events remain sequence1 tick1396/frame1580 and sequence2 tick1397/frame1582; frame indices are source frames, never simulation ticks. The manifest pins source run/session/build, capsule action bytes, timing/consumption contract, and timeline hash. Original capsule and fixture bytes remain unchanged.

Verification: end-to-end evaluator 20/20 PASS including a complete synthetic positive case and negative cases; authentic-source capsule/coverage test confirms all 515 reference points. Release CTests `automatia_replay`, `automatia_evidence`, `automatia_ui` 3/3 PASS. Python MCP bridge 32 PASS/1 SKIP (Windows symlink privilege), execution lifecycle 21/21 PASS, game-control 69/69 PASS. Release executable SHA-256 `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`; Steamworks ON, BARONY_SUPER_MULTIPLAYER ON (15 player slots), EOS/PlayFab OFF.

No Barony process was launched. Active read-only MCP status and Windows process check show no owned session/job/process; both MCP configs remain identical with game control/test execution disabled and unauthorized. This implementation does not turn existing diagnostic restoration into replay acceptance: native diagnostic restore remains LIVE PASS; normal deterministic replay remains NOT YET ACCEPTED; Phase3E overall remains FAIL; Phase3F and S6 remain NOT TESTED, including S6 focus-loss input rejection. The authentic reference is now available, but candidate live replay evidence does not yet exist. Do not request or use launch authorization until separately initiated and explicitly approved.

## Latest checkpoint: 2026-11-07, normal replay readiness audit (offline)

**No game was launched.** The last live milestone remains diagnostic restore `RESTORED`/`UI_READY` with a living player and playback intentionally inactive. Full deterministic replay remains **NOT YET VERIFIED**; Phase 3E remains **FAIL**; Phase 3F and S6 remain **NOT TESTED**.

The current candidate `build-codex-master-steam-p3b/Release/barony.exe` rehashes to `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`. Cache and active status confirm Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS/PlayFab OFF. The six original capsule component hashes and fixture hash were recomputed and match the preserved values; capsule metadata remains checkpoint tick1124, W-down sequence1 tick1396, W-up sequence2 tick1397, capture/failure tick1637. Both MCP configs are byte-identical and disabled; active read-only status has no owned session/job/process, and Windows tasklist has no Barony process.

Source audit confirms native restoration and validation precede activation of normal capsule replay. MCP action-stream queueing can occur after restore, but playback starts only after UI_READY plus fresh positive focus. The scheduler is simulation-tick based: an event is emitted only at its recorded tick, a missed tick fails/cancels rather than shifting or bunching, and each dispatch is correlated to its later SDL consumption by sequence, key, and expected tick. Focus loss and dispatch failures cancel playback and attempt releases while retaining failed cleanup state. This is not an unconditional release guarantee under SDL push failure or process failure; acceptance must verify all held-input/cleanup state is clear and the release/consumption records are complete.

**Replay is not ready for launch.** Two acceptance gaps were confirmed offline. First, phase-aligned `compareReference()` silently returns if the current `(tick, phase)` has no reference sample; evidence tests explicitly show a checkpoint-restore sample missing from the reference phase can leave status PASS. The capsule bridge launch does not provide a reference timeline, so Phase 3E cannot currently establish recorded-versus-replayed state equivalence from that path. Second, a cancelled/incomplete MCP action stream is recorded but the native result can still become PASS when the separate logical replay reaches its tail; no existing end-to-end acceptance validator was found that requires both exact action events dispatched and consumed at ticks1396/1397 plus clean release before accepting. Therefore native runner PASS or replay-tail completion alone is insufficient. Do not request launch authorization until a validated acceptance check requires complete phase-matched state evidence, exact dispatch/consumption, playback completion, and clean input cleanup, with missing evidence classified INCOMPLETE/FAIL.

Focused offline Release CTests `automatia_replay`, `automatia_evidence`, and `automatia_ui` pass 3/3 (`ctest -C Release`). Their production code confirms the scheduler/focus/cancellation gates but the evidence test currently exposes the missing-reference PASS gap. The first CTest invocation omitted multi-config `-C Release` and reported Not Run; corrected invocation passed. `git diff --check` passes with existing line-ending notices. No source/runtime changes were made in this readiness audit. **Launch authorization boundary: not reached because readiness is blocked; no new authorization is requested.**

## Latest checkpoint: 2026-11-07, supervised diagnostic restore verified

Exactly one freshly authorized supervised diagnostic restore ran with `build-codex-master-steam-p3b/Release/barony.exe`, SHA-256 `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`, session `fc83e33a-e0cd-4df3-94b3-700327c5a152`, PID 15728. Preflight reconfirmed Steamworks and 15-player support ON, EOS/PlayFab OFF, all six original capsule component hashes unchanged, and recording-room fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`.

The capsule restored successfully: evidence records `native_restore_status=RESTORED`, `diagnostic_restore_mode=true`, checkpoint/world/player validation complete, and `UI_READY`. The expected recording room `automatia_recording_room_v1.lmp` was active; passive game-state telemetry reported local player slot 0 alive at level 0 with valid health and zero velocity. This verifies the native restore correction in one diagnostic run. The bridge did not expose a raw entity pointer or list-membership address, so no pointer value is claimed. The evidence stream also did not expose numerical pending-deletion queue depth or detailed entity-lifecycle records. Successful restore indicates the restore path did not hit the strict pending-deletion blocker, but does not quantify the queue.

Playback suppression was confirmed live: action stream present and `INTENTIONALLY_INACTIVE`, playback queue not activated, replay-origin dispatch 0 and consumption 0, keyboard/mouse controls disabled, and no game input tool was called. UI_READY telemetry was sampled at simulation tick 1607 after checkpoint tick 1124; no replay events were dispatched or consumed. This was diagnostic restore only, not replay acceptance.

The owned process was stopped with the supported cleanup tool (`process_alive=false`). The stop response recorded exit code 1 after the supervisor stop; the native restore result had already been captured as `RESTORED`, so that exit code is not evidence of restore failure. Independent Windows process listing was empty. Both MCP configs were restored to their saved contents and reloaded; active status confirms game control and test execution disabled/unauthorized, with no session or jobs. Evidence: `root0/mcp-game/fc83e33a-e0cd-4df3-94b3-700327c5a152/evidence/run-1794080818-1/`, especially `logs/automation.jsonl`, `metadata.json`, and `screenshots/tick_000000001124_checkpoint_restored.png`.

Phase 3E remains **FAIL** pending the separately required deterministic replay acceptance. Phase 3F and S6 remain **NOT TESTED**. This one-launch authorization is exhausted. No further launch is authorized without fresh explicit approval.

## Corrected restore diagnostic preflight: 2026-11-07

Reverified Release executable SHA-256 `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`. Active Automatia status reports Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON, EOS/PlayFab OFF, and runner maximum 15 player slots/14 remote clients. Approved licensed data path exists at `C:\Program Files (x86)\Steam\steamapps\common\Barony`.

The preserved capsule `root0/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/bug-capsules/recording_retry_20261105_2352/manifest.json` inspects as `static_restore_preflight=true`, `replay_ready=true`, with valid checkpoint/action stream and required components. Independently recomputed hashes match all six recorded originals: character `2804b25f984c3896eb1650942b7d70852b67ad4b241fef79a7c8b2f920fdcd23`; checkpoint `1ed94c50a57c50434aebe4701d18e0de004ed29c6fb3eaddc9e44eca1e9b4fd2`; diagnostics `89cf5ee17eb07f403b1362f10a560025325ac1f5b46fa9909a263e0fa67e6429`; manifest `620f193cc3085b340846636d9e51dac6a60ba669cc4dcdae891819a479c8f06f`; mcp_actions `e0f293590d4154b042c903f2101e53410a5528bd14e34da6ee96b29387a61c30`; replay `ab9e06e9fa7eb31beb5063597f45b20659944bbc45f896f94adf7559a22868ea`. Generated room fixture hash remains `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`.

Source preflight confirms diagnostic mode is set before capsule path handling/restoration; action stream queueing and playback activation reject diagnostic mode; replay event dispatch is gated and diagnostic counters track dispatch/consumption. This is a source/config preflight, not live restoration proof. `.mcp.json` and `.jcode/mcp.json` compare identical; read-only active status says game control false/unauthorized, test execution false/unauthorized, no session/job. Windows tasklist finds no `barony.exe`. The safe timeout fields are `startup_timeout_seconds=180` and `active_session_timeout_seconds=600`; omit legacy `timeout_seconds` and null optional fields.

No launch is authorized by this preflight. Ask for fresh exact one-launch approval and current desktop confirmation before any configuration change or process creation. Phase 3E remains **FAIL**; Phase 3F/S6 remain **NOT TESTED**.

## Latest checkpoint: 2026-11-07, offline player/map restore correction verified

Source flow confirms the map-activation invariant: `WorldState::activate()` rebinds the active `Player::entity` from the selected `MapInstance::playerEntities` registry and intentionally sets it null when the active map has no entry. Capsule restoration stages the player in the saved recording-room instance, while `doNewGame()` may restore/reactivate the bootstrap foreground map before final capsule validation. The preserved checkpoint velocity is valid, and the earlier successful placement log proves player/entity existed at placement. This makes loss of the active pointer during foreground-map reactivation the strongest source-supported explanation, but the prior live combined error did not identify its exact failing operand, so this remains not live-confirmed.

A narrow capsule-finalization correction now validates velocity, Player presence, map association, loaded map instance, registered player entity, and list ownership separately. When needed it reactivates the exact saved player-map instance only if the strict pending-deletion queue is empty, then rebinds only the exact registry entity after confirming pointer membership in that instance's entity/creature lists. No stale pointer is dereferenced for ownership checking. `WorldState::activate()` now uses a shared production binding helper; normal map switching semantics remain unchanged. The detached-map guard remains strict.

Windows Release rebuild succeeded; executable SHA-256 `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`. Cache confirms Steamworks ON, BARONY_SUPER_MULTIPLAYER ON, EOS/PlayFab OFF; build output retains 15-player support. Focused CTests `automatia_restore_lifecycle` and `automatia_entity_deletion_lifecycle` passed 2/2; game-control Python regressions passed 69/69; `git diff --check` passed. A native binding/ownership regression exercises the exact production helper used by activation with real Entity/list ownership, but does not invoke the full engine-bound `WorldState::activate()` or full Bug Capsule startup. The no-launch boundary is preserved. Capsule, fixture, saves, assets, and prior evidence were not edited. Phase 3E remains **FAIL**; Phase 3F/S6 remain **NOT TESTED**.

Next: exactly one supervised diagnostic restore may be proposed to determine whether the narrow correction resolves native restore and to record which granular predicate previously failed. It requires fresh explicit authorization and desktop confirmation. No launch is authorized now.


## Latest checkpoint: 2026-11-07, ownership-gated Entity deletion fix verified in one diagnostic startup

Exactly one freshly authorized diagnostic restore ran with executable SHA-256 `79dfdb7222304848d2d7e972f7cd4215f4e659c397d9d3c8704ecca8ce973940`, session `9f329c08-9f5d-40bc-8744-c4b9dc1845a3`, PID16156. At all recorded initialization, world-clear, persistent-reset, capsule-bootstrap, and map-bootstrap-complete boundaries, pending deletion markers and total queued markers remained 0. The prior 3,554-marker pre-bootstrap backlog did not recur in this run. This is one live observation, not proof that every historical marker had the same origin.

At shutdown-before-drain, 123 list-attached entities from `start.lmp#world` were pending (first transition 0→1, owner `map-entities`); shutdown drained all 123. The event's operation tag still read `detached-map-restore` and phase `unclassified`, so the exact producer boundary is not established. Fingerprint capture was zero for this later transition. The recording room loaded and map bootstrap completed, but native capsule validation failed with `capsule player velocity or restored entity is invalid`; no UI_READY or valid living local-player acceptance was established. Strict detached-map guard remains unchanged.

Diagnostic mode was active. The saved action stream was present but `INTENTIONALLY_INACTIVE`; playback queue remained false; replay-origin dispatched=0 and consumed=0. No gameplay input was sent. Supported owned stop returned process_alive=false, exit code0; Windows process inspection found no Barony. Both MCP configs restored byte-identically and active status confirms game control and test execution disabled/unauthorized, no session/job. Capsule six component hashes and generated fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608` remain unchanged. Focused CTest1/1 and prior production lifecycle regression remain the offline evidence; no new build or gameplay acceptance was performed. Phase3E remains **FAIL**; Phase3F/S6 **NOT TESTED**. This one-launch authorization is exhausted.

Evidence root: `root0/mcp-game/9f329c08-9f5d-40bc-8744-c4b9dc1845a3`; local `automatia-tests/results/mcp-game/9f329c08-9f5d-40bc-8744-c4b9dc1845a3/stdout.log`, `log.txt`, and archived `logfiles/log_20261106_222858.txt`.

### Offline analysis of the independent player validation failure

Checkpoint velocity is a valid three-number array `[0.0, 0.0, 0.0]`. The player-placement success log is emitted only when player/entity pointers are non-null. Source flow then restores the initially saved foreground map after placing the player into the capsule recording-room instance. `WorldState::activate()` replaces the active player's entity pointer from that selected map's `playerEntities` registry, or sets it null when that map has no entry. The final capsule validation runs after `doNewGame()` and checks both velocity shape and the player entity pointer. This makes foreground-map reactivation nulling the temporarily restored pointer a strong source-level hypothesis, not a confirmed runtime operand: the live error combines both predicates and did not record pointer/map identity at validation.

No runtime correction was made. Next offline work should test the real cross-map player registration/activation sequence and improve validation diagnostics to identify each failed predicate and active/player instance. The separate 123 shutdown queue remains unattributed because its event retained stale `detached-map-restore` / `unclassified` labels. No further launch is authorized. Phase3E remains **FAIL**; Phase3F/S6 remain **NOT TESTED**.

## Latest checkpoint: 2026-11-07, ownership-gated tombstone correction verified offline

The one authorized diagnostic (session `9c4b19c5-d90a-4618-9cff-e5f4a794d79c`, PID23680) preserved complete structured output. 3,554 entries at the first clear boundary were captured into six stack groups. Exact matching private PDB resolves the varying stack frames to `initGameDatafiles()` source locations `src/init_game.cpp:120`, :121, and :123, with counts 2,590/423/541. Source inspection found that `Compendium_t::readModelLimbsFromFile()` constructs `Entity(-1, 0, nullptr, nullptr)` values inside vectors, while `Entity::~Entity()` previously unconditionally queued every destroyed `this` address. A null list creates no ownership node; temporary destruction/vector relocation/destruction therefore put non-list-owned tombstones in the global deferred queue. This is the supported producer class. The exact per-group model-reader assignment and normal-startup behavior are not independently live-verified.

Narrow correction in `src/entity_deletion.cpp`: queue/capture only if `mynode != nullptr`. Detached values constructed with null entity lists do not create tombstones; list-attached Entity removals retain deferred queue behavior. Strict detached-map guard unchanged; no bulk queue clearing. Production-linked regression repeats the exact vector insertion pattern 3,554 times and confirms no pending marker growth. Existing linked entity, detached teardown, and drain tests pass.

Windows Release build succeeded. New executable SHA-256 `79dfdb7222304848d2d7e972f7cd4215f4e659c397d9d3c8704ecca8ce973940`; Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS/PlayFab OFF. Focused CTest1/1 and direct native executable pass; Python game-control69/69, MCP32 passed (one Windows symlink skip), execution21/21. All six capsule component hashes and recording-room fixture hash rechecked unchanged. Corrected executable was not launched. Prior diagnostic failed before UI_READY; action stream inactive, queue activation false, dispatch/consume zero. Owned process/session stopped; tasklist empty. Both MCP files restored identical; active status has game-control/test-execution disabled and unauthorized, no session/job. No further launch authorization. Phase3E **FAIL**; Phase3F/S6 **NOT TESTED**.

## Latest checkpoint: 2026-11-07, supervised diagnostic captured and symbolicated

Exactly one freshly authorized diagnostic restore startup ran, session `9c4b19c5-d90a-4618-9cff-e5f4a794d79c`, PID 23680, pinned executable SHA-256 `c4fcccc647a58f8432a45648d59f98167246635571172fa9ed419d1b95ff238e`. Native restore failed before UI_READY with `capsule player velocity or restored entity is invalid`; diagnostic mode was active, action stream remained intentionally inactive, playback queue false, replay-origin dispatch/consume both zero. This does not pass Phase 3E.

The actual stdout and archived native log contain all 12 structured reports with complete record sequences. At the first clear boundary, pending=3,554; fingerprints captured=3,554, capture overflow=0, six groups, while metadata samples were capped at16 (3,538 sample overflows). Matching private PDB symbolication maps the varying frames to `initGameDatafiles()` source locations `src/init_game.cpp:120` (`readModelLimbsFromFile("monster")`), :121 (`readModelLimbsFromFile("world")`), and :123 (`MainMenuBanners_t::readFromFile()`). Counts by location are 2,590, 423, and 541 respectively when combining the two stack variants. This narrows initialization contexts but does not prove the internal destruction operation or list ownership. The `WorldState::clear` and persistent reset boundaries retained 3,554; detached-map guard refused activation; restore teardown added123; shutdown drained3,677. No cleanup correction is justified.

Evidence: session root `root0/mcp-game/9c4b19c5-d90a-4618-9cff-e5f4a794d79c`, local stdout `automatia-tests/results/mcp-game/9c4b19c5-d90a-4618-9cff-e5f4a794d79c/stdout.log`, archived native log `logfiles/log_20261106_213937.txt`. Supported stop targeted only the owned session; tasklist confirms no Barony process. Both MCP configs now match the saved disabled state and active status confirms all control/execution flags false, zero active jobs/session. Authorization consumed, no further launch authorized. Phase 3E **FAIL**; Phase 3F and S6 **NOT TESTED**.

## Latest checkpoint: 2026-11-07, one supervised diagnostic completed; backlog contexts symbolicated

Session `9c4b19c5-d90a-4618-9cff-e5f4a794d79c` (PID23680) was the one freshly authorized launch, using the exact approved executable. Diagnostic restore failed before UI_READY with `capsule player velocity or restored entity is invalid`. Playback was explicitly inactive, queue false, dispatch=0 and consume=0. No inputs were sent.

The stdout and archived log preserve every record in reports 1–12 completely. The first clear boundary had3,554 markers; all3,554 fingerprints captured, zero capture overflow; metadata sampling was limited to16 with3,538 overflows. Six exact stack groups resolve via matching PDB to three varying `initGameDatafiles()` locations: line120 `readModelLimbsFromFile("monster")` (2,590 combined), line121 `readModelLimbsFromFile("world")` (423), and line123 `MainMenuBanners_t::readFromFile()` (541). This is reliable call-stack context, not yet proof of the internal destructor-triggering operation or entity-list ownership. World clear and persistent reset retained3,554; strict detached-map guard refused restoration; failed restore teardown added123; shutdown drained3,677. Do not clear the queue or weaken guard.

Evidence session ID: `root0/mcp-game/9c4b19c5-d90a-4618-9cff-e5f4a794d79c`; stdout/logfile paths in the Phase 3E report. Supported stop completed; tasklist empty. Both MCP configs restored identically; reloaded status: game-control false/false, execution false/false, no session/jobs. No further launch authorized. Phase 3E **FAIL**, Phase 3F/S6 **NOT TESTED**.

## Latest checkpoint: 2026-11-07, final diagnostic preflight verified offline

Recomputed Release executable SHA-256: `c4fcccc647a58f8432a45648d59f98167246635571172fa9ed419d1b95ff238e`. Its embedded PE CodeView record identifies PDB GUID `2F84AB39-D028-40E4-A842-110576453BE0`, age 2; parsed the private PDB info stream and confirmed the exact same GUID/age. PDB SHA-256 remains `3d2ee7719b7d940be6dee640ab5ba74ffdd7fa93e913747ff51ed163bc76d536`; `git check-ignore` confirms it stays in the ignored local build tree. No PDB or licensed assets are to be distributed. Release configuration verified: Steamworks ON, BARONY_SUPER_MULTIPLAYER ON (15 slots/14 remote clients), EOS/PlayFab OFF.

Source audit confirms the allowlisted `--automatia-diagnostic-restore` flag is parsed and establishes native diagnostic mode before the later capsule restore path. Startup fails closed unless diagnostic mode and capsule request are both present. Capsule completion selects replay activation only when diagnostic mode is false; action-stream queue and pending activation helpers also reject diagnostic mode. Replay-origin SDL keyboard/mouse pushes are gated, counters report dispatch/consumption, and diagnostic UI accepts telemetry only. Existing strict `WorldState::loadDetachedMap` guard is unchanged. `Entity::~Entity()` copies metadata and captures startup callsite frames before enqueueing the tombstone; structured records are emitted at bounded lifecycle reporting points. The 4,096 callsite capture cap, overflows, and incomplete capture are explicit. Record output is preflighted to 900 bytes, below `printlog()`'s 1,023-byte formatter bound. This remains source/test evidence, not live sink verification.

Recomputed all six original capsule component hashes and all match the recorded values. The original generated room fixture and every preserved per-session copy found match SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. `.mcp.json` and `.jcode/mcp.json` compare byte-identically. Actual connected `automatia_status` reports read-only=true, game control enabled/authorized=false, test execution enabled/authorized=false, no active session, zero active jobs, and no bridge-launched process; Windows tasklist finds no `barony.exe`. Correct timeout contract remains 180-second startup and 600-second active ceiling; future request should specify `startup_timeout_seconds` and `active_session_timeout_seconds` only, omitting legacy `timeout_seconds` and null optional aliases.

No launch is authorized. Proposal: exactly one future supervised, local diagnostic restore using the exact capsule, matching fixture, and this hash-pinned executable, with playback disabled, no new gameplay inputs, and bounded lifecycle output. That run would check the actual logger sink, recover grouped raw RVAs, queue/drain chronology, native restore outcome, and zero replay dispatch/consumption, then symbolize offline with the verified private PDB. It requires fresh explicit authorization and desktop confirmation. Root cause of the 3,554 markers remains unknown. Phase 3E **FAIL**; Phase 3F and S6 **NOT TESTED**; S6 focus-loss input rejection **NOT TESTED**. No cleanup correction was made.

## Latest checkpoint: 2026-11-07, bounded lifecycle report fix verified offline

Confirmed the missing fingerprints were lost in output, not absent from capture: each lifecycle report had been aggregated into one message and truncated by `printlog()`'s `vsnprintf(..., 1023, ...)` buffer. Replaced all ten production lifecycle report call sites with `emitReport()`, which sends separate indexed records capped at900 bytes, safely below the logger limit. Records identify report/part/total, operation and phase counts, queue depths, sample/boundary overflow, fingerprint capture completeness, module/address kind, and exact numeric offsets. Capture completeness is distinct from capped metadata-sample completeness. Labels are bounded and control characters sanitized; no tombstone pointers are read. The global logger itself and entity deletion/cleanup behavior were not changed. Strict detached-map refusal and diagnostic playback suppression remain intact.

Production-linked native test creates4,101 real Entities and destroys them through the real list deconstructor, then sends the production report through a `printlog`-signature sink that applies the production 1023-byte `vsnprintf` limit and newline behavior. It verifies4,096 captures, five capture skips, exact grouped offsets, module/RVA labels, record sequence/count, bounded records, aggregate counters, and explicit incomplete-capture status. Final Release build and focused lifecycle CTest1/1 plus direct executable pass. Python regressions: game-control69/69; MCP stdio32 passed with one Windows symlink-privilege skip; mocked execution21/21. Private Release symbols enabled only for this local build via `AUTOMATIA_PRIVATE_RELEASE_SYMBOLS=ON`; `barony.pdb` is in the ignored build tree, not packaged.

Current `build-codex-master-steam-p3b/Release/barony.exe` SHA-256 `c4fcccc647a58f8432a45648d59f98167246635571172fa9ed419d1b95ff238e`; matching PDB SHA-256 `3d2ee7719b7d940be6dee640ab5ba74ffdd7fa93e913747ff51ed163bc76d536`. Steamworks and `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS/PlayFab OFF. All six original capsule component hashes still match; generated recording-room fixture SHA-256 remains `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. Both MCP configs compare identical; active status reports game-control/test-execution disabled and unauthorized, no session/job. OS process query has no `barony.exe`. No game launched, no permissions enabled; dirty worktree preserved. `git diff --check` passes with existing LF/CRLF notices.

The actual origin of the3,554 pre-bootstrap markers remains unknown. Future diagnostic fingerprints should now survive logger truncation and can be symbolized against the retained matching Release PDB, but only a fresh supervised diagnostic run can supply the missing live call-site evidence. This offline fix is not a deletion-lifecycle correction or replay acceptance. Phase3E remains **FAIL**; Phase3F, S6, and S6 focus-loss input rejection remain **NOT TESTED**. After this offline verification, propose exactly one supervised diagnostic startup, but do not launch without fresh explicit approval and desktop confirmation.

## Previous checkpoint: 2026-11-07, second authorized diagnostic captured backlog; callsite report truncated

Under fresh owner authorization, exactly one additional supervised process was started with the pinned Release executable SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`. Session `cc08930d-d26a-47e0-aa10-b415ee4a76f1`, PID23968, run `run-1794021108-1`. It ended before `UI_READY` with runner status `ERROR`, category `RESTORE`, native detail `capsule player velocity or restored entity is invalid`; process exit code 0 after orderly shutdown. Diagnostic mode was active. The exact capsule identity appeared; action stream was present/`INTENTIONALLY_INACTIVE`, playback queue remained false, dispatch=0 and consumption=0. No input was sent. This is not Phase3E acceptance.

The raw stdout establishes the lifecycle chronology: process-initialization first grew the deletion queue 0→1 and had reached 3,554 markers by `world-state-clear-entry`. All 3,554 are reported under operation `process-initialization`, phase `unclassified`, owner category `other`, map `unknown`; first sample metadata included uid `4294967294`, sprite `4294967295`, persistent ID0, xyz0, loading0, no player reference. Those sentinels do not identify ownership or source. World-state clear and persistent-world reset preserved all 3,554 with zero drains. Bootstrap captured the same 3,554 baseline; generated start-map setup did not drain them. Bootstrap added zero deferred deletions. The strict detached-map guard refused the saved recording room because deletion was pending. Restore then failed validation. Detached restore teardown added 123 map-entity markers; shutdown drained all 3,677. No lifecycle cleanup change was made.

**Callsite evidence gap now explained:** the stdout has no `Entity Deletion Callsite Summary`, callsite group/offset, or first-transition offset. The aggregate report is passed as one string to `printlog`; `src/main.cpp` formats each message into `char newstr[1024]` with `vsnprintf(...,1023,...)`. The diagnostic aggregate lists boundaries and sample rows before its callsite summary, and the captured output cuts off mid-sample. Thus logging truncation prevented the numeric fingerprints and capture-completeness summary from reaching evidence. This is a confirmed diagnostics-output defect, not evidence that no stacks were captured. The higher-level caller(s) responsible for 3,554 markers remain unresolved; do not symbolize or guess from uid/sprite or `owner=other`.

Evidence is preserved under `root0/mcp-game/cc08930d-d26a-47e0-aa10-b415ee4a76f1/`, especially `stdout.log`, `stderr.log`, `logfiles/log_20261106_201148.txt`, and `evidence/run-1794021108-1/{metadata.json,result.json}`. Pre- and post-run SHA-256 checks match the approved executable and all six original capsule components; generated room fixture remains `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. Build cache remains Steamworks/15-player ON, EOS/PlayFab OFF; licensed data was present.

Cleanup: supported stop targeted only this owned session and returned process_alive=false; Windows `tasklist` found no `barony.exe`. Both MCP configs were restored to identical saved defaults, active connection reloaded, and final status reports game control/test execution disabled and unauthorized, with no active session or jobs. This authorization is consumed. Any future launch requires fresh explicit approval. Phase3E remains **FAIL**; Phase3F/S6 and S6 focus-loss rejection remain **NOT TESTED**. No speculative deletion cleanup or detached-map guard change.

## Latest checkpoint: 2026-11-07, one diagnostic restore failed safely; permissions restored

Exactly one fresh owner-authorized startup ran with `diagnostic_restore` using `build-codex-master-steam-p3b/Release/barony.exe`, SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`. Bridge session `ab97e546-ffe1-4ae0-845c-961aa0c7f68b`, PID 25664, exited with code 0 after native restore reported `FAILED` / `capsule player velocity or restored entity is invalid`, before `UI_READY`. Read-only game state confirms diagnostic mode active, exact capsule identity `2026-11-05T23:52:37Z|automatia_recording_room_v1.lmp#world`, action stream present but intentionally inactive, playback queue not activated, replay-origin dispatch=0 and consumption=0. No gameplay inputs were sent. This is diagnostic evidence only and does not alter the historical Phase 3E **FAIL**.

The new run did not expose lifecycle fingerprint groups or queue chronology through the available session-state response. Global artifact discovery remains capped at 3,352 older entries and did not enumerate this session; attempts to read the session root as a file were correctly rejected. Therefore the first producer fingerprint, 3,554-marker attribution, ownership, and drain chronology remain **unconfirmed by this run**. Status showed orderly native shutdown messages, no process alive, and no UI_READY. No deletion cleanup or guard bypass was made. The session evidence ID is `root0/mcp-game/ab97e546-ffe1-4ae0-845c-961aa0c7f68b`; retain it for supported follow-up evidence discovery.

Cleanup completed: supported stop was called for the owned session and confirmed `process_alive=false`; independent Windows `tasklist` found no `barony.exe`. Both MCP configs had only the two temporary game-control flags removed, preserve approved build/data paths, compare byte-for-byte, and the active connection was reloaded. Post-reload status explicitly reports game control enabled/authorized=false, test execution enabled/authorized=false, no active session/jobs. No second launch is authorized. Phase 3F/S6 and S6 focus-loss rejection remain **NOT TESTED**.

## Latest checkpoint: 2026-11-07, Phase 3E diagnostic preflight verified; fresh approval required

Read-only preflight confirms `.mcp.json` and `.jcode/mcp.json` are byte-identical and omit game-control and test-execution enable/authorization flags. The active JCode Automatia connection reports `read_only=true`, game control enabled/authorized=false, test execution enabled/authorized=false, no active session/jobs, and no bridge-launched process; independent Windows `tasklist` finds no `barony.exe`. The 180-second startup plus 600-second active timeout request shape was validated offline; optional timeout aliases may be omitted or supplied as null, and two non-null aliases are prohibited. `tests/automatia_game_control_tests.py` passes 69/69.

The current executable is `build-codex-master-steam-p3b/Release/barony.exe`, SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`; the previously mentioned `b01f1b...` hash is stale. CMake cache confirms Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS/PlayFab OFF. No matching Release `barony.pdb` or `.map` is present, so diagnostics can capture bounded image-relative producer fingerprints and counts, but source-symbol naming is a known attribution limitation unless matching symbols are prepared.

The exact preserved capsule inspection remains `replay_ready=true`, with all required components valid and the action stream present (two events). Direct SHA-256 verification matches all six preserved values: character `2804b25f984c3896eb1650942b7d70852b67ad4b241fef79a7c8b2f920fdcd23`; checkpoint `1ed94c50a57c50434aebe4701d18e0de004ed29c6fb3eaddc9e44eca1e9b4fd2`; diagnostics `89cf5ee17eb07f403b1362f10a560025325ac1f5b46fa9909a263e0fa67e6429`; manifest `620f193cc3085b340846636d9e51dac6a60ba669cc4dcdae891819a479c8f06f`; mcp_actions `e0f293590d4154b042c903f2101e53410a5528bd14e34da6ee96b29387a61c30`; replay `ab9e06e9fa7eb31beb5063597f45b20659944bbc45f896f94adf7559a22868ea`. Original and prior staged recording rooms both hash to `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`.

Source audit confirms diagnostic mode is parsed before the capsule option in the bridge-built command line and set before restore callbacks. Pending playback activation and per-frame playback are denied in diagnostic mode; every replay-origin SDL keyboard/mouse push is gated, and the mode remains enabled until Automatia UI teardown. Entity deletion callsite capture is lazily initialized on the first `Entity::~Entity()` call and records copied metadata/stack fingerprints before tombstone enqueue. Capture limit is 4,096 process-init events with overflow/incompleteness reporting; 3,554 is within the cap only if no more than 542 earlier events precede it. Strict `WorldState::loadDetachedMap` guard remains unchanged. These are source/offline confirmations, not new live results.

**Authorization boundary:** all requested preflight checks passed, with the Release-symbol caveat above. No new game launch is authorized. Request fresh explicit authorization for exactly one supervised diagnostic startup using hash `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13` and confirm desktop availability before enabling game control. Do not launch until then. Phase 3E remains **FAIL**, Phase 3F and S6 remain **NOT TESTED**; S6 focus-loss input rejection also remains NOT TESTED.

## Latest checkpoint: 2026-11-07, MCP safety recovered; timeout validation corrected offline

The owner reported that the authorized Phase 3E diagnostic start was rejected with `GAME_SESSION_REJECTED / BLOCKED` due to timeout arguments and directed immediate recovery. Before restoration, the active Automatia status showed game control enabled/authorized, but no active owned session; Windows `tasklist` showed no `barony.exe`. Both `.mcp.json` and `.jcode/mcp.json` contained only the temporary `--enable-game-control` and `--developer-authorized-game-control` additions. Removed those additions, preserving the approved Release build and licensed-data paths, reloaded the active JCode MCP connection (`Connected: 2/2`), and verified the files are byte-identical. Post-reload `automatia_status`: game control enabled=false/authorized=false, test execution enabled=false/authorized=false, active session=false, active jobs=0; independent Windows process query found no `barony.exe`.

Offline source tracing confirms all three rejected start requests failed before `GameSessions.start()` could create a process: two supplied `timeout_seconds: null`, which the integer-only schema rejected, and one supplied both legacy and new timeout arguments, which the validator correctly rejected as conflicting. The MCP callable represented the optional legacy field as nullable, while the bridge schema/validator treated null as an invalid integer. Corrected `automatia_start_game_session` schema and normalization so null timeout aliases are treated as omitted; conflicting non-null aliases still fail closed. Supported separate limits remain startup=180 seconds and active session=600 seconds. No executable/runtime build or game launch was performed.

Regression results: mocked game-control tests 69/69 passed, MCP stdio bridge 32 tests passed with one Windows symlink-privilege test skipped, and mocked execution lifecycle 21/21 passed. Test process creation uses fakes; no Barony process was launched. Historical Phase 3E **FAIL**, Phase 3F/S6 and S6 focus-loss rejection **NOT TESTED**. No new launch authorization exists. Existing dirty worktree and all capsule/evidence data remain preserved.

## Latest checkpoint: 2026-11-07, bounded call-site diagnostic preflight complete; awaiting fresh approval

Offline audit found two observability gaps in the prior 4,096-callsite recorder: the queue-depth condition could silently skip samples without accounting for them, and emitted groups did not state lifecycle phase/operation or identify the first empty-to-nonempty transition's fingerprint. The recorder now begins lazily on the first `Entity::~Entity()` call, captures before cleanup/tombstone enqueue, limits process-initialization stack capture attempts to 4,096, aggregates at most 16 groups of six image-relative frames, stores phase and operation per group, and emits the first transition's offsets. It counts post-cap skipped events, missing main-image frames, and excess distinct groups and reports `sample_incomplete=1` when any attribution is missing. Reports remain bounded by the existing 12-report limit. It stores only copied values and numeric addresses, never dereferences tombstone pointers. 3,554 is below 4,096, but complete coverage of that historical cohort is not guaranteed if additional process-initialization deletions precede it; the next run will explicitly show skipped count and completeness.

The production-linked lifecycle regression now creates 4,101 real entities through the production destructor/list removal path and verifies 4,096 captures plus five explicitly counted skips, grouped phase/operation attribution, and bounded group count. Release `barony` and the focused native target built; CTest 1/1 and direct test passed. Current executable SHA-256 is `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`; Steamworks and `BARONY_SUPER_MULTIPLAYER` (15 player slots) ON, EOS/PlayFab OFF. The formerly checked candidate hash `b01f1bcb6e02440ae8d44b18654955c85828930e0b912678dc38afca1a547c2b` is superseded and no hash currently has launch authorization. No matching Release PDB is present, so offsets can be collected but source-symbol mapping is limited unless matching symbols are separately produced.

The fail-closed diagnostic restore workflow remains unchanged: startup mode is set while parsing allowlisted options before restore callbacks; missing/invalid mode or capsule stops before restore; ordinary capsule/S.A.M./world/player validation and the strict detached-map pending-deletion guard remain active. Diagnostic mode disables keyboard/mouse control, blocks logical/action-stream playback activation and replay-origin SDL pushes before dispatch, and preserves zero dispatch/consumption counters. Source audit is offline, not a new live validation. Capsule static inspection reports `replay_ready=true`, two valid action events, exact S.A.M. fingerprint present with zero mods; all six local component hashes match the preserved observation record and the generated room remains SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. Licensed data and prior evidence were not modified. `.mcp.json` and `.jcode/mcp.json` match; MCP status confirms game control and test execution disabled/unauthorized, no process/session/job. No game was launched. Historical Phase 3E **FAIL**, Phase 3F/S6 and S6 focus-loss rejection **NOT TESTED**.

**Authorization boundary:** preflight is complete. Do not launch until the owner provides fresh explicit authorization for exactly one diagnostic restore using the exact hash above and confirms availability at the Windows desktop. This is not a replay acceptance run.

## Latest checkpoint: 2026-11-07, one authorized diagnostic restore completed, restore rejected

The owner explicitly authorized exactly one supervised diagnostic startup and confirmed desktop availability. Preflight independently verified `barony.exe` SHA-256 `89F32859018AC22C937B812B719AA2D44B3A523040986C2985FD821BE9A35C78`, Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS/PlayFab OFF, exact capsule `replay_ready=true`, all six capsule hashes, recording-room fixture hash `254DDE351BE64918FB612B2D3B76210EF1C8DE6E2542F511C13F13BD9FBA608`, licensed data path, and no existing Barony process/session. One process was created: session `1b46f32f-dd8d-423f-8eae-7c9de73ed454`, PID 7516. Two malformed MCP argument submissions were rejected before process creation; status and OS process checks confirmed no process before the single successful launch. No process retry occurred.

Diagnostic mode activated before restore. Native protocol reported the exact capsule identity `2026-11-05T23:52:37Z|automatia_recording_room_v1.lmp#world`, action stream present and `INTENTIONALLY_INACTIVE`, `playback_queue_activated=false`, replay-origin dispatched=0 and consumed=0. Restoration failed before `UI_READY`: native detail `capsule player velocity or restored entity is invalid`; the detailed log says detached map activation was refused because entity deletion was pending. The process exited normally (exit code 0) after failure cleanup; this is not restore success or replay acceptance.

### Live deletion chronology and remaining cause

The first observed empty-to-nonempty transition is entity-destruction sample 1 during `process-initialization`, phase `unclassified`, owner `other`, map `unknown`; safe copied fields include uid `4294967294`, sprite `4294967295`, position `(0,0,0)`, queue depth 0→1, and no player reference. The queue had already grown to exactly 3,554 at the first `world-state-clear-entry` boundary. All 3,554 were attributed to `process-initialization` / unclassified, with zero drains. Persistent reset and repeated `WorldState::clear` boundaries preserved all 3,554. Bootstrap loaded `start.lmp`; the existing guarded batch retired zero newly created bootstrap markers and preserved all 3,554. The strict detached-map guard rejected `automatia_recording_room_v1.lmp#world` because deletion was pending. Restore teardown added 123 markers, attributed to detached-map restore; shutdown then drained 3,677 total markers.

This establishes when the backlog first becomes observable and predates persistent reset/capsule bootstrap. A further source comparison narrows, but does not resolve, the entity class: `entity_shared.cpp` sets `uid=-2` when no `map_t` owner can be resolved from the entity list, or in the `multiplayer == CLIENT && !loading` branch; conversion to `Uint32` yields the observed `4294967294`. The first observed sprite `4294967295` represents sprite `-1`, a placeholder used by many unrelated `newEntity(-1, ...)` sites. The instrumentation owner label `other` is a scoped diagnostic category, not proof that an entity had no actual container. These values do not identify one call site or safe cleanup cohort. Ordinary startup prevalence is still unknown. No deletion-lifecycle correction or guard bypass is justified; continue offline source tracing and do not launch again without fresh explicit approval.

Evidence is preserved under `automatia-tests/results/mcp-game/1b46f32f-dd8d-423f-8eae-7c9de73ed454/`: `stdout.log`, `stderr.log`, `logfiles/log_20261106_181816.txt`, and `evidence/run-1794014295-1/{metadata.json,logs/automation.jsonl,timeline.jsonl,result.json}`. Post-session hashes confirm all original capsule components and both original/staged recording-room fixtures unchanged. `.mcp.json` and `.jcode/mcp.json` were restored byte-equivalent and reloaded; game-control and test-execution are disabled/unauthorized, no owned session/job exists, and `tasklist` reports no `barony.exe`.

Historical Phase 3E remains **FAIL**; this diagnostic is not acceptance and no replay events were tested. Phase 3F and S6, including S6 focus-loss input rejection, remain **NOT TESTED**. No new launch is authorized without fresh explicit approval.

## P0 initialization backlog investigation: bounded callsite tracing added offline, 2026-11-07

Source audit confirms `Entity::~Entity()` is the sole producer found for `entitiesdeleted`: after clearing player references and child/auxiliary state, it appends the destroyed Entity address to the global tombstone list with `emptyDeconstructor`. `entityDeconstructor()` is invoked by the owning entity-list node through `list_RemoveNode()`. During ordinary simulation, the scheduler drains the deferred list after entity behavior returns and restarts traversal at the current list head. Shutdown also drains the global list. Detached storage teardown drains it after freeing owned map lists. These are ownership/lifecycle boundaries; they do not prove the 3,554 process-initialization entries belong to one completed traversal or are safe to discard.

The preserved diagnostic did not capture destructor call stacks. Its first sample and all aggregate markers are labeled `process-initialization`/unclassified because initialization had no finer phase guards. The source log brackets the 3,554 backlog after engine/data initialization and before capsule `resetPersistentWorldSession()`, but cannot establish whether there was one repeated caller or multiple destruction paths. No normal non-capsule baseline is available. `owner=other` is weaker than a general no-owner finding: `list_RemoveNode()` tags only the active `map.entities`, `map.creatures`, and `map.worldUI` list pointers; other lists, including render-only temporary entity lists and non-active map-instance lists, remain `Other`. Source audit found direct `Entity` construction in VR `renderOnlyHands` and active-map world-UI tooltips, but neither is evidence for the backlog. The callsite fingerprints are intended to distinguish these from map-load/teardown callers. Do not infer cause from fallback UID/sprite values, clear markers, or relax `WorldState::loadDetachedMap`.

Added bounded caller fingerprints in `automatia_entity_deletion_diagnostics`: capture at most the first 4,096 process-initialization deletions, retain at most 16 distinct groups of up to six image-relative Windows return addresses. That earlier version printed group counts only at the first clear report; the latest preflight checkpoint above adds phase/operation, first-transition offsets, and explicit incompleteness reporting. The Entity address is never dereferenced from a tombstone. Production-linked test coverage invokes actual `Entity::~Entity()` via the real list-node deconstructor and verifies bounded callsite grouping, including the 4,096-capture cap. This identifies no historical caller because the previous run had no stack fingerprints and no further launch is authorized. The rebuilt tree contains only a Debug `barony.pdb`, not symbols matching the Release executable. A future attribution run requires a matching Release PDB to be generated and retained, a fresh explicit launch authorization, and then symbolization of captured RVAs; normal-startup comparison may require separate approval/run.

Release build and focused validation passed: `automatia_entity_deletion_lifecycle_tests` CTest 1/1, direct production lifecycle binary, game-control64, MCP bridge32 (one Windows symlink-privilege skip), mocked execution lifecycle21, and `git diff --check`. New executable SHA-256 `b01f1bcb6e02440ae8d44b18654955c85828930e0b912678dc38afca1a547c2b`; Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS/PlayFab OFF. This binary is not authorized for launch. No game process was started; MCP controls remain disabled. Original capsule, fixtures and prior evidence remain untouched. Historical Phase3E **FAIL**, Phase3F/S6 and S6 focus-loss rejection **NOT TESTED**.

## Latest checkpoint: 2026-11-07, offline safe diagnostic restore mode implemented

The earlier proposed no-input diagnostic startup was correctly stopped before launch because normal restore queues the capsule's W-down/W-up action stream for ticks1396/1397, with playback starting at UI_READY. Offline engineering has now added an explicit `capsule_mode=diagnostic_restore` profile to the existing bridge. It requires a complete discovered capsule, exact confirmation `START CAPSULE DIAGNOSTIC RESTORE`, and appends only the native allowlisted `--automatia-diagnostic-restore` option. The default `replay` profile and its exact confirmation/launch arguments remain unchanged.

The native profile is set during argument parsing before capsule prepare/restore callbacks. It enables telemetry while disabling keyboard/mouse controls, refuses non-read-only UI control commands, keeps native checkpoint/world/player restore and all capsule/S.A.M. checks intact, and leaves `WorldState::loadDetachedMap` unchanged. Successful diagnostic restoration does not activate logical replay or queue MCP actions; mode-aware queue/start/UI_READY activation and final SDL push guards suppress replay-origin events independently of focus and tick. Runtime/MCP diagnostic records report capsule identity, stream present/inactive, queue status, native restore status, and dispatch/consumption counters. No cleanup of entity deletion markers was introduced.

Offline verification: Windows Release `barony.exe` and `automatia_ui_tests` built successfully with Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS/PlayFab OFF. Current executable SHA-256 is `89F32859018AC22C937B812B719AA2D44B3A523040986C2985FD821BE9A35C78`, a configuration-compatible rebuild, not byte-identical to earlier binaries. Focused native CTests passed6/6 (replay, capsule, restore lifecycle, entity deletion lifecycle, evidence, UI). MCP tests passed32 with one Windows symlink-privilege skip; mocked execution lifecycle21 passed; game-control64 passed. A broader `^automatia_` CTest selection also attempted two unbuilt unrelated targets (foundation and network replay) and exited8; all six intended native tests passed in the explicit focused run, and the registered runner self-test passed. `git diff --check` passed with only existing line-ending notices.

The exact preserved capsule's six component hashes and generated room fixture SHA-256 were rechecked and unchanged. Licensed Steam data was not modified. Both MCP config files remain aligned and omit permission-enabling flags, so game-control/test-execution defaults remain disabled; no Barony process is present. No game was launched and no fresh launch authorization exists. This is offline implementation evidence only. The historical native runner `ERROR/RESTORE` and Phase3E **FAIL** remain; the 3,554-marker origin is unresolved. Phase3F and S6 remain **NOT TESTED**, including S6 focus-loss input rejection.

Next proposal, pending fresh explicit authorization and desktop availability: exactly one supervised, bridge-owned local diagnostic restore of the exact preserved capsule using this new hash, startup ceiling180s and active-session ceiling600s. No new input, replay progression, retries, guard bypass, multiplayer, VR or unrelated gameplay. Capture diagnostic startup through restore outcome, then stop and preserve evidence. This diagnostic is not Phase3E replay acceptance. Do not launch until separately approved.

## Latest checkpoint: 2026-11-07, authorized Phase 3E diagnostic stopped at no-input safety gate

The owner confirmed desktop availability and explicitly approved exactly one diagnostic startup using executable SHA-256 `5840bc5a59ef06c898ac43238011f93844fde8d5aac939ea412067deb8746fa7`. **No process was launched and no MCP permissions were enabled.** Independent preflight confirmed the executable hash, all six original capsule component hashes, capsule `replay_ready=true` / `native_restore_validated=false`, generated recording-room fixture SHA-256 `254DDE351BE64918FB612B02D3B76210EF1C8DE6E2542F511C13F13BD9FBA608`, exact aligned configs without permission flags, and no existing Barony process/session.

A blocking safety issue was established by source inspection: `automatiaFinishBugCapsuleRestore()` queues the capsule's `mcp_actions` stream during successful restoration. `automatia_ui.cpp` defers that playback only until `UI_READY`, then starts it. The preserved stream contains recorded W events at ticks 1396/1397. The bridge exposes no supported diagnostic-only switch or cancellation control before dispatch; cancellation exists only as an internal native API. Stopping the process after restore success could race event dispatch and cannot guarantee the owner's no-gameplay-action condition. Per the owner's explicit condition, stop before launch. Do not edit the capsule, bypass guards, or use the authorized hash for a future run without fresh explicit authorization and a supported no-dispatch mechanism.

The diagnostic launch authorization was not exercised as a process launch; it cannot be treated as permission for a later modified build or control path. No lifecycle chronology was collected. Historical live runner remains `ERROR/RESTORE`, Phase 3E **FAIL**; Phase 3F/S6 and S6 focus-loss rejection remain **NOT TESTED**. Test execution remains disabled. The 3,554-marker origin remains unresolved; no cleanup correction was made. See the new addenda in the operator guide, acceptance matrix, issue tracker, progress checkpoint and detailed report.

## Previous checkpoint: 2026-11-06 23:02 UTC, Phase 3E P0 offline lifecycle diagnostics

## Latest checkpoint: 2026-11-06 23:35 UTC, Phase 3E instrumented-startup preflight

The historical live result remains runner `ERROR/RESTORE` and Phase 3E **FAIL**. The exact root cause of the 3,554 pre-bootstrap deletion markers remains unresolved; no queue-cleanup behavior or guard bypass was added. This checkpoint is offline only and is not replay acceptance.

Early coverage was audited and tightened. The first production producer is `Entity::~Entity()` in `src/entity_deletion.cpp`; it obtains the function-local diagnostics state from `currentPhase()` before appending its tombstone, so the recorder is initialized before the first marker even if translation-unit initialization order varies. Phase defaults to `Unclassified`, operation to `ProcessInitialization`; safe owner/map identity are copied only while valid, and unavailable context is reported as unknown/other. `src/init.cpp` now records the queue-depth boundary around its pre-existing head/tail initialization. Every queue append remains in the entity destructor. Diagnostics preserve the first empty-to-nonempty transition, enqueue depths, capped scalar samples (16), capped drain boundaries (16), and at most12 aggregate reports. There is no per-marker console output, no stored/dereferenced tombstone address, and no simulation-state mutation. The trace does not prove which earlier initialization path produced the historical cohort, whether that backlog is also normal-startup-wide, or whether each marker is safe to retire.

Shutdown accounting now records counts after the existing drain; bootstrap, simulation, map transition, detached storage teardown, reset, clear, and startup boundaries are distinguished. A production lifecycle test verifies real Entity destruction with a pre-existing queue entry and with an empty-to-nonempty transition, copied map identity, production list traversal, queue drain, and detached storage teardown. The strict `WorldState::loadDetachedMap` guard is unchanged. This diagnostics-only continuation adds no cleanup behavior; the prior capsule-scoped batch logic remains unchanged, and no baseline-queue cleanup is justified by these diagnostics alone.

Final Windows Release build succeeded for `barony` and the focused native test targets, using Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots / 14 remote clients), EOS/PlayFab OFF. Final `barony.exe` SHA-256 is `5840bc5a59ef06c898ac43238011f93844fde8d5aac939ea412067deb8746fa7`; it is configuration-compatible, not byte-identical to earlier builds. Six registered focused CTests passed 6/6. Python MCP bridge32 passed with1 Windows symlink-privilege skip; execution lifecycle21 and game-control63 passed. The first CTest invocation used a nonmatching name pattern and found no tests; the corrected registered-name invocation passed all six.

The user-specified incoming executable hash `a1857187e4e487876c86ca3049cd286b86cb0a223db9e93ab847521b8bc88e29` was verified before the final instrumentation refinements. Rebuilding those additional diagnostics changes the current executable to `5840bc5a59ef06c898ac43238011f93844fde8d5aac939ea412067deb8746fa7`. The old pin therefore does not authorize use of the current binary. Any future startup is blocked until the owner explicitly approves the current hash or a separately rebuilt binary matches the old pin, and all launch preflight is repeated.

The exact capsule remains `replay_ready=true`; its six local component SHA-256 values were recomputed and match the preserved recording observation. Both preserved and prior failed-session staged room files hash to `254DDE351BE64918FB612B02D3B76210EF1C8DE6E2542F511C13F13BD9FBA608`. Read-only inspection reports valid checkpoint/action stream, fingerprint present/valid, zero mods, strict static preflight; native restore is explicitly not validated. Approved Steam data directory and `lang/en.txt` are present. No licensed data, capsule, fixture, or prior evidence was edited. MCP status continues to show both game-control and test-execution disabled/unauthorized, zero sessions/jobs; no Barony process is present and no launch occurred. `git diff --check` and final pre-launch hash/process/status must still be checked at the authorization boundary. Stop here and request fresh explicit approval plus desktop availability before exactly one diagnostic startup. Phase 3F/S6 remain NOT TESTED; S6 focus-loss input rejection remains NOT TESTED.

The confirmed live result remains **native runner ERROR/RESTORE and Phase 3E FAIL**: session `1a3be0e6-bf94-4f59-8087-58c3d13d8d2e` observed 3,554 `entitiesdeleted` markers before bootstrap, processed zero bootstrap-created markers, and was correctly blocked by the strict detached-map guard. This offline continuation did not identify the historical marker origins or establish that the backlog is normal-startup-wide versus capsule-specific. No behavior-changing queue cleanup was added.

Bounded diagnostics now capture destruction-time scalar entity metadata, phase, owner context, queue depth, player-reference observations, aggregate enqueue/drain counts, and capped report/sample totals without storing or dereferencing deletion-marker pointers. Owner is copied from the still-valid list node at the deconstructor boundary. Lifecycle phases include persistent reset, world clear, map transition, capsule/normal bootstrap, simulation, detached restore, and shutdown. `WorldState::loadDetachedMap`'s strict pending-deletion guard remains unchanged. Existing safe drains remain after entity behavior/traversal and after source-map removal before transition. Detached-storage teardown still performs its pre-existing global deferred-queue drain after destroying owned map lists. This observation is not a justification to introduce a new global cleanup.

The new `automatia_entity_deletion_lifecycle_tests` links production `Entity` construction/destruction, `list_RemoveNode`/list traversal, queue drain, and detached storage teardown. It verifies pre-existing markers remain while a newly destroyed entity is queued, copied metadata/owner attribution, bounded diagnostics, and the existing teardown's treatment of baseline plus newly queued markers. It does not run full engine startup or prove the 3,554 markers' origin. Six focused Release CTests passed: restore lifecycle, bug capsule, replay, evidence, UI, and entity deletion lifecycle. Python bridge/game-control validation: MCP32 passed/1 Windows privilege skip, execution lifecycle21 passed, game-control63 passed. These are offline checks, not live restore acceptance.

Windows Release `barony` build succeeded. Cache: Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS/PlayFab OFF. Rebuilt executable SHA-256 `a1857187e4e487876c86ca3049cd286b86cb0a223db9e93ab847521b8bc88e29`; this is a configuration-compatible rebuild, not byte-identical to the previously pinned executable. Read-only capsule inspection still reports the exact preserved capsule complete and `replay_ready=true`; this run did not rewrite capsule/evidence or the fixture. MCP status reports game control and test execution disabled/unauthorized, zero active session/jobs. No Barony process remains and no game was launched. `git diff --check` passed with Git line-ending notices only. Phase 3F and S6 remain NOT TESTED; S6 focus-loss rejection remains NOT TESTED. Stop here pending a new supervised replay authorization after root-cause investigation is adequately supported.

**Purpose:** A single, reusable, executable-by-agent project handoff. Give this file to JCode once. JCode should do the implementation, focused tests, evidence review, debugging, documentation, and sequencing without sending the owner back to ChatGPT for the next prompt.

## Latest checkpoint: 2026-11-06 05:44 UTC, supervised Phase 3E replay failed restore

Exactly one newly authorized local replay launched as session `1a3be0e6-bf94-4f59-8087-58c3d13d8d2e`, PID17004, using the exact preserved capsule and the rebuilt `build-codex-master-steam-p3b/Release/barony.exe` SHA-256 `D5CD718BB5AD9A2AE57145A902A15003A22F54EB90DB0B3FF0F09B977EE84D6B`. Preflight passed: six capsule components present/hash-pinned, checkpoint/action stream valid, zero-mod S.A.M. fingerprint, strict static preflight and `replay_ready=true`; native build identity v5.0.2 matched. Preserved and session-staged recording-room fixtures matched SHA-256 `254DDE351BE64918FB612B02D3B76210EF1C8DE6E2542F511C13F13BD9FBA608`.

Live restoration failed before UI_READY. Native log records 3554 pending deletion markers already present before `start.lmp` bootstrap (line471); bootstrap appended/retired0 and preserved all3554 at the safe boundary (line484); the strict detached-map guard then refused `automatia_recording_room_v1.lmp#world` because entity deletion remained pending (line485). Player effects/followers were skipped; runner result `ERROR/RESTORE`, `capsule player velocity or restored entity is invalid`, start/end tick0. No restored room/player, UI_READY, focus, tick1124 checkpoint sample, dispatch/consumption at1396/1397, or state comparison. Native exit0 is not a pass. Runtime log says Steam unavailable/offline mode despite build option ON; no active Steamworks session was verified.

Evidence: `root0/mcp-game/1a3be0e6-bf94-4f59-8087-58c3d13d8d2e/evidence/run-1793943891-1/`; complete session logs under `automatia-tests/results/mcp-game/1a3be0e6-bf94-4f59-8087-58c3d13d8d2e/`. Capsule and both room copies rehashed unchanged. No input sent; release rejected after process exit as not running; owned stop confirmed FAILED/exited0/empty held lists; OS process absent. Both MCP configs restored/reloaded with game-control and test execution disabled/unauthorized. Exactly one launch consumed, no retry. **Phase3E FAIL.** Phase3F/S6 remain NOT TESTED; S6 focus-loss rejection remains NOT TESTED. Next work is offline investigation of the 3554-marker pre-bootstrap backlog without weakening the strict guard, clearing queues indiscriminately, or modifying the capsule. See `AUTOMATIA_PHASE3E_EXACT_REPLAY_20261106.md`.

## Historical checkpoint: 2026-11-06 UTC, offline restore verification complete

Offline follow-up to the failed exact replay was implemented and verified. Capsule bootstrap queue baseline is recorded before start-map setup; at the later quiescent restore boundary, only newly appended deletion markers are retired, with invalid accounting failing closed and baseline entries retained. The strict `WorldState::loadDetachedMap()` guard is unchanged. Failure cleanup is scoped, and ordinary non-capsule map loading does not take this capsule-only path. Native regression `automatia_restore_lifecycle_tests` covers queue accounting, bootstrap ordering, detached restore guard, player/entity validity, restore failure cleanup, and normal map loading.

Windows Release targets built successfully with Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 player slots, 14 remote clients), EOS/PlayFab OFF. New executable SHA-256: `D5CD718BB5AD9A2AE57145A902A15003A22F54EB90DB0B3FF0F09B977EE84D6B`, a compatible configuration rebuild, not the earlier byte-identical binary. Six focused CTests passed; MCP bridge tests32 passed/1 privilege skip, execution lifecycle21 passed, game-control63 passed. Capsule component and generated-room hashes unchanged. No Barony process remains; status confirms game-control and test execution permissions disabled. No game was launched during that offline work.

Offline verification did not establish native runtime restore. The separately authorized supervised replay is recorded in the latest checkpoint above. Phase3F is prohibited unless live Phase3E replay passes. S6 focus-loss input rejection remains **NOT TESTED**.

## Historical checkpoint: 2026-11-06 UTC, exact replay failed native restoration

Separate supervised replay grant used exactly1/1 launch, session `8b7451ee-d2ce-4e57-b412-500dcacc0e7e`. Exact newly captured capsule and pinned build/fixture/component hashes verified unchanged, static preflight/replay_ready PASS. Native normal-save bootstrap loaded start.lmp, then detached recording-room saved-instance load was blocked by entity deletion pending. Final native restore rejected unavailable player/entity before UI_READY. Runner ERROR/RESTORE remains unchanged, Phase3E acceptance FAIL. Zero replay dispatch/consumption, no state samples or restored checkpoint boundary, so phase-aligned equivalence/earliest deterministic divergence remain BLOCKED, not fabricated comparisons. Expected source events1396/1397 (+272/+273 from1124) were not replayed. Successful recording milestone and all historical results unchanged. Phase3F/S6 NOT TESTED. Owned process exited0, no held input/process remains, both original configs restored/reloaded with gameplay/test gates disabled. No retry or launch authorization remains. Full evidence/source diagnosis: `AUTOMATIA_PHASE3E_EXACT_REPLAY_20261106.md`. Next work is offline native saved-instance bootstrap investigation without weakening pending-deletion safety or modifying the original capsule.

## Latest checkpoint: 2026-11-05 UTC, offline recording failure correction

**Latest successful recording sub-milestone, 23:53 UTC:** Newly authorized one-session retry `32cb7d26-50f8-4ce6-80f7-33354213e826` loaded the corrected isolated room natively, living focused single-player264,264,-1. Checkpoint1124, actual atomic W consumed1396/1397 (one tick), complete early capsule captured1637 with strict static preflight/replay_ready=true. Source checkpoint_boundary and post_simulation samples preserved separately. Capsule `root0/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/bug-capsules/recording_retry_20261105_2352/manifest.json`. Recording/capture PASS, not full replay acceptance. Physical wall-contact collision and native restore/cross-run equivalence NOT TESTED. Preserve pinned executable/fixture/capsule hashes and offsets+272/+273 for separately authorized exact replay. One retry launch used, no replay launched, cleanup and disabled MCP gates verified. Historical Phase3E FAIL unchanged, Phase3F/S6 NOT TESTED. Full evidence report `AUTOMATIA_PHASE3E_RECORDING_RETRY_20261105.md`; older checkpoints below remain unchanged.

**Superseding live checkpoint, 2026-11-05 23:09 UTC:** Newly supervised fixed-room Session1 `b45441da-f025-4369-b346-443f48947381` failed before UI_READY. Native map open searched licensed data-root/maps instead of isolated session/maps and logged missing fixture, then ABORTED at tick281. Generated fixture exists, but native spawn/floor/collision were not reached. No recording input/checkpoint/capsule. One actual launch used, no retry, conditional Session2 NOT STARTED. Fresh Phase3E BLOCKED, historical replay FAIL unchanged; Phase3F/S6 NOT TESTED. Native shutdown/OS process absence and restored/reloaded disabled MCP gameplay/test gates verified. No successful stop acknowledgement is claimed after transport timeout. Full evidence-linked report: `AUTOMATIA_PHASE3E_FRESH_ACCEPTANCE_20261105.md`. Next work is offline fixture resource-resolution and startup observability correction, not another launch under the failed branch. Historical checkpoint text follows unchanged.

See `AUTOMATIA_PHASE3E_RECORDING_FAILURE_20261105.md` for the complete evidence timeline, touched files, safety contract and verification. Reinspection confirms W down/up were consumed at1733/2361, last alive tick2002, HP0 at2003 and screenshot-confirmed bottomless-pit death. Held W persisted at2012. This supersedes only earlier evidence interpretations, not historical acceptance results. Session1 remains FAIL/BLOCKED, Session2 NOT STARTED, previous Phase3E replay FAIL, Phase3F/S6 NOT TESTED.

Offline implementation now uses existing atomic tap with a two-simulation-tick runtime bound, source-aware release and consumed-event correlation, player/focus cancellation diagnostics and an isolated enclosed recording fixture instead of unsafe start.lmp. Python tests:63 passed,31 passed/1 privilege skip,20 passed. Release build and four focused native tests pass with Steamworks/15-player ON and EOS/PlayFab OFF. Native fixture initialization and real corrected recording/replay remain NOT TESTED. No launch was performed or requested. Keep launch/execution gates disabled. Minimum future sessions: one expressly authorized fresh recording, then one expressly authorized exact-capsule replay only if recording passes. No automatic retry. Earlier checkpoint text below is preserved as historical history.

**Baseline:** 2026-11-02. This is a plan and handoff, **not** a claim that the remaining phases have passed. The repository is authoritative; verify its current state before changing anything.

**Current checkpoint (2026-11-05, two-launch grant, Session 1 used 1/2):** After the owner explicitly confirmed a retry with corrected MCP configuration, one owned Release game process launched as session `1ebdeb9e-99f2-44ab-bf77-9ad2b111e0a1` (PID 14748). Genuine UI_READY, fresh positive focus, single-player `start.lmp`, living player slot0, HP40/MP20, and disabled network were observed at tick1098. MCP checkpoint arming PASS at tick1329 (`session1_20261105_0039`). W-down and W-up requests were accepted/queued at ticks1733/2361, but the live player became unavailable by tick2012; subsequent capture was rejected because the owned session no longer had a fresh live player. The bounded action stream has no capsule, and available timeline records prove only queue acknowledgments, not consumed down/up events. Game-over UI assets were loaded later in the log; the exact cause of player loss is not conclusively proven. The down/up gap was 628 simulation ticks, so this run did not satisfy the short controlled-action requirement. Session 1 recording acceptance is **FAIL/BLOCKED**; capsule capture and strict capsule readiness are **NOT TESTED**. Session 2 was not launched because Session 1 did not pass. The owner prohibited automatic retries; any fresh Session 1 attempt needs explicit new authorization. Cleanup PASS: release-all reported zero held inputs, owned process was stopped (bridge stop code 1), OS confirms `barony.exe` absent, MCP reloaded with game-control and execution disabled. Preserve evidence at `root0/mcp-game/1ebdeb9e-99f2-44ab-bf77-9ad2b111e0a1/evidence/run-1793839110-1/`; it contains start and post-action screenshots and phase-aware timeline. No capsule directory was created. Configs remain disabled-by-default and explicitly point to `build-codex-master-steam-p3b` Release and the approved licensed data path. Historical prior Phase 3E live replay remains **FAIL**, Phase 3F and S6 remain **NOT TESTED**; all earlier artifacts remain unchanged.

**Historical checkpoint (2026-11-05, prelaunch configuration block):** An initial Session 1 start request was rejected before process creation because active MCP configuration omitted `--data-dir` and defaulted to repository-root assets. No game process/session/evidence was created and no retry was attempted until the owner explicitly authorized resubmitting with corrected configuration. Both configs were then pinned to the approved Release build and licensed data path, with authorization disabled by default. This block did not consume a game launch.

**Historical checkpoint (2026-11-04):** The final one-launch authorization was used exactly once. Native restore accepted the unchanged capsule and timing/S.A.M. state, reached genuine UI_READY with a living local player on `start.lmp`, and deferred replay activated after fresh positive focus. Both W events were dispatched and consumed at ticks 1221/1231 instead of required source ticks 2778/2788 (checkpoint 1211, offsets +1567/+1577), so historical live Phase 3E remains **FAIL**. Replay's forced restore PLAYER hash matches source checkpoint evidence; its first post-simulation sample at tick1211 shows yaw0.26/pitch0.0325 versus capsule checkpoint 0/0 before replay W dispatch. Startup mouse/input or normal simulation may explain this, but evidence does not decide. Raw non-player tick1211 hash differences are not proven equivalent-phase because the source sample lacks phase metadata. The exact first world divergence remains unresolved and the replay state JSON was overwritten. Source ordering confirms simulation ticks can advance before UI_READY/focus replay activation, but no tick-by-tick wait trace survives. Offline diagnostics now emit a shared `checkpoint_boundary` snapshot both at capsule capture and restore, in addition to phase/ordinal state records, and focused tests pass; full-game no-input equivalence is still unproven and historical live FAIL is unchanged. Phase 3F and S6 remain **NOT TESTED**. The logical evidence tail at tick3303 is orchestration-only; process exit code1 is the explicit Windows Job Object stop code, not separate crash evidence. Cleanup passed: owned process absent, MCP game-control/test-execution disabled after reload, dirty worktree preserved. See latest checkpoint, acceptance matrix, and `docs/AUTOMATIA_PHASE3E_LIVE_REPLAY_20261104.md`.

---

# 0. START HERE — DIRECT INSTRUCTIONS TO JCODE

You are the lead engineering and validation agent for **Barony Automatia**. Execute this runbook, not merely summarize it. Follow the current repository's `AGENTS.md` and source contracts, with the additional restrictions in this document. If directions conflict, obey the more protective rule and explain the conflict. An explicit owner instruction in the current session overrides this plan.

## 0.1 Operating mandate

1. Inspect the current worktree and `AGENTS.md`, then read this entire document. Validate the baseline below; don't assume the file's date represents current source.
2. Work **sequentially** through the phases under Section 5. Maintain one active milestone at a time. Finish implementation, tests, acceptance classification, and documentation for each milestone before proceeding to the next. Use a small internal todo list and evidence-oriented milestones.
3. **Keep working on approved local, non-destructive coding/test tasks without asking the owner for a new prompt after each phase.** A request for approval is only necessary for a gate defined in Section 2. If a phase is blocked on a gate, work on another approved, independent preparation task; do not invent approval or silently skip the gate.
4. Reuse existing Automatia M0–M12 tools, MCP server, evidence, deterministic replay, Bug Capsules, Playable-Z characterization, and existing test infrastructure. Don't build a parallel framework unnecessarily.
5. Prefer a narrow verified fix over broad rewrites. Diagnose with source and actual artifacts, including results and timestamped logs. State uncertainty accurately.
6. Write durable progress records after each milestone so a new JCode session can resume **without** reading previous JCode chat history. The checkpoint contract is in Section 4.
7. Minimize unnecessary model/context cost. Do not repeatedly rerun passing suites or inspect huge logs when a focused range suffices. Do not re-audit a completed milestone absent evidence of regression. Avoid validation loops and huge conversation compaction cycles.
8. Default to **one JCode agent**. Do not spawn swarms or self-dev JCode unless the owner explicitly authorizes that expansion. If model/effort is selectable, use the owner's existing preferred GPT-6 Luna Medium setting when available; do not change providers or paid services unilaterally.
9. Your final product is a genuinely usable, evidence-producing agent gameplay-testing capability, not just a list of implemented MCP tools.

## 0.2 First actions, without a new owner prompt

- Read `AGENTS.md`, `docs/AUTOMATIA_MCP.md`, `docs/AUTOMATIA_MCP_FOLLOW_UPS.md`, `docs/TESTING.md`, and relevant C++/Python sources.
- Inspect `git status --short`, relevant build caches, and the current MCP configurations **read-only**. Snapshot existing differences or file hashes as appropriate; **do not reset or clean**.
- Determine the exact existing MCP tool inventory (19 currently: the prior 16 plus the session-scoped checkpoint, capture, and exact capsule-lookup operations added after this plan's baseline; verify names and annotations rather than forcing a count).
- Create/update the **new, non-destructive** progress files defined in Section 4. Never overwrite unrelated files. If the proposed checkpoint filenames already exist, inspect and safely update them.
- Begin **Phase 3C.1 preflight and no-launch tests**. Do not launch a real game solely because this document exists.
- Continue through safe engineering steps until an owner-approval gate, substantive blocker, or the acceptance criteria for the overall project have been met.

## 0.3 How to report

Be concise in chat. Give: current milestone, actual evidence, tests and their results, known limitations, and the next action. Do **not** ask the owner to obtain a fresh instruction file from ChatGPT. Ask only for a concrete decision or approval where necessary.

---

# 1. REPOSITORY AND VERIFIED BASELINE

## 1.1 Authoritative development setup

- Windows worktree: `C:\Users\conne\Barony-----Automatia`
- Branch: `master`; existing working tree is **intentionally dirty and authoritative**.
- Current isolated acceptance build: `build-codex-master-steam-p3b\Release\barony.exe`
- Isolated CMake build directory: `build-codex-master-steam-p3b`
- Existing licensed asset root used by approved previous sessions: `C:\Program Files (x86)\Steam\steamapps\common\Barony`
- Expected asset marker: `lang\en.txt` under that licensed root.
- Important build invariants: Steamworks **ON**, `BARONY_SUPER_MULTIPLAYER` **ON**, **15-player support**, EOS **OFF**, PlayFab **OFF**. Confirm actual cache/target values; don't assume a successful compilation proves the correct build switches.
- Do not mistake the separate `build-codex-master` non-Steam characterization/test build for the production-like Steam-enabled acceptance build.
- Don't distribute or copy licensed game assets outside authorized local testing.

## 1.2 Existing infrastructure to preserve

- M0–M12: deterministic/input replay, Bug Capsules, evidence/telemetry/hashes/screenshots, CLI runner, GUI test telemetry, VR synthetic pose replay, multiplayer replay/soak/scaling, Steam capability and external orchestration descriptors.
- MCP server: `tools/automatia_mcp.py`, standard input/output JSON-RPC transport.
- Runner: `tools/automatia_test.py` and `automatia-tests/` definitions/suites/results.
- Runtime: `src/automatia_ui.hpp`, `src/automatia_ui.cpp`, `src/game.cpp`, plus input, menus, and evidence/replay files.
- Existing tests include `tests/automatia_game_control_tests.py`, `tests/automatia_mcp_tests.py`, `tests/automatia_mcp_execution_tests.py`, `tests/automatia_ui_tests.cpp`, and focused C++ characterization tests.
- MCP configs: `.mcp.json` and `.jcode/mcp.json`. JCode project discovery previously used `.mcp.json`; inspect the actual active connection rather than guessing. The default configurations intentionally **do not** authorize game control or test execution.
- Native and CLI tests may be safe to run without opening a graphical Barony session, subject to ordinary build/test safety constraints.

## 1.3 Last owner-reported status: Phase 3C (mouse control)

- Added `automatia_send_mouse_input` to the existing game-scoped MCP interface. Covers bounded mouse movement, left/right actions, coordinate mapping, focus and owned-session checks, cleanup, evidence logging.
- Mouse-button **release after focus loss** is supported; new presses must fail closed without fresh, positive readiness/focus and ownership checks.
- Files reported changed in Phase 3C: `src/automatia_ui.hpp`, `src/automatia_ui.cpp`, `src/game.cpp`, `tools/automatia_mcp.py`, `tests/automatia_ui_tests.cpp`, `tests/automatia_game_control_tests.py`, `tests/automatia_mcp_tests.py`, `docs/AUTOMATIA_MCP.md`, `docs/AUTOMATIA_MCP_FOLLOW_UPS.md`.
- Reported tests: **48 gameplay-control tests passed**, **28 MCP compatibility tests passed**, **11 controlled-execution tests passed**, **one symlink test skipped** due to Windows privilege, native AutomatiaUI tests passed; Windows Release target built. These are historical reported results, not fresh verification in this JCode session.
- No Phase 3C **live mouse** session has been accepted. Real mouse-to-UI interaction, screen-to-pointer mapping in a running game, and mouse replay are **unverified**.
- MCP game and test execution remained **disabled by default** after the report.

## 1.4 Real live acceptance established in earlier phases

- An owned Barony process launched from isolated Steam-enabled Release build with valid licensed data; real `UI_READY` arrived, MCP status and state remained responsive.
- Real SDL keyboard-focus, SDL input-focus and Windows native foreground match reported positive in live sessions.
- Real 1280×720 screenshots captured/retrieved through MCP and visually inspected.
- A real Escape key down/up was recorded as **consumed** in `automation.jsonl` in one session. This did **not** prove the story UI callback executed; Escape needed repeated actions to skip that intro.
- Process stop/timeout cleanup and restoring disabled MCP permissions were exercised.
- **Unresolved live focus loss/recovery**: repeatedly requested manual Alt+Tab but no later false-focus sample; no proof user actually switched to another window. A 32-entry history and transition evidence were added, and startup transitions were captured. Do not claim focus-loss acceptance passed, and do not keep repeatedly running the same inconclusive test.
- A single previous native test invocation transiently reported Windows access violation, not reproduced later. Track as intermittent/unresolved; do not confuse it with a live game crash.
- `automation.jsonl` records mouse/keyboard evidence, but an actual deterministic **mouse replay consumer is missing**.
- Rich gameplay evidence snapshot fields already exist in `src/game.cpp` (player position, authored layer, health/status, map/level etc.); the MCP `automatia_get_game_state` tool does not yet expose those complete fields.

## 1.5 Larger project context (do not derail current plan)

- Playable-Z/stacked layer functionality, authored stair sprites, structural-layer lighting/rendering/child-entity parity, VR, portable R36S, modding framework S.A.M., Steam/LAN multiplayer, 15-player acceptance, and ZED editor tooling are separate project initiatives.
- The immediate mission is **AI gameplay automation via JCode + Automatia MCP**, followed by richer telemetry and reproducible AI testing. Do not undertake unrelated Playable-Z rendering rewrites or VR work unless a targeted acceptance test reveals a defect relevant to this mission and the owner approves scope expansion.

---

# 2. AUTHORIZATION, SAFETY, AND HARD BOUNDARIES

These rules are **not** optional, even if a generic JCode system prompt encourages committing or automatic swarming.

## 2.1 Absolute repository preservation

**Never execute without fresh owner authorization:**
- `git reset`, `git clean`, `git stash`, `git checkout`, `git switch`, destructive restore/revert, `git commit`, `git push`, force operations, branch rewrites, worktree deletion.
- Deleting/overwriting old user files, old test evidence, licensed data, existing build directories, JCode configuration backups, or unknown generated files.
- Enabling EOS/PlayFab, silently disabling Steamworks, reducing multiplayer support to four players, or repurposing existing production build directories.

Treat the dirty worktree as the source of truth. New code edits and new non-destructive test/build artifacts **are permitted** under this runbook. Do not equate “dirty” with “disposable.” Preserve unknown existing edits, including edits from earlier agents. If a source file needs editing, inspect current content and work in-place surgically.

## 2.2 Local coding and testing allowed without repeated approval

The owner wants JCode to operate independently on **read-only audit, code implementation, focused unit tests, native tests, build commands that do not reconfigure or destroy existing builds, reviewing logs, and writing documentation/checkpoint files**.

These activities can continue across milestones without asking for each next prompt, provided they stay within the scopes and constraints of this plan. No need to return to ChatGPT for new phase instructions.

## 2.3 Real graphical game launch requires approval

**This plan alone is NOT authorization to launch any game process.** An MCP server capability flag is not consent by itself.

Before a live graphical test, ask the owner for a **single explicit, narrowly scoped approval** stating (a) allowed number of sessions, (b) local build and licensed data, (c) what inputs are allowed, (d) whether manual focus changes are required, and (e) the bounded startup and active timeouts. Prefer asking for approval of a **batch of up to N supervised sessions** once if the owner wants fewer interruptions, but never silently expand a one-session approval into several sessions.

Suggested approval option that the owner may explicitly choose:

> “I authorize up to THREE supervised, local, owned Automatia game sessions solely for Phase 3C mouse and Phase 3D telemetry acceptance, using `build-codex-master-steam-p3b`, the existing licensed Steam data, startup timeout 180 seconds, active timeout 600 seconds. Only bounded game-scoped input after UI_READY and verified focus. No other desktop input, Steam multiplayer, external LAN, VR, swarms, or gameplay save mutations. Stop immediately on safety uncertainty; restore MCP flags after each session. Unused sessions do not carry over to unrelated work.”

That is an **example**, not authorization until the owner actually sends it. If only one session is authorized, use one, never retry automatically. If a batch is authorized, log the count remaining and exact authorized scope in the checkpoint.

## 2.4 Focus and input boundaries

- Only the owned, specifically launched Barony window may receive input. Never inject input into arbitrary applications or globally capture desktop input.
- Fail closed unless `UI_READY`, process ownership, valid SDL window identity, fresh focus signals, and Windows foreground-window match (when available) all pass.
- Focus data is a safety control, not a convenience. Do not circumvent the guard to “make progress.”
- No new press/click while unfocused. Bounded release/cleanup of held input must remain available when focus is lost.
- Never report `GAME_ACTION_OBSERVED` based solely on `tap_queued`, `mouse_queued`, or similar acknowledgment. Verify consumed events and, separately, screenshot/UI/telemetry effect.
- Game-state, screenshots, logs, and coordinate mapping must be scoped to the owned process and authorized artifacts. Avoid exposing unrelated desktop data.
- Window focus-loss tests are **incomplete**. Do not claim unattended mouse control is safe because unit tests passed.

## 2.5 Additional approval gates

Request explicit approval before:
- Unattended desktop interaction; remote computer control; opening a real Steam multiplayer session; external network/LAN testing; physical VR hardware testing.
- Multi-agent swarms or spawning additional JCode agents; changes to JCode itself or its global config; installing new software or dependencies with system-wide effects.
- Persistent background automation/scheduling, spending money or switching billed providers, publishing, pushing, committing, external uploads/sharing of evidence.
- Tests likely to change a real player's save/profile, workshop uploads, cloud saves, or user configuration. Use isolated test profiles/saves and restore them only by safe, non-destructive means.

## 2.6 Handling blocked tests

Classification vocabulary:
- `PASS`: verifiable behavior and sufficient evidence.
- `FAIL`: executed, yielded a demonstrably wrong result.
- `BLOCKED`: cannot safely proceed or needed external condition is missing.
- `NOT TESTED`: not executed; no surrogate claim.
- `SKIPPED`: explicitly omitted with documented reason.

A test being blocked **does not invalidate** independent passing tests. Carry the blocker forward and work on other independent tasks. Do not enter an infinite retry loop. At most one targeted retry after a documented code fix and under explicit launch authorization; otherwise stop that acceptance case and move to the next safe task.

---

# 3. AUTONOMOUS EXECUTION STRATEGY

The owner should not be the messenger between JCode and another AI. You own task decomposition and sequencing.

## 3.1 Phase loop

For each phase:
1. Read current checkpoint + phase requirements.
2. Inspect only relevant code and tests.
3. Define a small acceptance checklist with evidence needed.
4. Implement narrow changes; avoid speculative rewrites.
5. Run focused mocked/Python/C++ tests; build affected targets if C++ changed.
6. Evaluate actual output including skipped/failed tests, warnings and crashes.
7. Write a phase report, update checkpoint, mark each criterion with evidence.
8. Proceed to next **permitted** phase immediately. If the next step is live testing or a larger authorization gate, make the concrete approval request and do safe independent work only.

Do not ask “What should I do next?” The plan supplies the next step.

## 3.2 Context control and stopping criteria

- Keep reports and decisions on disk, not solely in chat. Use checkpoint files to resume across compactions or fresh JCode sessions.
- A fresh session can read the latest checkpoint and current code. It does not need 700,000 tokens of previous transcript.
- Prefer no swarm for this work: parallel agents can conflict in the same dirty tree and multiply context/usage.
- Avoid arbitrary continuous self-checking or re-running passing tests “for confidence.” A verified milestone is done until a dependent change justifies revalidation.
- If blocked by missing licensed assets, a new model/tool API issue, unsupported interface, a hard build failure, or safety uncertainty, report exactly what input is needed, not a vague question.
- If an intermittent crash occurs: capture actual exit code/log/stack where available, note whether reproduced; do not dismiss it and do not spend unlimited time retrying.
- If no real screen/action can be verified, stop claiming user-visible acceptance and continue on safe simulation/docs/telemetry tasks.

## 3.3 Model/agent settings

- Default to the previously configured model and Medium effort when available. Do not assume a new account plan or entitlement.
- Escalate reasoning effort only for difficult native C++/Windows lifecycle or deterministic replay debugging, and return to Medium afterward.
- No agent swarm unless specifically approved. If approved later, use clearly disjoint ownership and a coordinating agent; each agent must follow these restrictions.

---

# 4. DURABLE PROGRESS HANDOFF (MANDATORY)

Create and maintain the following **new, non-destructive files** inside the project. Do not overwrite existing unrelated documents:

- `docs/AUTOMATIA_JCODE_PROGRESS.md` — human-readable ledger: completed phases, verified results, blockers, next milestone, exact build/test commands, provenance.
- `docs/AUTOMATIA_JCODE_ACCEPTANCE_MATRIX.md` — requirement-by-requirement PASS/FAIL/BLOCKED/NOT TESTED/SKIPPED with evidence artifact IDs/paths and dates.
- `docs/AUTOMATIA_JCODE_ISSUES.md` — prioritized issue queue, reproduction/evidence, owners of open problems, intermittent failures and limitations.

Optional if practical and safe:
- `automatia-tests/results/jcode-milestones/<phase>/report.json` — machine-readable immutable run result per phase, with timestamp, code revision if reliably identifiable, tools/tests, and artifact IDs. Never overwrite old run reports or evidence.

Progress format at top of progress file:

```
Current milestone: PHASE_ID
Status: IMPLEMENTING | AUTOMATED_VALIDATION | WAITING_APPROVAL | LIVE_ACCEPTANCE | COMPLETE | BLOCKED
Last verified milestone: PHASE_ID
Last verification date: YYYY-MM-DD
Next independently executable step: ...
Next approval needed (if any): ...
Build: build-codex-master-steam-p3b / Release
Active MCP tools discovered: N (observed)
Worktree: dirty / preserved
Unresolved risk: ...
```

Every phase report must include:
- Files changed and WHY (include if none).
- Tests run and actual counts, skips, exit results.
- Build flags and target provenance.
- Live session ID/PID **if** a real session ran, plus authorization scope and count of sessions used.
- Evidence artifact IDs/paths; no invented screenshots or unseen logs.
- Each PASS tied to an actual assertion, process result, screenshot, trace, or input record.
- Explicit separation: **MCP accepted → SDL/game event consumed → UI/game action observed → deterministically replayed**. These are different achievements.
- Cleanup and MCP gate state.
- Next work item; only one or two owner decisions if needed.

Resuming a new JCode session: read `AGENTS.md`, this file, the three progress files, and current relevant source. Continue from `Next independently executable step` without rerunning every earlier phase.

---

# 5. REMAINING DEVELOPMENT ROADMAP

**Sequence:** 3C.1 live mouse acceptance → 3C.2 targeted mouse corrections if evidenced → 3D richer MCP telemetry → 3E replay of AI keyboard/mouse actions → 3F robust integrated AI gameplay test → 4 optional multi-agent coordination → final acceptance/documentation.

Proceed with independently safe coding while a live test is blocked. Do not mark the overall project complete merely because implementation tests pass.

## PHASE 3C.1 — FIRST REAL MOUSE ACCEPTANCE

**Goal:** Prove the new `automatia_send_mouse_input` tool controls the correct menu/UI in a real owned Automatia process. This is currently **UNVERIFIED**.

### A. Non-launch preflight (authorized by this document)

1. Inspect the exact mouse tool schema, code, SDL injection path, focus guard, and evidence writer. Verify tool discovery with the active default-disabled MCP connection; do not enable game control.
2. Verify the existing Windows Steam-enabled isolated build exists, correct flags remain set, required DLLs are present, and the licensed data marker exists. Verify the mouse-source timestamp against the executable, and rebuild **only if required**.
3. Check the supported coordinate systems: screenshot dimensions, SDL window logical dimensions, drawable/pixel scaling, window border/crop offsets, resolution/letterboxing, mouse-relative mode if applicable. If transforms are ambiguous, return a structured rejection; never guess a click position.
4. Check button lifecycle, particularly down/up, clicks, focus loss, input timeout, owned-process cancellation, release after focus loss, and evidence tagging. Use unit tests and code review, not real desktop injection.
5. Confirm the retained focus-loss acceptance gap stays documented; do not block all safe development on it.

### B. Live authorization gate

Ask for explicit owner approval for one (or explicitly bounded batch of) **supervised local** game session(s). This file is not the approval. Use the isolated build and `--data-dir` pointed to licensed assets. During authorized sessions, temporarily enable `--enable-game-control` and `--developer-authorized-game-control`; keep test-execution gate disabled. Determine whether `.mcp.json` or `.jcode/mcp.json` actually drives the connection, verify active status, and restore both configs precisely afterward.

### C. Single-session procedure after approval

1. Launch exactly the allowed number of owned sessions (one unless owner explicitly granted a batch). Startup limit 180 seconds; active limit 600 seconds unless owner approves other bounded values.
2. Wait for genuine `UI_READY`. Check fresh positive SDL and native Win32 focus. Do not take a shortcut around focus.
3. Capture a **real, current** screenshot. Inspect the returned image (not just filename), get dimensions, telemetry UI state, and determine a low-risk visible target. Story intro may be shown; do not assume title UI is active.
4. Move to a safe empty area or menu target using the supported **game-window-scoped** coordinates. Verify MCP acceptance, recorded motion event consumption, game-local coordinates, and any observable hover/cursor movement. No global OS cursor input.
5. If the mapping and target are unambiguous, make **one bounded left click** on a non-destructive menu control. Capture before/after screenshot and UI state. Verify down/up consumed separately from actual UI action; record `GAME_ACTION_NOT_CONFIRMED` if visual/game-state effect is unclear.
6. Verify no buttons remain held. If focus is lost organically, record focus history and safely verify mouse presses are rejected while release is permitted. Do not forcibly steal focus or spin on Alt+Tab.
7. Stop the owned process and verify no owned `barony.exe` remains; restore both MCP configs to default disabled; retain screenshots, logs, `automation.jsonl`.

### D. Exit criteria

- Real session launched safely and reached UI_READY.
- Mouse movement event accepted and consumed with verified coordinate mapping.
- Mouse down/up accepted/consumed in the owned game; no stuck buttons.
- At least one observable UI/menu effect from mouse input **if safe and possible**, otherwise explicitly outstanding.
- Screenshot/evidence and cleanup PASS. Focus-loss/recovery may remain BLOCKED; do not falsely close it.

If live test is blocked, preserve evidence and proceed to **Phase 3D** implementation without repeated launches. Only do Phase 3C.2 when a real defect is established.

## PHASE 3C.2 — TARGETED MOUSE FOLLOW-UPS (CONDITIONAL)

Perform only if Phase 3C.1 identifies a concrete problem:
- Incorrect logical-to-drawable coordinate mapping; DPI/letterboxing/fullscreen mismatch.
- Motion accepted but not dispatched; down/up not consumed; relative-mode interaction.
- Cursor/hover mismatch; button held across focus loss; other input cleanup defect.
- Screenshot delivery metadata/size limitation for ordinary real captures.
- Evidence fails to distinguish queue acceptance, input consumption, or observed UI effect.

For each defect: find the exact path and a minimal reproduction, create a regression test, patch the smallest relevant area, rerun only affected suites, rebuild if C++ changed, and repeat a real test only under a still-valid explicitly authorized session budget. No broad source rewrites or repeated speculative attempts.

## PHASE 3D — RICH GAMEPLAY TELEMETRY TO MCP

**Goal:** Make the AI understand what is happening in Automatia beyond screenshots and coarse UI state.

### D1. Audit existing evidence snapshots

Look for existing runtime/evidence snapshots in `src/game.cpp`, `src/automatia_evidence.*`, `src/automatia_ui.*`, and map/entity/character code. Reuse existing data and serialize on the game thread. Do not directly access arbitrary game memory from Python or outside a trusted runtime interface.

### D2. Introduce a versioned, read-only state response

Preferred MCP API: extend `automatia_get_game_state` in a backward-compatible manner; optionally add `automatia_get_gameplay_snapshot` if the schema becomes unwieldy. Do not remove/rename existing fields or require consumers to parse free-form logs.

Target fields **only when reliably available**:
- Session ID, lifecycle stage, game tick/frame, monotonic sample timestamp, schema version and freshness.
- UI state/screen, pause/menu state, focus diagnostics and current window logical/drawable sizes.
- Player identity limited to local test slot, alive/dead, position (`x`, `y`, and authored structural Z or equivalent separate fields), velocity/orientation if existing snapshots provide it.
- Current map identity, level, floor/layer; distinguish structural authored layers, map dimensions and any playable-floor concepts used by the current source.
- HP/MP and safe relevant statuses; optionally equipment/inventory summary if already available through proper runtime APIs and not private account data.
- Test/automation state, replay/recording mode, screenshot/evidence run ID.

If a field is unavailable, return explicit `unavailable`/`null` with reason, never stale or guessed values. Use stable names and units; version schema. Account for loading, menus with no player, multiplayer player slots, death, and late join. Avoid personally identifying game/account data.

### D3. Correctness and isolation tests

- Game thread safe serialization; no race with map unload, entity destruction or UI frame.
- Empty state during menu/startup; explicit readiness.
- Correct position and authored Z identity for stacked maps; no conflation of render Z, structural tile layer and traversal floor.
- Freshness bounds and request IDs.
- Privacy/ownership scoping to current test session.
- Backward compatibility with the existing 19-tool MCP inventory and old `get_game_state` clients.
- Difference between snapshot collected, current game-state response, and replay evidence.

### D4. Acceptance

Automated tests first, targeted native build if C++ changes. For live validation, use a **fresh owner-approved** bounded local session. Confirm values correspond to actual game state/screenshots. Do not enter gameplay or modify saves without explicit approval for the intended action. If the owner is unavailable, leave live acceptance BLOCKED and move on to safe replay work.

## PHASE 3E — DETERMINISTIC RECORDING AND REPLAY OF AI ACTIONS

**Goal:** An AI-discovered issue should be reproducible using existing Automatia replay and Bug Capsule infrastructure, not just a text report.

### E1. Characterize existing record/replay contracts

Inspect `src/automatia_replay.*`, `src/automatia_bug_capsule.*`, `src/automatia_evidence.*`, `tools/automatia_test.py`, current input recording, and tests. Determine which keyboard, mouse, UI and VR actions the replay **consumer** can reproduce. Evidence logging by itself is not replay. Preserve legacy demo systems separately where appropriate.

### E2. Define stable action schema

For each generated action, record source=`mcp` or equivalent, version, owned session ID, monotonic sequence number, target game tick/frame, event type, logical coordinates/window geometry for mouse, key/button, down/up/hold bounds, acceptance, dispatch/consumption evidence and optional postcondition. Normalize nondeterministic floats/order carefully; don't silently change evidence hashes without characterization tests.

### E3. Implement missing replay consumers

- Mouse movement, left/right button down/up, click and scroll only when implemented and supported.
- Keyboard down/up and held durations, including cancellation and release.
- Correct order of multiple inputs in one tick; lost focus and cleanup not converted into phantom presses.
- Coordinate mapping semantics that survive different drawable sizes or deliberately reject incompatible replay environments.
- Session start/map-load checkpoints, replay bounds, controlled stop and evidence collection.
- Preserve multiplayer M7 and VR M6 isolation, and M0–M12 known pass contracts.

### E4. Bug Capsule integration

Generate a Bug Capsule/checkpoint and trace from a well-characterized automation issue; include scenario description, build flags, map identity/structural Z, relevant screenshots, action stream, deterministic hashes, observed-vs-expected divergence and crash telemetry. Keep existing stable-ID/runtime-ID S.A.M. catalog behavior and save compatibility intact.

### E5. Replay acceptance gates

1. Mock and native tests for record → serialize → load → replay action equivalence.
2. Deterministic same-build replay of a controlled keyboard+mouse menu sequence.
3. Test mismatch classification with **actual** hashes/state differences and reproducible evidence.
4. Cross-build replay where supported; if unsupported, accurately mark pending.
5. Explicit owner approval before a **live** graphical replay test; no uncontrolled repetitive runs.

Never report “deterministic replay PASS” merely because input entries appear in `automation.jsonl`.

## PHASE 3F — INTEGRATED AI-OPERATED GAMEPLAY ACCEPTANCE

**Goal:** Demonstrate a safe end-to-end agent loop: **observe → decide → act → confirm → record → replay or create a capsule**.

### F1. Safe menu demonstration (first)

Under explicitly authorized supervised local session: launch, UI_READY, focus, screenshot+telemetry, bounded mouse/keyboard navigation in a harmless menu, verify the resulting UI state, capture evidence, stop cleanly. One action at a time, no long invisible scripts. Never assume `tap_queued` means UI response.

### F2. Controlled gameplay demonstration (only if approved)

Use an isolated test profile/saves and a predictable map/test fixture. Example mission: walk a small bounded route, inspect a chosen item or authored staircase, capture before/after screenshot and state including authored Z, and report whether position/geometry changed as expected. Stop on unexpected actions, save prompts, focus loss, no UI_READY, or uncertain control. Keep test inputs finite and allow an operator to terminate immediately. No unauthorized multiplayer/network/VR activity.

### F3. Reproduction and evidence demonstration

At least one predictable failure or controlled divergence should produce a reproducible replay/trace/Bug Capsule and a clear structured report. Do not deliberately corrupt a player's real saved game or fabricate a crash. Prefer synthetic or deterministic fixture failures already in the automation suite.

### F4. Acceptance checklist

- All needed MCP tools discoverable and default disabled.
- Owned process lifecycle and cancellation work with exact configuration.
- Screenshot and fresh telemetry available.
- Keyboard/mouse input visibly and verifiably affects only the owned game.
- Focus fail-closed behavior tested in native/mock suites; **live loss/recovery remains its own outstanding criterion until actually observed**.
- Evidence shows accepted, consumed, and game-effect stages separately.
- Recorded actions can actually replay under the declared supported conditions.
- No unrelated process input, no save damage, no stuck input, no orphan game, no unapproved credentials/networks.

If anything is not verified, mark corresponding criterion NOT TESTED/BLOCKED and don't quietly redefine success.

## PHASE 4 — OPTIONAL MULTI-AGENT COORDINATION (OWNER APPROVAL REQUIRED)

Only after the single-agent Phase 3F system is usable and documented, ask the owner if a JCode swarm is desirable. **Do not start one automatically.** Swarms introduce write conflicts and costs, especially in this dirty tree.

If approved:
- Have one coordinator own the acceptance matrix and integration branch state (without committing absent approval).
- Suggested independent roles: native runtime/input; MCP/Python bridge; evidence/replay; regression/QA. Assign disjoint files for parallel work and coordination when crossing ownership.
- No two agents edit the same source simultaneously without explicit coordination; never reset/rebase/clean competing dirty changes.
- Have the coordinator run final cross-module tests after each merge of edits; agent's claimed PASS is not a substitute for evidence.
- Respect per-agent tool permissions and same live graphical/Steam/LAN/VR approval gates.
- Start with at most two workers in a bounded pilot, not unlimited agents; scale only if results justify it and the owner agrees.

## PHASE 5 — FINAL DELIVERY AND MAINTAINABILITY

Do not end with source code alone. Deliver:

1. Accurate `docs/AUTOMATIA_MCP.md` and follow-up docs: tool schema, security/permissions, build paths, licensed data requirements, focus and readiness contracts, coordinate mapping, screenshot handling, evidence and replay, examples.
2. Updated `docs/TESTING.md` and any relevant architecture/automation docs (avoid unrelated editorial changes).
3. Human-readable **operator guide**: how to start JCode from Windows, how to inspect the MCP server, how to explicitly authorize a bounded session, how to bring game foreground, how to stop it, where artifacts are stored, and how to recover after a failed run.
4. Full PASS/FAIL/BLOCKED/NOT TESTED matrix with phase-specific evidence, exact tests, and known Windows privilege skip.
5. Explicitly separate: implemented vs mocked/native verified vs live verified vs unverified/blocked.
6. One summarized worktree diff and tests/build results. Preserve the original dirty tree; no commits unless authorized.
7. A handoff checkpoint showing the exact next independent task, any remaining external approval, and optional swarm readiness.

---

# 6. ACCEPTANCE MATRIX TEMPLATE

JCode should populate `docs/AUTOMATIA_JCODE_ACCEPTANCE_MATRIX.md` from real evidence, not from this template.

| ID | Check | Required proof | Status at handoff |
| --- | --- | --- | --- |
| S1 | MCP default disabled | active server status | Historically PASS; reconfirm |
| S2 | Safe build selection | exact exe/cmake cache, licensed data | Historically PASS |
| S3 | Async startup | prompt session ID + genuine UI_READY | Live PASS |
| S4 | Owned stop + cleanup | session STOPPED + no owned process | Live PASS |
| S5 | Fresh positive window focus | SDL + Win32 bool samples | Live PASS |
| S6 | Focus-loss input rejection | real false focus + rejected new press | **NOT VERIFIED LIVE** |
| S7 | Focus recovery | real false→true transition | **NOT VERIFIED LIVE** |
| K1 | Keyboard accepted/consumed | queue ack + evidence down/up | Live PASS |
| K2 | Keyboard action visibly affects UI | before/after state/image | NOT VERIFIED |
| M1 | Mouse move accepted/consumed | game evidence, correct coordinates | NOT VERIFIED LIVE |
| M2 | Mouse click/release | game evidence, no held button | NOT VERIFIED LIVE |
| M3 | Mouse click visibly affects UI | before/after menu | NOT VERIFIED LIVE |
| M4 | Screenshot coordinate mapping | image/window/drawable mapping proof | NOT VERIFIED LIVE |
| T1 | Versioned player/map/health telemetry | fresh MCP snapshot and tests | NOT IMPLEMENTED/VERIFY |
| R1 | Keyboard/mouse replay consumers | replay evidence and tests | MOUSE CONSUMER MISSING |
| R2 | Bug Capsule from AI testcase | reproducible capsule + hashes | NOT VERIFIED |
| F1 | Integrated AI test | observe→act→confirm→evidence→replay | NOT VERIFIED |
| O1 | No unauthorized actions | config/audit/cleanup | Maintain every phase |

Use the exact status labels defined in Section 2.6, not vague “mostly working.”

---

# 7. COMMANDS AND OPERATING NOTES FOR WINDOWS

## 7.1 Starting JCode in the worktree

From **PowerShell**:

```powershell
cd 'C:\Users\conne\Barony-----Automatia'
jcode
```

Or for a single non-interactive task (if supported by the installed JCode version):

```powershell
cd 'C:\Users\conne\Barony-----Automatia'
jcode run 'Read docs/AUTOMATIA_JCODE_MASTER_PLAN.md and the latest progress checkpoint, then execute the next permitted non-destructive engineering milestone. Save the acceptance report and checkpoint; stop at authorization gates.'
```

JCode also offers persistent `jcode serve` / `jcode connect` functionality in documented versions. **A persistent server does not remove the need for a running JCode process, an active task, required permissions, and a machine that stays awake.** It is not a guarantee of background scheduling or completion while the computer is off.

## 7.2 How to attach the plan to a JCode session

Save this file in the repo as:

`docs\AUTOMATIA_JCODE_MASTER_PLAN.md`

Then send **one message inside JCode**:

> Read `docs/AUTOMATIA_JCODE_MASTER_PLAN.md` in full and follow its Section 0 directives. Act as the ongoing lead agent for the remaining Automatia MCP gameplay automation roadmap. Implement, test, diagnose, document, and move automatically through each safe milestone. Keep progress in the prescribed checkpoint files, and ask me only for the specific authorization gates in Section 2. Start with the current Phase 3C.1 non-launch preflight. Do not launch the game just because this message references live tests. Preserve all current dirty worktree edits, don't commit or push, and do not spawn swarms without asking.

For future fresh sessions, use:

> Resume Barony Automatia from `docs/AUTOMATIA_JCODE_MASTER_PLAN.md` and `docs/AUTOMATIA_JCODE_PROGRESS.md`. Read current source and the acceptance matrix. Continue with the next independently executable milestone; do not redo completed work or ask for a new roadmap.

## 7.3 MCP command shape (illustrative, not permission)

The local MCP server supports a stdio launch roughly of this form; use only when verifying config, and add authorization flags **only after user approval** for the exact live test:

```powershell
python -B -u tools/automatia_mcp.py --repo-root . --build-dir build-codex-master-steam-p3b --config Release --data-dir 'C:\Program Files (x86)\Steam\steamapps\common\Barony'
```

Keep the active `.mcp.json` and `.jcode/mcp.json` compatible and disable control by default. Do not create duplicate competing servers. Authorized flags for approved local game control are `--enable-game-control` and `--developer-authorized-game-control`; test execution has **separate** gates and is not implicitly approved by a game authorization.

## 7.4 Test invocation philosophy

Inspect the current test scripts and build targets before running. Typical focused commands from the repo root, when safe and present:

```powershell
python -B tests/automatia_game_control_tests.py
python -B tests/automatia_mcp_tests.py
python -B tests/automatia_mcp_execution_tests.py
cmake --build build-codex-master-steam-p3b --config Release --target automatia_ui_tests --parallel 4
cmake --build build-codex-master-steam-p3b --config Release --target barony --parallel 4
```

Use tests appropriate to changed code; don't run all commands blindly every phase. Locate generated native test binaries before invoking. Existing Windows symlink privilege skip is known; distinguish it from a failure. Check `git diff --check` but do not “clean” the repository.

## 7.5 Safe local authorization/restoration runbook

When the owner has authorized a **specific bounded** live test:
1. Record approval scope and session count in progress checkpoint.
2. Snapshot exact original `.mcp.json` and `.jcode/mcp.json` contents; make temporary, minimal changes for exact build/data/gates.
3. Reload the actual active JCode MCP connection and confirm the effective server configuration and available tools.
4. Start at most the approved number of owned sessions. Track IDs/PIDs, evidence roots, timeouts and remaining budget.
5. On any failure/timeout/safety uncertainty, release input, stop owned process, confirm exit, retain logs/screenshots; **no automatic retry** outside approved count.
6. Restore both MCP configs byte-for-byte as feasible and reload. Confirm game/test execution disabled; verify no owned game process remains.
7. Report actual evidence and any blocked items, then continue safe offline engineering.

---

# 8. FAILURE POLICY AND AVOIDING THE PREVIOUS LOOP

Repeated earlier sessions tried to prove manual focus loss, but the game always reported positive focus. This is an unresolved **observation** problem, not evidence that every other component is broken.

Rules:
- Do not run the same live focus-loss experiment indefinitely. If another approved supervised attempt yields no real transition, record `FOCUS_TRANSITION_NOT_OBSERVED`, preserve history, request an independently confirmed manual foreground switch or better instrumentation, and move on to Phase 3D/3E.
- Do not add instrumentation just because a user-requested Alt+Tab was not observed. A request is not proof an action happened.
- Prefer inspecting `focus_history` and `automation.jsonl` for event data. Beware that a 32-entry history could roll over; persisted transition events provide longer-lived evidence. Check actual implementation to see whether identical samples consume entries.
- Do not treat Windows owner-terminated process exit code `1` as spontaneous game crash without supporting diagnostics.
- Do not treat a stale source-text characterization assertion as a gameplay crash; the historical Playable-Z assertion was corrected, and failure classes now distinguish assertion failure vs abnormal process exit vs unknown ordinary nonzero exit.
- Don't turn M0–M12 characterization or Steam/LAN/VR test constraints into unbounded engineering detours.
- Track intermittent native access violation as unresolved unless reproduced with evidence.
- Actual protocol/readiness, input consumption, and UI effect are separate proofs; preserve those distinctions throughout.

---

# 9. WHEN TO INTERRUPT THE OWNER

Interrupt only for a clear reason. Examples:

1. **Live supervised test:** “Phase 3C.1 is ready. I need your approval for ONE owned local game session using the isolated Steam-enabled build and licensed data. It will use a bounded mouse movement, at most one safe menu click, screenshots and cleanup. Do you authorize this one session?”
2. **Manual desktop action:** “The test is running and Barony is ready. Please foreground the Barony window; I will poll focus automatically. Do not reply until I stop or ask you to.”
3. **Scope change:** “A confirmed issue requires altering [specific subsystem] outside the plan. Here is the evidence and minimal proposed fix. Approve this expansion?”
4. **External system:** “A real Steam second participant / headset / second machine is required; I cannot validate that without your setup and approval.”
5. **Major irreversible action:** Explicit permission for git commit/push, deletion, external upload, cloud saves, or installing system software.

Otherwise, keep coding and testing; the owner should not have to consult another AI between milestones.

---

# 10. COMPLETION DEFINITION

Do not announce “everything is complete” unless:

- Phase 3C mouse interface has clearly documented implementation and actual live acceptance or explicit blocked criteria.
- Phase 3D telemetry is versioned, correct, fresh, scoped, and tested.
- Phase 3E keyboard/mouse action replay demonstrably reproduces declared scenarios with evidence, or unsupported parts are explicitly documented.
- Phase 3F delivers a supervised, observable agent-driven menu/game scenario with screenshot and structured evidence, plus an appropriate replay/capsule result under the supported platform/build.
- MCP defaults remain disabled; no leaked processes, held inputs, config permission flags, or damaged saves.
- Main test and build contracts remain compatible with Steamworks ON, 15-player support, EOS/PlayFab OFF.
- The current dirty worktree has been preserved, and all changes/reports are inspectable without a forced commit.
- Outstanding items (e.g., live focus-loss, external LAN, second-party Steam, VR hardware, cross-build replay) are explicitly marked BLOCKED/NOT TESTED, not quietly represented as passes.
- The owner receives a concise final handoff with verified results, files touched, artifact paths, unresolved limitations and optional swarm next step.

**Begin now with Section 0 and Phase 3C.1 non-launch preflight. Execute allowed milestones autonomously, leave durable checkpoint files, and ask for human approval only at the defined gates.**

## Superseding Phase 3E checkpoint: bounded map-geometry capture, 2026-11-09

The production runtime graph now captures bounded core map geometry from an actual `map_t` and can reconstruct the scoped geometry into an independently owned detached `CandidateMap`. This complements, but does not extend to a complete world restore, the earlier bounded Entity/Item graph work. Geometry capture and reconstruction enforce bounds, floor identity/index consistency, canonical ordering, and explicit omissions. A successful bounded fixture is not proof of complete world restoration.

Release verification: focused CTest 4/4; evaluator 24/24; MCP bridge 31 passed/1 Windows symlink-privilege skip; execution lifecycle 21/21; targeted capability gate 3/3. Release executable SHA-256: `3d8867001aeedb3342203f2e6313095d5c9d4c10737d8e5b5edf40bd8b057e16`. Steamworks and 15-player support ON; EOS/PlayFab OFF. No Barony process was launched and permissions were not changed.

Native deterministic restore capability remains 0 and the v2 prelaunch gate remains fail-closed. Full Player and ownership state, complete world/floor state, RNG restoration, derived initialization, first-post-update canonical equivalence, and external-write containment remain blockers. Historical Z-offset and RNG divergence causes remain unresolved. Preserve all historical evidence. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. See `docs/AUTOMATIA_PHASE3E_NATIVE_ENGINE_RECONSTRUCTION_20261109.md` for implementation scope and test detail.

## Superseding integrated checkpoint round-trip, 2026-11-12

The production `captureRegisteredObjectGraph()` payload now includes bounded core map geometry and registered real Entity/Item data in one graph, and `CandidateMap::restoreRuntimeGraph()` reconstructs that combined payload into one independently owned candidate. The Release lifecycle regression exercises this integrated entry point and verifies geometry, list/registry ownership, exact entity/item UIDs and allocator cursors, parent/child links, age `579` before and `580` after the fixture update, inventory ownership/references, and matching ENTITIES, INVENTORY, and PLAYABLE_Z hashes. Successful and rejected candidates leave the source/active fixture unchanged and are safely destructible.

Player capture now reads actual global `Player` entries that refer to the captured map and records bounded binding metadata. Candidate reconstruction resolves each binding by exact UID to the newly reconstructed real Entity and candidate map identity. The native test verifies the resolved candidate Entity/list/map reference using a controlled binding record; it does not instantiate/restore the full production `Player` object. Complete Player/Stat/equipment/hotbar state and actual Player-object rebinding remain unsupported and are explicit blockers, not PASS evidence.

Verification on 2026-11-12: Windows Release `barony` target built; focused Release CTest subset passed 4/4 (`automatia_bug_capsule`, `automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, `automatia_evidence`); authoritative evaluator 24/24; fail-closed new-reference capability tests 8/8; `git diff --check` passed (only existing line-ending normalization notices). Executable SHA-256: `b6373b56c9ebade8ae1ace48f35ede1f74b56054979260f4a630fac18ce4bf68`. Build flags verified: Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots), EOS/PlayFab OFF. No Barony process launched. Capability remains 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Next blocker is complete production Player/world/floor/RNG state and lifecycle initialization plus first-post-update canonical equivalence.

## Superseding Player restoration boundary, 2026-11-12

Removed the detached `CandidatePlayerBinding` record as a purported restoration result. A nonempty `player_bindings` array is still structurally validated, but `CandidateMap::restoreRuntimeGraph()` now rejects it before candidate construction with an explicit unsupported production `Player`/`Stat` restoration error. Regression coverage verifies the candidate remains empty, entity/item allocators and active-map state remain unchanged, and every `players[]` pointer and `Player::entity` pointer remains unchanged. The bounded geometry + Entity/Item round trip remains exercised with an empty binding array.

Actual Player restoration is **not implemented**. Production capture already records canonical `PlayerState` in the checkpoint's diagnostic runtime projection and captures a smaller engine-graph binding record. `Player` is not a passive record: its constructor initializes many UI/controller subobjects and binds `cam` to global `cameras[playernum]`; its destructor calls GUI cleanup and deletes `Player::entity`. The candidate currently owns reconstructed entities through its map list/registry, so directly assigning a candidate Entity to a live Player would create conflicting destruction ownership. `PreparedWorldActivationPlan::completeForWorldPublication()` remains false, and no ownership-transfer API/test currently establishes the boundary at which this binding is safe. The existing EDITOR lifecycle target does not link/construct a production Player object; earlier direct Player linkage attempts required broad game/UI globals and unresolved dependencies. No fake Player object or fabricated references were added.

This is a fail-closed correction, not a completed Player milestone. Focused CTest passed 4/4; Phase 3E evaluator 24/24; new-reference fail-closed capability gate 8/8. Release `barony` rebuilt successfully, SHA-256 `083cc9c279b4ebe8bc13509f06b3504837664e299dd0d1f964f64ac547e47c0b`. Steamworks and 15-player support ON; EOS/PlayFab OFF. No Barony process launched. Native deterministic-restore capability remains 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding candidate-owned canonical Player-state increment, 2026-11-12

The existing checkpoint-v2 runtime Player schema is now parsed into candidate-owned canonical state in the same production geometry + Entity/Item reconstruction path. The candidate validates exact Player Entity UID, map/floor/transform agreement, inventory owner identity, hotbar/equipment references, UID uniqueness/allocator bounds, and stored PLAYER/INVENTORY hashes. Candidate-owned equipped Item instances are reconstructed from the fields in the existing canonical projection. The combined fixture compares PLAYER, INVENTORY, ENTITIES, and PLAYABLE_Z category hashes; negative cases reject missing state, wrong UID, transform/floor mismatch, invalid hotbar references, and inconsistent PLAYER hash without changing active-world state.

This does not yet reconstruct an actual `Player`/`Stat` object, publish global `players[]`/`Player::entity`, preserve all runtime-only item and gameplay ownership fields, or validate the first post-restore simulation update. The successful fixture uses a controlled canonical snapshot through the production full-runtime serializer/parser. Native deterministic restore capability remains 0 and the MCP gate remains fail-closed. Full world/multi-floor state, RNG restoration, derived startup initialization, and first-post-update canonical equivalence remain open; historical +2.25 Z and tick-583 RNG attribution remain unresolved.

Verification: Release `barony` and lifecycle-test targets built; focused CTest 4/4; evaluator 24/24; MCP bridge 31 passed/1 Windows symlink-privilege skip; execution lifecycle 21/21; game-control/prelaunch 89/89. `git diff --check` passed. Executable SHA-256 `b0b4223d4927344b8456b5f5e56be9512b743f1cc3517be31e03c36858493964`; Steamworks/15-player ON, EOS/PlayFab OFF. No game process or launch. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. See the detailed Phase 3E native reconstruction report for implementation boundaries and exact negative coverage.
