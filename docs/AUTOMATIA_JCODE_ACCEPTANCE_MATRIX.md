# Automatia JCode Acceptance Matrix

## Current 2026-11-13 checkpoint: schema v8 Player quick-turn restoration and heap-backed tile index

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Player runtime projection | PASS, bounded | Schema 8 captures/restores quick-turn rotation, start tick, active flag, configured direction, and speed. Candidate projection verifies exact round-trip and rejects invalid settings. Includes schema-v6 shoot mode and hotbar selection/mode/latch. |
| Authentic production update | PASS, narrow | Linked test calls real `PlayerMovement_t::handlePlayerMovement(false)` on source and candidate and compares velocity. It also runs real `actFlame` through the production scheduler on source/candidate Entities and compares age/lifetime, movement, deletion/index cleanup and canonical hashes. Not `actPlayer()`/`gameLogic()` or full simulation equivalence. |
| Native production-linked regression | PASS, bounded | Focused native CTests 4/4; Player/Stat test 10 repeated runs. The regression constructs a stack-local `TileEntityListHandler` after its 256x256 compatibility grid became heap-backed; asserts handler <64 KiB and verifies actual insertion/cleanup. Invalid coordinates reject before index mutation. |
| Tile-index crash status | PARTIALLY ADDRESSED, exact historical causes not fully reproduced | Heap-backed storage removes the oversized inline stack object and safely exercises stack-local construction. Current production-linked fixture advances real `actFlame` through the production entity scheduler across a tile boundary and checks source/candidate bucket membership and cleanup. Historical `0xC00000FD` is consistent with stack exhaustion but was not reproduced. A separate `0xC0000005` from the removed synthetic `x += 16` experiment remains unattributed; the real behavior path passing is regression coverage, not proof of that crash's root cause. Preserve prior evidence. |
| Full safe Release CTest | PASS, 35 available tests; 1 disabled | `ctest -E ^automatia_entity_deletion_lifecycle$`: 35 passed, 1 explicitly disabled. Unfiltered CTest was also attempted and correctly failed because `automatia_entity_deletion_lifecycle_tests.exe` is absent after its known link failure; it is NOT RUN, not counted as a pass. |
| Offline evaluator | PASS, offline | Phase 3E evaluator 24/24. MCP execution lifecycle 21/21 and Game Control 89/89 were verified earlier. Offline results do not establish authoritative live replay. |
| Native restoration / Phase 3E | FAIL / unsupported | `makeFullRuntimeState()` sets `runtime_restore_supported: false`; public capsule API has validation and Player parsing but no full-state restore entrypoint. Bounded `reconstructRegisteredObjectGraph()` is not a full capsule startup restore. Capability 0, fail-closed; Phase 3F/S6 NOT TESTED. |
| Legacy deletion lifecycle target | FAIL TO LINK / NOT RUN | Manual target includes `automatia_entity_registration.cpp`, but still fails at link with 244 unresolved externals including duplicate `players` and broad Player/UI/game dependencies. Not a passing test. |

Current Windows Release `barony.exe` SHA-256: `52f374ff022cb8fc1fc906877bdcb32426b96a4d596366705e6441ad62d453d7`. Steamworks and 15-player support ON, EOS/PlayFab OFF. Game and editor Release targets built. Read-only Automatia status reports game control and test execution disabled/unauthorized, with no process/session launched. `git diff --check` passes with LF/CRLF notices. Historical tile-index outcomes remain preserved; the inline-stack hazard is structurally addressed and the present real cross-tile entity path passes, but neither historical crash was reproduced and the follow-on access violation remains unattributed. Native deterministic-restore capability remains 0; replay remains blocked; Phase 3E FAIL.

## Previous checkpoint: runtime graph v9 room metadata

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Map metadata restoration | PASS, bounded | Graph v9 / geometry schema 3 serializes authored room groups with the production serializer and captures procedural-room fields. CandidateMap restores both. Linked test round-trips non-default values and rejects malformed room-group bytes before candidate mutation. `map_runtime_context` remains omitted. |
| Production behavior update | PASS, narrow | Source and CandidateMap-restored Entities execute real `actFlame` via production scheduler. Age/lifetime, velocity/position, tile bucket updates, self-deletion and canonical categories match. Not `actPlayer()` or full `gameLogic()`. |
| Tile-index regression safety | PASS, isolated production-linked test | Heap-owned indexes cover detached staging/cleanup, active-index preservation, nonempty-destination refusal, partial insertion rollback, and prepared tile-index publication. Not a full activation transaction. Historical `0xC00000FD`/`0xC0000005` remain preserved; follow-on AV cause unproven. |
| Native tests | PASS, bounded | Current v9 focused production-linked CTest passed 1/1. Prior v8 full safe Release CTest passed 35/35 enabled tests. `playable_z_runtime_characterization` disabled; legacy `automatia_entity_deletion_lifecycle` excluded due 242 unresolved symbols and is not counted. Full CTest must be rerun on v9 before closeout. |
| Offline evaluator / MCP execution | PASS, offline, prior v8 | Phase 3E evaluator 24/24; MCP execution lifecycle 21/21. These results predate v9 and do not establish live replay acceptance. |
| Native deterministic startup restoration / authoritative replay | FAIL / unsupported | Capability 0, replay gate remains closed; Phase 3E FAIL, Phase 3F/S6 NOT TESTED. Full Player/Stat/world/RNG/timer restore and successful initialization/publication are missing. |

Most recent game binary predates v9 edits: SHA-256 `03006cc911c8a416d487a680556032008fa67a90e9e48d590c13c07d8657a187`. Rebuild required for current source identity. Build flags: Steamworks and 15-player support ON, EOS/PlayFab OFF. No game launch; no Barony process. Final v9 full-suite, evaluator and `git diff --check` validation pending.

## Current runtime graph v6 and scheduler-boundary follow-up, 2026-11-13

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Candidate world-UI membership and ordering | PASS, bounded | Graph v6 captures/restores `worldUI` node ownership and exact contiguous order; rejects missing and duplicate metadata and validates backreferences. |
| Production scheduler pass equivalence | PASS, narrow | Same production scheduler-list routine advanced isolated source and candidate list contexts in worldUI-then-entities order; canonical PLAYER/ENTITIES/INVENTORY/PLAYABLE_Z matched after. Player behaviors were nulled, so no `actPlayer()` or full `gameLogic()` equivalence. |
| Native deterministic startup restoration | FAIL / unsupported | Capability remains 0; MCP full-state gate still rejects. |

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Candidate creature-list ownership | PASS, bounded | Production graph captures/validates explicit creature-list membership and reconstructs using the candidate map's creature list; bidirectional list/node/entity checks pass. |
| Entity list execution order | PASS, bounded | Explicit contiguous registration-order field preserves source traversal; permuted JSON record order restores correctly, duplicate order rejects. Identity mapping remains runtime-UID based. |
| Linked native regression | PASS | `automatia_player_stat_binding` 1/1 after graph schema v5 change. |
| Real simulation update / startup restore | NOT TESTED / BLOCKED | Isolated candidate is not published. Full gameLogic/update requires active global world, tile/deletion systems, input/timers and behavior state. Native capability remains 0; do not launch unsupported replay. |

## Superseding integrated two-authored-floor candidate fixture, 2026-11-13

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Production geometry + Entity/Item/Player/Stat capture and reconstruction | PASS, bounded | Single linked `automatia_player_stat_binding` fixture exercises production capture and `CandidateMap::restoreRuntimeGraph()`, including two registered Entities, Player/Stat/Item ownership, exact UID/age, default floor, and authored floors 1 and 2 with Entities associated to both. |
| Entity-local RNG identity mapping | PASS, bounded | Persistent-ID and runtime-UID Entity streams both restore exact state and next 64 bytes. |
| Canonical state | PASS, bounded | PLAYER, ENTITIES, INVENTORY, and PLAYABLE_Z source/candidate hashes match; canonical contract unchanged. |
| Invalid floor and incomplete/corrupt references | PASS, fail-closed | Invalid runtime floor ownership, duplicate serialized floor ID, missing RNG owner, malformed RNG, invalid Player Entity UID, and incomplete Stat payload reject; active-world bindings/map/allocators remain unchanged. |
| Focused native / evaluator / MCP capability tests | PASS 5/5 / 24/24 / 3/3 | Release CTest plus offline suites. |
| Full deterministic restore and simulation equivalence | BLOCKED | Candidate is not published; bounded two-authored-floor coverage is not complete floor lifecycle support. No genuine first update, broad world state, all RNG owners, or startup initialization verified. Capability remains 0. |

Release `barony.exe` was rebuilt after adding a production CandidateMap invariant requiring every registered Entity floor to exist in the candidate map. SHA-256: `9bcabde8904fa94e23ce457fc66bc53fc285d078634c2fb0c1918bd1ac44d497`. Focused native CTest 5/5; evaluator 24/24; MCP bridge 31 pass/1 Windows symlink-privilege skip; execution 21/21; game-control 89/89. Steamworks/15-player ON, EOS/PlayFab OFF. No game launch. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding candidate RNG identity round-trip checkpoint, 2026-11-12

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Five core named streams | PASS, bounded | Candidate-owned `BaronyRNG` exact state and next 64 bytes match. |
| Entity-local RNG streams | PASS, bounded | Persistent/runtime identity resolves to candidate-owned Entity; exact state and next 64 bytes match. Entity owns restored stream. |
| Canonical RNG category | PASS, bounded | Existing hash recomputed over core and Entity RNG states, unchanged hash contract. |
| Invalid RNG identity/state | PASS, fail-closed | Unknown stream and missing persistent owner reject without mutating active bindings/allocators. |
| Focused native CTest | PASS 5/5 | Capsule, restore lifecycle, evidence, Playable-Z characterization, Player/Stat binding. |
| Phase 3E evaluator / MCP capability gate | PASS 24/24 / 3/3 | Offline evaluator and targeted fail-closed regressions. |
| Native deterministic restore capability | 0 / BLOCKED | Candidate-owned restoration is not process-global RNG publication, complete world restore, startup initialization or genuine simulation equivalence. |

Release `barony.exe` SHA-256: `b5c64c5e5c9133ccd26438bd048c56841a90cc5ff858a1194c61d6f3cfcac2b6`. Steamworks/15-player ON, EOS/PlayFab OFF. No game launch.

## Superseding production Player capture integration, 2026-11-12

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Production source snapshot populates v2 mutable Player/Stat payload | PASS, compiled production path | `automatiaBuildEvidenceSnapshot()` calls the shared production capture helper; the resulting `Snapshot` is passed to `makeFullRuntimeState()`. Capture failure leaves payload incomplete and full-state creation fails closed. |
| Exact Player-to-Stat binding validation | PASS, bounded | Helper requires valid slot and exact `Entity::getStats()` pointer. This verifies supplied object binding only, not full candidate world activation. |
| Focused native Release tests | PASS 4/4 | bug capsule, restore lifecycle, evidence, and linked Player/Stat binding. |
| Genuine first engine update | NOT TESTED | `gameLogic()` still requires process-global world/input/network/script/timer context. |
| Complete Player/world/RNG restoration | BLOCKED | Runtime Player coverage is partial; world/floor, RNG, startup publication/initialization and post-update equivalence remain unsupported. |
| Native deterministic restore capability | 0 / BLOCKED | MCP prelaunch remains fail-closed. |

## Superseding Player/Stat payload and update checkpoint, 2026-11-12

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Mutable Player Stat capture/reconstruction | PASS, bounded | Versioned full-state schema 2 captures/restores limits, experience/level, gold/hunger, random modifiers, misc flags, level progression arrays, proficiencies, effect accretion, defending/parrying, and Player last position. |
| Strict payload completeness | PASS | Missing fields/array widths reject before candidate restoration. |
| Production object round trip | PASS, bounded | Real production Player/Stat/Entity candidate test verifies non-default values, ownership and canonical projection. |
| Genuine first `gameLogic()` update | NOT TESTED / BLOCKED | Candidate is unpublished; function consumes broad global input/world/network/script/timer state. No global swapping or fake update was used. |
| Full Player gameplay state | BLOCKED | Input/action state and multiple Stat-owned runtime collections remain unsupported. |
| Legacy entity-deletion lifecycle target | NOT RUN | Executable absent after 241 unresolved production-link symbols; this distinct coverage was not removed or declared superseded. |
| Native deterministic restoration capability | 0 / BLOCKED | Full world, RNG, startup publication/initialization and first-update equivalence remain unsupported. |

## Superseding Player/Stat linked-harness result, 2026-11-12

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Production Player/Stat/Entity candidate round trip | PASS, bounded | Opt-in full-engine-linked `automatia_player_stat_binding` ran and passed. |
| Candidate Stat lookup with global bindings untouched | PASS | Candidate Entity resolves candidate-owned Stat; `players[]`/`stats[]` remain unchanged during staging and destruction. |
| PLAYER canonical projection | PASS, bounded | Source and reconstructed production projection hashes match. Full gameplay state is not represented. |
| Legacy isolated Player lifecycle link target | BLOCKED | 241 unresolved engine/UI/global symbols; executable absent, not run. |
| First real simulation update | NOT TESTED | No genuine `gameLogic()` call. |
| Native deterministic restore capability | 0, fail closed | Full Player/world/startup/RNG contract remains incomplete. |

Focused native selection: 5 passed, 1 not run, 1 disabled. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. No launch.

## Player/Stat verification follow-up, 2026-11-12

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Candidate Player/Stat missing-owner validation | Implemented, build verified | Null ownership is checked before references are followed. |
| Production Player/Stat runtime round trip | BLOCKED | Test target fails to link: 241 unresolved engine/UI/global symbols. No actual Player/Stat test pass is claimed. |
| Focused independent native CTests | PASS, 3/3 | Bug Capsule, restore lifecycle, and evidence. |
| Acceptance and MCP gates | PASS, 24/24 + 8/8 + 21/21 | Evaluator, capability/identity gate, execution lifecycle. |
| Native deterministic restore capability | 0 | Full Player/Stat capture, production binding, initialization, and first-update equivalence are not established. |

Current Release SHA-256: `6309df910f585d8a08964daa04e8d322c4c88a7c16ed1f99c8d8e1e54f034337`. Steamworks/15-player ON; EOS/PlayFab OFF. No launch. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding Player/Stat staging checkpoint, 2026-11-12
| Requirement | Result | Evidence / limitation |
|---|---|---|
| Candidate-owned real Player and Stat staging | PARTIAL, unverified runtime round trip | Production path constructs detached `Player`/`Stat`, binds Player non-owningly to the candidate Entity, moves actual inventory nodes into Stat ownership, stages projected equipment/hotbar and checks canonical projection. Global `players[]`/`stats[]` remain untouched. |
| Complete Player/Stat capture and restoration | BLOCKED | Full runtime fields are not captured. `Entity::getStats()` resolves through global `stats[slot]`; no safe candidate/startup binding or first-update comparison exists. |
| Candidate Player native regression | BLOCKED at link | Lifecycle test compiling `player.cpp` fails with 241 unresolved engine/UI/global symbols. No Player runtime round-trip test passed. |
| Other focused Release CTests | PASS, 3/3 | `automatia_bug_capsule`, `automatia_restore_lifecycle`, `automatia_evidence`; this does not cover CandidateMap Player restoration. |
| Authoritative evaluator / MCP gate | PASS, 24/24 and 8/8 | Existing acceptance verdict semantics and fail-closed capability/identity checks passed. |
| Native deterministic restore capability | 0 / NOT SUPPORTED | Partial candidate state is not full startup restore. |
| Phase status | Phase 3E FAIL; Phase 3F/S6 NOT TESTED | No game launch occurred. |

Release SHA-256 `a4f44b993c098da278e6f821db7217aa69ec1f5451dd12b93105c7e6e6b853d1`; Steamworks/15-player ON, EOS/PlayFab OFF.

## Superseding process-isolated startup checkpoint, 2026-11-09

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Disposable-process failure containment | PASS, Windows MCP path | New per-session CWD/evidence root and owned Job Object; native fatal restore failure stops startup before UI_READY; supervisor terminates failed owned process. Does not prove every possible external write is session-local. |
| Rollback into previously running world for Phase 3E | Not required by this startup-only design | Only applies to a fresh disposable owned process. Ordinary in-process `WorldState::activate()` remains non-transactional. |
| Full native deterministic restoration | BLOCKED / capability 0 | Full v2 world/player/floor/RNG restoration and successful activation validation remain unsupported; preflight stays fail-closed. |
| Focused Release CTest | PASS, 4/4 | Restore lifecycle, entity-deletion lifecycle, UI, Playable-Z characterization. |
| Python regressions | PASS with one environment skip | Evaluator 24/24; MCP bridge 31 passed/1 skipped; execution 21/21; game-control 89/89. Aggregate 166, 165 passed, 1 skipped, 0 failed. |
| Phase 3E | FAIL / BLOCKED | No live launch; process isolation is containment, not restoration proof. Phase 3F/S6 NOT TESTED. |

Release SHA-256: `573acc6c8c67ed70dc6b32117b5da76f3043b5a84429e0134cf41728f5f3d457`. Steamworks/15-player ON, EOS/PlayFab OFF. MCP configs unchanged and disabled; no Barony process. `git diff --check` passed with line-ending normalization notices. See `docs/AUTOMATIA_PROCESS_ISOLATED_RESTORE.md`.

## Latest activation preparation, 2026-11-09

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Player binding prevalidation/staging | PASS, bounded | Destination Player entity pointers are resolved and verified as owned by destination entity/creature lists before publication, then assigned after map exchange. |
| Activation transaction | BLOCKED | Lightmap/ambient, audio, visibility/chunk and global path-map work remain fallible after publication; no complete rollback or non-failing commit. |
| Focused Release CTest | PASS, 3/3 | Restore lifecycle, entity deletion lifecycle, playable-Z characterization. |
| Native deterministic restore capability | 0 / NOT SUPPORTED | MCP gate remains fail-closed. Current executable SHA-256: `1c17cf7c902756ea9f07ec982be2e5eced9a391e274f3668005042586bee82b1`. |

## Superseding bounded activation preparation: 2026-11-09

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Detached destination tile-index preparation | PASS, bounded | Production `TileEntityListHandler` builds candidate buckets before map publication; candidate pointers are cleaned on failed/discarded preparation. |
| Runtime map references and vertical navigation | PASS, preparation bounded | Pointer/dimension fields, floor IDs, and derived navigation graphs for both instances are constructed before mutation and published by vector/graph swaps. |
| Preparation failure isolation | PASS, tested subset | Handler allocation, insertion, invalid placement, and nonempty publication target cases preserve active index and map invariants. |
| Full activation transaction | BLOCKED | Player rebinding, lightmap/ambient work, ambience/audio, visibility/chunks, and global path-map generation remain after publication. No complete rollback or whole-commit no-fail proof. |
| CandidateMap activation/full native restoration | NOT SUPPORTED | No complete player, geometry, floor, RNG, canonical state restore or activation transaction. |
| Native deterministic restore capability | 0 / NOT SUPPORTED | MCP gate remains fail-closed. |
| Phase 3E | FAIL | No live acceptance or full deterministic restoration; Phase 3F/S6 NOT TESTED. |

Focused Release CTest passed 3/3 (`automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, `playable_z_characterization`). Release `barony` SHA-256: `adc3b390fa6fbc67fafed378f881cd62028705f39c0edf11c28eda576aca6ac4`. Python: evaluator 24/24; MCP bridge 31 passed/1 skipped (Windows symlink privilege); MCP execution lifecycle 21/21; game-control 88/88. `git diff --check` passed with existing autocrlf notices only. No failures; no launch.

## Superseding activation-boundary result: 2026-11-09

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Preflight active/detached registry exchange | PASS, BOUNDED | Production helper validates existing map pointers/identities and preallocates replacement strings; commit swaps existing mapped values and active identity without registry insertion/erasure. |
| Optional shop mask preparation | PASS, BOUNDED | Allocation occurs before map publication; ownership transfers after the swap. Existing optional-allocation warning behavior is retained. |
| Complete activation transaction | BLOCKED | `refreshRuntimeReferences`, lightmaps/ambience, visibility/chunks, tile index, path maps, and player rebinding remain post-publication side effects/fallible work. No complete rollback or no-throw proof. |
| CandidateMap activation | NOT IMPLEMENTED | Candidate is not a registered `MapInstance`; no ownership transfer or real activation test. |
| Native deterministic restore capability | 0 / NOT SUPPORTED | Fail-closed gate unchanged. |
| Phase 3E | FAIL | Full-state restoration and deterministic acceptance remain unverified. Phase 3F/S6 NOT TESTED. |

Verification: Release targets built; focused CTest 3/3; gate tests 4/4; evaluator 24/24; `git diff --check` passed. Executable SHA-256 `f6199a8393c053ac08c86aae5a5f37fa6fd4b9afa2fc69f8d387c9b50ea4212d`.

## Superseding isolated candidate construction result: 2026-11-09

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Bounded detached `map_t` geometry and private list ownership | PASS, construction-only | Candidate owns bounded zeroed tiles, entity/creature/worldUI/inventory lists, map entity registry, and private UID cursors. Not a registered `WorldState::MapInstance`. |
| Real Entity/Item construction and candidate discard | PASS, bounded fixture | Production Entity constructor and actual Item object used. Active map geometry/list/registry, player bindings, global UID cursors, deferred-deletion queue, and production RNG snapshot remain unchanged. |
| Construction failure cleanup | PASS, injected boundaries | Geometry allocation, Entity list insertion, UID allocation, registry insertion, Item allocation, and inventory-list insertion faults leave candidate safely disposable and active invariants unchanged. Does not emulate every allocator/system failure. |
| Full map/player/world state reconstruction | BLOCKED | Authored geometry, full Player/Stat/equipment/hotbar, all entity/list types, multiple playable floors, RNG checkpoint restoration, canonical full-world validation unsupported. |
| Safe activation/commit or rollback | BLOCKED | `WorldState::activate()` mutates global ownership before later potentially allocating work and has no complete rollback journal. Candidate is never activated. |
| Deterministic native restore capability | 0 / NOT SUPPORTED | MCP capability gate stays fail-closed. Bounded construction tests do not qualify capsules for replay. |
| Phase 3E | FAIL | Historical state divergence and full deterministic restoration are unresolved. Phase 3F and S6 remain NOT TESTED. |

Verification for this checkpoint: focused Release CTest 5/5; prelaunch capability Python regressions 4/4; authoritative Phase 3E evaluator 24/24; Release `barony` build succeeded. Executable SHA-256 `0fe99f80d196860548d04a19dc679710ffecf44721e93ea2f07b9f58637e9b87`. Steamworks/15-player ON; EOS/PlayFab OFF. Full mutation/ownership notes: `docs/AUTOMATIA_DETACHED_WORLD_CONSTRUCTION.md`.

## Superseding detached-world transaction status: 2026-11-09

| Gate | Current result | Evidence / limitation |
|---|---|---|
| Detached map staging from v2 capsule | BLOCKED | Payload omits actual map geometry and complete runtime ownership graph; existing `loadDetachedMap()` uses shared registry and legacy globals rather than isolated candidate ownership |
| World commit with rollback guarantee | BLOCKED | `WorldState::activate()` swaps globals before subsequent allocating/setup work and has no transaction journal; no no-throw commit/rollback proof or production test exists |
| Production checkpoint-to-world restoration | NOT IMPLEMENTED | Production prepare validates graph, then rejects before world mutation; bounded graph reconstruction is isolated-only |
| Native deterministic restore capability | 0 / DISABLED | Remains fail-closed until complete supported world contract and transactional lifecycle are verified |

The next required milestone is a detached `map_t` owner that stages geometry, all lists/registries, floors, player and inventory references, allocator state and required RNG without mutating active globals, then commits through a proven no-throw swap or complete rollback mechanism. Preserve the pending-deletion guard; do not use teardown that drains the global deletion queue as generic rollback. Phase 3E remains FAIL; Phase 3F/S6 NOT TESTED.

## Superseding production graph-preflight status: 2026-11-09

The production capsule restore prepare path now calls the bounded graph validator before world/character staging. Valid bounded payloads still return BLOCKED because complete native world reconstruction is unsupported. Graph payload validation rejects incomplete/mismatched/duplicate/unresolved/allocator-conflicting state without mutation. Release build succeeded; focused native CTest 5/5 passed. Python suites passed: evaluator 24/24, MCP bridge 31 pass/1 Windows symlink privilege skip, execution lifecycle 21/21, game-control 88/88. Current executable SHA-256: `69c4493dd63c36f09cf7a8579141ac53ff6953abba7a74673c63227234d5425c`. Native capability 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

| Gate | Current result | Evidence / limitation |
|---|---|---|
| Production v2 graph preflight | PASS, PREFLIGHT ONLY | Real capsule preparation validates graph before world staging; valid narrow graph remains rejected before any v2 reconstruction |
| Native full capsule/world reconstruction | BLOCKED | No Player/Stat/equipment/hotbar graph, complete multi-map ownership transaction, all canonical state, or full RNG restore |

## Superseding bounded graph status: 2026-11-09

The production-linked `AutomatiaRuntimeGraph` test now round-trips actual registered Entity/Item objects in a deliberately isolated, bounded graph, including exact IDs, selected state, age, parent-child and inventory references, allocator cursors and matching production canonical ENTITIES/INVENTORY/PLAYABLE_Z hashes for the fixture. It does not cover the complete game runtime or restore a Bug Capsule. Focused Release CTest after the graph test: `automatia_entity_deletion_lifecycle` 1/1 passed; the related native group had previously passed 4/4. Python: evaluator 24/24; MCP bridge 31 passed/1 Windows symlink privilege skip; execution lifecycle 21/21; game-control 88/88. Latest build/hash results are in the detailed reconstruction report. Hash changes require a new reference pair, not historical repinning.

| Gate | Current result | Evidence / limitation |
|---|---|---|
| Bounded production Entity/Item graph capture | PASS, BOUNDED | Traverses registered production entities and one real inventory; selected fields, IDs, map/floor, relationships and allocators; not all owner lists/player state |
| Isolated production graph reconstruction | PASS, BOUNDED | Exact IDs/state/age/relations reconstructed in empty test context; rollback validated; not integrated into complete capsule restoration |
| Fixture age and hash round trip | PASS, FIXTURE ONLY | Production age 579->580 and ENTITIES/INVENTORY/PLAYABLE_Z category hashes match for this fixture only |
| Native v2 full-capsule restoration | BLOCKED / INCOMPLETE | `runtime_restore_supported:false`; full world/player/inventory/RNG/Playable-Z contract unsupported; capability remains 0 |
| MCP flag-only capability | REJECTED | Production fake-process regression patches capability to 1 but capture-only evidence remains false; start is BLOCKED before process creation |
| Entity age restoration | PASS, BOUNDED HELPER ONLY | Confirmed source 580 vs replay 2 mechanism now covered by fixture restore, not integrated into live capsule restore |
| Z offset / RNG tick583 attribution | UNRESOLVED | No stage-bracketing evidence or identified RNG consumer |
| Phase 3E | **FAIL** | Full native restore and live deterministic equivalence not established |
| Phase 3F / S6 | NOT TESTED | No claim made |

## Superseding full-state checkpoint gate: 2026-11-08

Latest offline verification: game-control 87/87; Phase 3E evaluator 24/24; MCP bridge 31 passed/1 skipped (Windows symlink privilege); MCP execution lifecycle 21/21; prior focused native Release CTests 4/4. Initial game-control failures were caused by legacy synthetic fixtures crossing the new production gate; fixed by explicit v2-shaped test fixtures and test-local capability simulation, not by weakening production checks. Tests also verify malformed v2 static rejection and no process creation for a v2 capsule when native capability is absent. `git diff --check` passed.

Capsule metadata now reports `static_replay_candidate` separately; `replay_ready` is false unless native full-state restore supports the checkpoint schema. Thus a structurally complete legacy capsule cannot be mislabeled as deterministic replay-ready.

| Gate | Result | Evidence |
|---|---|---|
| Legacy checkpoint v1 normal replay | BLOCKED before spawn | Production bridge requires deterministic checkpoint v2 and native restore support; v1 remains diagnostic-restore-only |
| Proposed v2 schema | DEFINED, NOT IMPLEMENTED | `docs/AUTOMATIA_BUG_CAPSULES.md`; exact runtime UID preservation selected, full graph/allocator/inventory restore pending |
| Native full-state capability | UNSUPPORTED | Bridge capability version is 0; even schema-v2-shaped input fails before process creation |
| Focused gate tests | PASS | Production prelaunch identity/no-spawn tests pass; v2-shaped unsupported-capability test passes; full fake-process orchestration tests opt into capability only locally |
| Entity age restoration | FAIL / unresolved implementation | Cause confirmed at tick579; v1 does not carry the runtime entity ages or graph |
| Full-state round-trip | NOT TESTED / NOT IMPLEMENTED | No production graph serializer/restorer; no assertion of restoration readiness |
| Phase 3E overall | **FAIL / STATE_DIVERGENCE** | Historical immutable result retained; Phase 3F/S6 NOT TESTED |

## Superseding restore identity investigation: 2026-11-08

| Gate | Result | Evidence |
|---|---|---|
| First comparable state | FAIL | Tick579 `post_simulation`, same map/build and complete diagnostics; canonical state differs |
| Entity-age restoration | FAIL / confirmed cause | Source 580 vs candidate 2 at tick579; capsule omits runtime entity graph/ages; constructors start at 0 and simulation increments |
| Cross-world entity mapping | BLOCKED | All 43 `persistent_id` values are zero; runtime UID, parent and list order are not a validated stable key; no complete mapping contract |
| Inventory identity | BLOCKED for equivalence | Save/load regenerates runtime `Item::uid` while canonical hash retains it; equipment/hotbar use list-index rebinding; no stable instance translation contract |
| Z offset attribution | INCOMPLETE | Five entities are +2.25 Z; available samples do not isolate deserialize/load/register/activate/bind/first-update stages |
| RNG | PARTIAL | Equal at tick579; first later divergence tick583, local `bytes_read` 48 source vs 52 replay; consuming callsite unknown |
| Focused offline tests | PASS | Native Release CTest 4/4; evaluator 24/24; game-control 84/84; no full engine identity-map acceptance test |
| Next supervised session readiness | **BLOCKED** | Do not launch until identity/full-state restoration is safely specified and tested, or a valid independent reference strategy is established |
| Phase 3E overall | **FAIL / STATE_DIVERGENCE** | Existing authoritative result unchanged; Phase 3F/S6 NOT TESTED |


## Tick-579 forensic update: 2026-11-08

| Gate | Result | Evidence |
|---|---|---|
| Source/replay identity and phase | PASS | Same frozen executable SHA `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`, tick579 `post_simulation`, same recording-room map identity; complete v1 diagnostics on both sides |
| Canonical equivalence | FAIL | ENTITIES/INVENTORY/PLAYABLE_Z hashes differ; actual field changes include entity runtime IDs/parent links and 43 ages (580 vs 2), five map entity Z values +2.25, and inventory UIDs; RNG matches at first point |
| Diagnostic completeness | PASS | Source/replay both 43 entities, 13 inventory entries, 43 Playable-Z entities, 44 features and 5 RNG streams, with complete=true and no omissions |
| Causal attribution | PARTIAL | Entity-age loss confirmed by constructor/increment source and evidence values; +2.25 Z and runtime UID/parent differences remain unattributed |
| Conditional diagnostic launch | NOT PERFORMED | No launch occurred. Any next launch requires current desktop-supervision confirmation and a fresh preflight; no replay or input debugging is authorized by this investigation |
| Phase 3E overall | **FAIL** | Preserve authoritative STATE_DIVERGENCE verdict. Phase 3F and S6 NOT TESTED |


## Superseding live normal replay acceptance: 2026-11-08

| Gate | Result | Evidence |
|---|---|---|
| Frozen executable/configuration | PASS | SHA-256 `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`; Steamworks/15-player ON, EOS/PlayFab OFF |
| Native restore and readiness | PASS | Runner restore PASS; recording room active; genuine UI_READY, fresh positive focus, living local player |
| Exact action dispatch/consumption | PASS | W-down seq1 dispatch+consume tick829; W-up seq2 dispatch+consume tick831; MCP terminal COMPLETE 2/2 |
| Input cleanup | PASS | Zero held keys/buttons and zero pending releases |
| Reference coverage | PASS | 525/525 required `post_simulation` points, ticks579–1103, evaluated |
| State equivalence | **FAIL** | 525/525 root hashes diverged from tick579; ENTITIES/INVENTORY/PLAYABLE_Z 525/525, RNG 331/525; other listed categories matched |
| Authoritative evaluation | **FAIL / STATE_DIVERGENCE** | Result artifact `root0/mcp-game/7cf6c209-d7e1-4376-9477-9482f56899a7/phase3e_acceptance.json`, SHA-256 `c8d099b002bdbf9f734a06ecb50b960ad3a8118d87db668f354c04cbd117dcdd` |
| Cleanup / permissions | PASS | Owned process stopped and independently absent; configs restored/matching; game control and test execution disabled/unauthorized; no session/job |
| Phase 3E overall | **FAIL** | State divergence is an established contradiction; no override by successful restore or playback |
| Phase 3F / S6 | NOT TESTED | Outside verified scope |

Session `7cf6c209-d7e1-4376-9477-9482f56899a7`; manifest SHA-256 `1e073165c417b02484a4b1b44cbd1de52674c38f81472422af6378c041cc2ae6`. Native stdout protocol errors were empty. The one-launch authorization is exhausted; no further launch is authorized. The prior readiness checkpoint is superseded by this live result.

## New source-reference preflight, 2026-11-08

| Gate | Result | Evidence |
|---|---|---|
| Frozen executable identity | PASS | `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`; Steamworks/15-player ON, EOS/PlayFab OFF |
| Reference/capsule/fixture relationship | PASS | Manifest `838d67867acf82b272e6fe5faa186eefac15d20968171b392aa83bb88170ec5f`; it pins the above executable, timeline `fbdd87695a787397ec9158122647d10a9784656ff10bd2c57b769a32d768aaf1`, fixture `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`, and six capsule components |
| Independent source timeline | PASS | 525/525 mandatory `post_simulation` points, ticks 579–1103; source checkpoint 578 `checkpoint_boundary`; schema-v1 projections complete |
| Event source contract | PASS | W down seq1 tick829/frame838 and W up seq2 tick831/frame839, consumed in source; frames are not simulation ticks; exact dispatch and consumption ordering is enforced |
| Production prelaunch identity gate | PASS offline | Actual new manifest validated; matching fixture enters mocked spawn, mismatched/missing/conflicting identity, incomplete provenance/projections and invalid event timing reject before spawn |
| Full normal replay acceptance | NOT TESTED | No replay launch in this verification; fresh one-launch supervised authorization required |
| Phase 3E overall | FAIL | Requires actual integrated replay evaluator PASS; prior historical FAIL remains immutable |
| Phase 3F / S6 | NOT TESTED | Outside scope |

Offline suite totals: evaluator 24/24; game-control 84/84; MCP bridge 31 pass / 1 Windows symlink privilege skip; execution lifecycle 21/21; native Release evidence CTest 1/1. MCP permissions remain disabled/unauthorized and no process/session/job exists.

# Automatia JCode Acceptance Matrix

## Source-only recording result, 2026-11-08

| Gate | Verified result |
|---|---|
| Authorized scope | Exactly one source-only launch; no capsule replay, no retry, no extra launch. Initial MCP transport timeout was followed by status confirmation for the same request. |
| Session and capsule | Session `1bfd352c-0ba8-42f5-9f93-825be97bb597`; capsule `bug-capsules/phase3e_source_20261108_1725_a91c/manifest.json`; static preflight and `replay_ready=true`. This is not native restore or replay acceptance. |
| Frozen executable | SHA-256 `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`, rechecked after session; Steamworks/15-player ON, EOS/PlayFab OFF. |
| Fixture | `automatia_recording_room_v1.lmp`, SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. |
| Capsule component hashes | Manifest `b088899e7372a6ee5371cdf402ea82b826ad222298c344954dc9584cfb5ee565`; checkpoint `d4054d4922b4c214c3c7c4eda9b1b34f854496f35b55ffd0220002d8d5d4e7c3`; character `d45a1cc344b614e20f9535542786c05b8fa7bb967f7064a5213f6e45c00d1fa3`; replay `0379c3d98477e9f14baba8a34a42febf1de0f3f79ebdf53d33f12079fd33d2ed`; diagnostics `8629bc6932fb5727ed01cdbb9501e64ffa59dedee930ecad545174fd6433860b`; mcp_actions `c3318e6209af835d122023060d99716088003a073db813a21a680c70f2a9f083`. |
| Event evidence | Checkpoint 578; W-down seq1 tick829/frame838, consumed; W-up seq2 tick831/frame839, consumed. Capture boundary 1103. Source frame indices are not logical ticks. |
| Independent state reference | 525/525 required `post_simulation` points at ticks 579–1103, complete projections for ENTITIES/INVENTORY/PLAYABLE_Z/RNG. Timeline SHA-256 `fbdd87695a787397ec9158122647d10a9784656ff10bd2c57b769a32d768aaf1`; reference manifest SHA-256 `838d67867acf82b272e6fe5faa186eefac15d20968171b392aa83bb88170ec5f`. Tick578 `checkpoint_boundary` is not substituted for tick579 `post_simulation`. |
| Cleanup | Zero held input; owned stop returned STOPPED/process_alive=false, exit code 1 on forced stop; independent tasklist found no Barony process. MCP configs match, and reloaded status has all game-control/test-execution permissions disabled/unauthorized with no session/job. |
| Final classification | Source artifact and reference captured; replay is NOT performed or authorized. `replay_ready=true` is static capsule preflight only. Confirm production gate/evaluator support for this new reference before later replay. Phase 3E remains FAIL; Phase 3F/S6 NOT TESTED. |

## Superseding canonical diagnostics checkpoint, 2026-11-08

| Gate | Current verified result |
|---|---|
| Canonical contract | Existing hash version 1 and category inputs unchanged. A separate diagnostic projection schema v1 is emitted with persisted snapshots. |
| ENTITIES projection | Deterministically ordered entity identity (persistent or runtime), kind/sprite, floor/layer, ticks, transform/velocity, parent identities/IDs, skills, floating skills, flags, and captured-text digest/truncation metadata. Runtime IDs remain included because existing hashing/order/parent rules use them. |
| INVENTORY projection | Inventory and equipment entries include container provenance plus stable/runtime IDs, type, status, beatitude, count, appearance, UID, coordinates, and identified state. Hash continues to flatten the containers as before. |
| PLAYABLE_Z projection | Player floor/layer, sorted feature strings, and entity identity/floor/layer associations. |
| RNG projection | Stream identity, seeded/size/index/bytes-read metadata and exact seed/buffer bytes. No attempt is made to normalize RNG differences away. |
| Bounds/provenance | 128 entities, 128 items, 32 RNG streams, 512 features, 128-byte identity strings. Schema, tick, phase, total/captured/omitted counts, and `complete`/`truncated` flags are explicit. Any cap or truncated canonical text makes projection incomplete. |
| Phase equivalence | `checkpoint_boundary` and `checkpoint_restore` are distinct. First intended comparison after restore is same-tick `post_simulation` after first `gameLogic()` update and entity activation. Exact phase/tick remains required; this is necessary, not proof of equal state. |
| Regression | Release evidence CTest 1/1; evaluator 24/24; production game-control 78/78. Controlled phase test covers production evidence serialization, not full engine map activation. |
| Binary and safety | Release SHA-256 `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`; Steamworks/15-player ON, EOS/PlayFab OFF. Old reference pin differs and is blocked by identity gate. MCP disabled, configs byte-identical, no game process, no launch. |
| Readiness | **READY TO REQUEST ONE SUPERVISED SOURCE-ONLY RECORDING**, with a frozen binary and complete phase-aware evidence. This is not replay readiness and does not authorize a launch. A later replay needs separate authorization. Historical Phase 3E FAIL; Phase 3F/S6 NOT TESTED. |

## Superseding phase-alignment and compatibility audit, 2026-11-08

| Gate | Current verified result |
|---|---|
| Sample semantics | Source `checkpoint_boundary` is taken while arming in a live, already-populated world before the next `gameLogic()`. Restore capture occurs after capsule/player-map validation and binding but before first `gameLogic()`; it now uses distinct `checkpoint_restore`. `post_simulation` is captured at end of `gameLogic()` before the external tick increment. No tick shifting. |
| Entity discrepancy | At tick 1124, source boundary has 43 entities; replay restore-stage sample has one registered player entity; candidate's subsequent same-tick `post_simulation` has 43. The restore-time count mismatch reflects different lifecycle stages. Equal post-simulation counts do not establish state equality. Runtime IDs also differ and causal significance is unresolved. |
| State comparison | Historical replay diverged at all 515 required tick/phase points. ENTITIES, INVENTORY, PLAYABLE_Z diverged 515/515; RNG 289/515; MAP, PLAYER, WORLD, GAMEPLAY_TIMERS matched 515/515. Persisted projections omit full canonical entity/item fields and full RNG state; field-level attribution remains unavailable. No filter/canonicalization changes were made. |
| Reference identity | Historical source reference pins executable `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`. Current rebuilt Release candidate is `ac9ed1a4fcb9ecf0cd6b0910099333167feabd14971412cb62b9735cf5bafc8c`. No evidence-backed cross-build contract exists; production prelaunch identity gate blocks this pairing. Historical pin and source evidence remain unchanged. |
| Regression coverage | Release build targets `barony` and `automatia_evidence_tests` succeeded; focused CTest 1/1; evaluator 24/24; focused identity gate 6/6; MCP bridge 31 PASS/1 Windows symlink-privilege SKIP; execution lifecycle 21/21; preceding full game-control suite 78/78. |
| Safety/readiness | No launch. Steamworks/15-player ON, EOS/PlayFab OFF. MCP configs aligned; game control and test execution disabled/unauthorized; no session/job or Barony process. **BLOCKED** pending canonical field capture/attribution and a new independent source reference under a frozen corrected executable. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. |

## Superseding offline identity and divergence review, 2026-11-08

| Gate | Current verified result |
|---|---|
| Historical run | Session `c3dc9407-c1c0-4a66-b9f2-fa3cc42e9990` remains immutable: native restore PASS, MCP playback COMPLETE 2/2, reference comparison 515/515 DIVERGED, evaluator FAIL. Result SHA-256 `c374ace863f36743a06598f1e4abda9c500b4fae7740a87b58127b81fd8c4cd4`; manifest SHA-256 `c122e339190b9bc43013dbe9dbc7bf5fa70ab51458f1ccce21f551304e96e203`. |
| Pre-launch identity | Corrected in production `GameSessions.start()`: pinned capsule/reference provenance and candidate executable hash are checked before session/process creation; executable is re-hashed immediately before spawn. Mismatch or absent/conflicting identity blocks. The previously authorized `ae64…` run happened before this gate existed. |
| Current binary/reference | Current executable SHA-256 `ba5803d32b857bd8e3fd01d46031c7504ec5bacfc6833c3c450f91e483685f2f`; authentic coverage manifest pins `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`. Mismatch is an intentional pre-launch BLOCKED result. No pin or binary was changed. |
| Gate regressions | 6 focused production-start tests PASS: matching identity; mismatch; missing coverage/reference identity; missing executable provenance; conflicting executable provenance; replacement after initial hash. No test starts Barony; fake process creation is asserted absent on rejection. |
| Earliest state divergence | 515/515 tick/phase pairs and hash schema v1 match; 515/515 root hashes differ. At tick1124 checkpoint boundary, source projection has 43 entities, candidate has 1 player entity. Candidate post-simulation at tick1124 has 43, but runtime UID ordering is offset (`runtime:2` vs source `runtime:1`). This verifies a restore/capture lifecycle-stage difference at the first point. |
| Category comparison | 515/515 differences in ENTITIES, INVENTORY, PLAYABLE_Z; 289/515 RNG differences. MAP, PLAYER, WORLD, GAMEPLAY_TIMERS match 515/515. Simplified persisted projections omit exact inventory/item and full entity hash inputs; root cause of all subsequent divergence is unresolved. Hash schema is not mismatched. |
| Telemetry discrepancy | Not cross-session or stale: preserved terminal sample session ID matches outer session; PID 19928, fresh UI_READY sample tick5580. `native_restore_status`, `action_stream_present`, `capsule_identity` are diagnostic-mode fields; `playback_queue_activated=false` means not pending/active after terminal. Normal mode explicitly reports `NORMAL_REPLAY_MODE`. |
| Preserved inputs | Source timeline SHA-256 `8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8` (515 points); room fixture `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`; six capsule components unchanged. |
| Offline tests | Evaluator 23/23 PASS; focused identity gate 6/6 PASS; full game-control 78/78 PASS; MCP bridge 31 PASS / 1 Windows symlink-privilege SKIP; execution lifecycle 21/21 PASS; Python compilation and `git diff --check` PASS. No native runtime edits or live process were made in this investigation. |
| Readiness | **BLOCKED.** Need field-level attribution of inventory/entity state and resolution of checkpoint-boundary hydration/UID ordering, plus a legitimate independently sourced reference for the intended executable. No launch authorization exists or is requested. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. |

## Authorized normal replay result, 2026-11-08

| Gate | Observed result |
|---|---|
| Launch | Exactly one authorized launch, session `c3dc9407-c1c0-4a66-b9f2-fa3cc42e9990`, PID 19928, approved executable SHA-256 `ae64d0926fae78669c5f8636070a0ac8e51f1b65c1f4c901cfd76f3c979bb872`; Steamworks/15-player ON, EOS/PlayFab OFF. |
| Native restore/readiness | Native `bug_capsule_restore` PASS through tick 1637; recording room active; UI_READY, fresh positive focus, living local player observed. |
| Recorded input | W-down seq1 dispatched/consumed at logical tick1396; W-up seq2 dispatched/consumed at tick1397. |
| Playback and release | MCP terminal COMPLETE at tick1397, 2 expected/2 dispatched/2 consumed, held key/button counts 0, pending release 0. Release command accepted with 0 released inputs. |
| Reference comparison | 515/515 required points compared; 515 diverged. Earliest tick1124 `checkpoint_boundary`; latest tick1637 `post_simulation`. |
| Evaluator | **FAIL**: `EXECUTABLE_IDENTITY_MISMATCH`, `STATE_DIVERGENCE`. Pinned coverage manifest expects executable `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`, not the authorized candidate. The offline preflight missed this hash-to-pin comparison; require it as a prelaunch blocker next time. Do not alter pinned reference metadata to obtain PASS. |
| Result artifact | `root0/mcp-game/c3dc9407-c1c0-4a66-b9f2-fa3cc42e9990/phase3e_acceptance.json`, SHA-256 `c374ace863f36743a06598f1e4abda9c500b4fae7740a87b58127b81fd8c4cd4`. Manifest SHA-256 `c122e339190b9bc43013dbe9dbc7bf5fa70ab51458f1ccce21f551304e96e203`. |
| Cleanup | Owned process stopped and independently absent; MCP status after reload: no session/job, game-control and test-execution disabled/unauthorized. Configs byte-identical. Stop exit code 1, process_alive=false. |
| Overall | **Phase 3E FAIL.** This single-launch authorization is exhausted. Phase 3F and S6 NOT TESTED. |

## Fresh normal replay preflight, 2026-11-08

| Gate | Result |
|---|---|
| Executable | PASS: SHA-256 `ae64d0926fae78669c5f8636070a0ac8e51f1b65c1f4c901cfd76f3c979bb872`; Steamworks/15-player ON, EOS/PlayFab OFF. The test-target-only build left this hash unchanged. |
| Capsule | PASS: exact artifact inspected read-only; complete required components, valid checkpoint/action stream, `static_restore_preflight=true`, `replay_ready=true`. Six file hashes match the preserved recording observation. |
| Room/reference | PASS: fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`; independent reference timeline SHA-256 `8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8`; authentic coverage test confirms all 515 required tick/phase points. |
| Active bridge | PASS: reloaded from current workspace source and read-only status succeeded. Source contains latest evidence resolver and finalizer. Game control false/unauthorized; no session. Test execution false/unauthorized; zero active jobs. |
| Event contract | PASS: capsule still checkpoint1124; W-down seq1 tick1396/source frame1580; W-up seq2 tick1397/source frame1582; failure1637. Current production terminal uses bounded SDL drain boundary and does not shift missed events. |
| Timeouts | PASS: schema supports startup and active-session timeout fields. Specify 180 and 600 only; omit legacy alias and null optional parameters. |
| Release CTest | PASS: built the 26 missing test targets only; full command yielded 34 PASS, 1 DISABLED, 0 FAIL. The disabled test is the only one configured to launch Barony. |
| OS/config | PASS: MCP configs compare identical; no active session/job; OS process query found no `barony.exe`; licensed data directory exists. No permissions enabled and no game launched. |
| Readiness/result | **READY to request fresh explicit authorization only.** No authorization currently exists. Historical normal playback remains FAILED; historical authoritative result INCOMPLETE; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. |

## Replay-finalization defect follow-up, 2026-11-08 (offline)

| Gate | Result |
|---|---|
| Native evidence routing | Corrected to resolve only the unique `run-*` directory inside the current owned session root. Containment, metadata/result run identity, and queued action-stream ownership are validated. Missing/corrupt/foreign evidence cannot PASS. |
| Playback terminal timing | Terminal decision now waits for one bounded SDL poll-drain boundary after dispatch, before simulation updates. Expected acknowledgment counts and zero held/pending releases are required; no rescheduling or late reversal. |
| Native stdout protocol | Terminal record is emitted as a JSON object. Bounded parser retains malformed-line evidence and continues parsing independent valid records while marking evidence incomplete. |
| Verdict precedence | Known playback `FAILED`/`CANCELLED` produces `FAIL / PLAYBACK_FAILED` even if native evidence is missing; missing-evidence reasons are retained. The previous session result is not rewritten. |
| Offline tests | Evaluator 20/20; game-control 72/72; MCP bridge 32 PASS/1 SKIP; execution lifecycle 21/21; Release CTest `automatia_ui` 1/1; Release build and diff check PASS. |
| Build/config | SHA-256 `ae64d0926fae78669c5f8636070a0ac8e51f1b65c1f4c901cfd76f3c979bb872`; Steamworks/15-player ON; EOS/PlayFab OFF. |
| Scope and remaining proof | No game launched. Production code is covered by offline boundary/orchestration tests, but no new candidate native output sink, playback, or 515-point live comparison has been observed. Full CTest remains 8 PASS, 26 Not Run, 1 disabled (exit 8). |
| Overall classification | Historical normal playback FAILED; its immutable authoritative result INCOMPLETE. Native diagnostic restoration LIVE PASS; Phase 3E FAIL; Phase 3F/S6 NOT TESTED. No fresh launch authorization. |

## Live normal replay result, 2026-11-08

| Gate | Observed result |
|---|---|
| Launch identity | Exactly one authorized launch, session `774f41b0-184d-45ca-a78b-6f9c8017a6d5`, PID 20680; executable SHA-256 `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`; compatibility flags verified before launch. |
| Native restore/readiness | Native runner `bug_capsule_restore` PASS, checkpoint tick1124 to tail1637. Recording room activated; UI_READY, fresh positive focus, and living local player observed. |
| Action stream | Sequence 1 W-down dispatched/consumed tick1396; sequence 2 W-up dispatched/consumed tick1397. These match logical ticks; source frames 1580/1582 remain distinct metadata. |
| MCP terminal/input | Playback terminal **FAILED** at tick1397 (2 expected, 2 dispatched, 1 consumed at terminal, pending_release=1). Later telemetry showed 2 consumed and zero held inputs, but does not reverse terminal failure or missing-at-terminal evidence. |
| Reference comparison | Authentic reference exists and is 515/515, but evaluator did not compare candidate phases because it looked at evidence-root paths while native timeline/result are nested under `evidence/run-1794105821-1/`. Candidate timeline has 540 rows. No deterministic comparison claim. |
| Authoritative verdict | **INCOMPLETE**, reason `EVIDENCE_INCOMPLETE`; native stdout independently contains malformed protocol at line 659. Result `root0/mcp-game/774f41b0-184d-45ca-a78b-6f9c8017a6d5/phase3e_acceptance.json`, SHA-256 `71f09c57791c0d0bd40f9958b3ab077689f97682673ede34de3674de73436432`. This is the sole persisted verdict for the attempt. |
| Cleanup | Owned process stopped, exit 1/process_alive=false; independent Windows query found no Barony process. No active session/job. MCP configs restored identical and disabled; active status confirms all permissions disabled/unauthorized. |
| Overall | Phase 3E **FAIL**; Phase 3F/S6 **NOT TESTED**. No further launch authorized. Full CTest: 8 PASS, 26 Not Run, 1 disabled, exit 8. |

Production integration follow-up: finalizer must resolve/validate the actual unique native `run-*` output directory before evaluation, and protocol parsing must retain the malformed line as an explicit evidence failure. Add an orchestration test where native output is nested exactly as production emits it. Do not edit or replace the existing verdict.

## Production workflow integration, 2026-11-08

| Gate | Integrated workflow and offline result |
|---|---|
| Authoritative decision | Normal replay MCP session cleanup invokes `tools/automatia_phase3e_acceptance.py` once through a locked finalizer. Diagnostic restore excluded. MCP response returns the persisted decision and result identity. |
| Evidence manifest | Unique per-session `phase3e_session_manifest.json`; explicit source/provenance and hashes for executable, six capsule components, room fixture, independent 515-point reference and coverage, native result/timeline/stdout, bridge terminal, and lifecycle evidence. Missing values are never success defaults. |
| Finalization order | Playback terminal and timeline captured; input release state recorded; process cleanup and reader drain verified; bridge terminal receipt persisted; evaluator runs; manifest/result exclusively published. Receipt/evaluator/persistence failure is non-PASS. |
| Durable verdict | Fsynced temp plus exclusive hardlink publication prevents partial or overwriting result. Returned MCP status, reason codes, evidence ID/location, and SHA-256 correspond to the stored result. Existing path collision remains preserved and non-PASS. |
| Tests | Evaluator 20/20; real MCP orchestration with controlled process/game boundary: game-control 72/72 including one positive handoff and 21 negative subcases; MCP 32 PASS/1 SKIP; execution lifecycle 21/21. |
| Native suite | `ctest --test-dir build-codex-master-steam-p3b -C Release --output-on-failure`: exit 8, 8 PASS, 26 Not Run (registered executable absent), 1 disabled. The six available focused Automatia native tests passed. |
| Remaining live evidence | No new game launch. Candidate native process output and deterministic replay have not been exercised by this integration test. Normal replay READY only for one freshly authorized supervised attempt; it is not accepted. Diagnostic restore LIVE PASS; Phase3E FAIL; Phase3F/S6 NOT TESTED. |

Recorded candidate executable SHA-256 `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161` pending fresh pre-run hash verification; Steamworks/15-player ON, EOS/PlayFab OFF. Reference SHA-256 `8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8` (515/515); fixture `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. MCP permissions remain disabled by default. No authorization is reused.

## Authoritative Phase 3E acceptance gate, 2026-11-07

| Gate | Required evidence and current result |
|---|---|
| One decision | `tools/automatia_phase3e_acceptance.py` is the final evaluator. `PASS` only with every required condition positively proven; explicit contradiction is `FAIL`; missing/invalid evidence is `INCOMPLETE`. |
| Native and readiness | Native restore and logical replay result/timeline, native stdout and bridge receipt must agree on restore, genuine `UI_READY`, fresh positive focus, and a successful playback terminal. A diagnostic restore is not replay. |
| Reference coverage | Pinned authentic source timeline, SHA-256 `8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8`, matched to capsule source run/session/build and action-stream hash. Manifest requires 515 phase points; missing, duplicate, unexpected, malformed, or unequal state samples block PASS. |
| Events | Ordered unique sequences must each queue, dispatch exactly once, and have one matching SDL consumption. Dispatch uses recorded simulation ticks; source frame indices 1580/1582 are separate metadata, not ticks. Consumption uses pinned contract and actual delta telemetry. No extra replay-origin input, missed/rescheduled event, or terminal queue residue. |
| Playback/input terminal | MCP playback terminal must be exactly one `COMPLETE`, with matching expected/dispatched/consumed counts. Native terminal and bridge receipt require zero held keys/buttons, zero pending consumption/releases, accepted release cleanup, and successful owned-session/process cleanup. |
| Tests | Synthetic end-to-end positive plus negative evaluator tests 20/20; authentic capsule/reference coverage validated 515/515. Native Release CTests replay/evidence/UI 3/3. MCP Python 32 PASS/1 SKIP, execution 21/21, game-control 69/69. |
| Current verdict | No candidate normal replay evidence yet. Native diagnostic restore **LIVE PASS**; normal deterministic replay **NOT YET ACCEPTED**; Phase3E **FAIL**; Phase3F/S6 **NOT TESTED**, including S6 focus-loss input rejection. No launch authorized or requested. |

The authentic reference source is preserved at `automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/evidence/run-1793922719-1/timeline.jsonl`. Current Release hash rechecked 2026-11-08: `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`; Steamworks and 15-player support ON; EOS/PlayFab OFF. Both MCP permission sets are disabled/unauthorized, and no Barony process/session/job remains. The MCP result includes artifact-scoped manifest/result IDs and the persisted verdict SHA-256.

## Normal deterministic replay readiness audit, 2026-11-07 (offline, blocked)

| Gate | Offline finding |
|---|---|
| Native diagnostic restore | Prior live diagnostic: RESTORED, UI_READY, living local player. Does not establish replay. |
| Capsule schedule | Preserved bytes unchanged: checkpoint1124; W-down sequence1 tick1396/frame1580; W-up sequence2 tick1397/frame1582; failure/capture tick1637. Original events not edited. |
| Correct executable/config | SHA-256 `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`; Steamworks/15-player ON, EOS/PlayFab OFF. Six capsule component hashes and fixture SHA-256 unchanged. |
| Activation gates | Native restore validation runs before normal replay activation. MCP action stream waits for UI_READY and fresh positive focus before starting. |
| Tick scheduling | Production scheduler uses simulation ticks, emits at exact due tick, cancels on a missed tick instead of shifting/bunching; offline replay tests pass. |
| Dispatch and consumption | Per-event dispatch and SDL-consumption records correlate sequence/key/expected tick and timing alignment. These must be verified live for both expected events. |
| Interruption cleanup | Cancellation attempts key/button releases and retains cleanup-pending state on failure. Not an unconditional guarantee if SDL release fails or process exits; acceptance must require clean held-input state. |
| State comparison | **BLOCKED:** comparator ignores unmatched `(tick, phase)` samples; test demonstrates phase-missing evidence can still leave PASS. Capsule bridge launch supplies no reference timeline. Missing state evidence is not fail-closed. |
| Overall completion | **BLOCKED:** logical replay tail completion can produce native PASS even if action-stream replay was canceled/incomplete. No inspected end-to-end validator requires exact dispatch+consumption of both events and clean release. |
| Offline tests | `automatia_replay`, `automatia_evidence`, `automatia_ui`: 3/3 PASS in Release. These validate source behavior and expose the acceptance gaps, not gameplay. |
| Authorization | No launch authorized/requested. MCP game-control and execution disabled/unauthorized; no process/session/job. |
| Verdict | Normal replay **NOT READY**. Phase3E **FAIL**; Phase3F/S6 **NOT TESTED**. |

Required before a future replay authorization: provide and enforce reference phase samples; require exact tick/sequence dispatch and consumption for both events; require playback complete and no held/pending cleanup; map missing evidence to INCOMPLETE/FAIL. Native runner PASS alone must not satisfy Phase3E.

## Supervised diagnostic restore, 2026-11-07 (not replay acceptance)

| Requirement | Observation |
|---|---|
| Authorization/build | PASS: exactly one fresh-authorized launch, session `fc83e33a-e0cd-4df3-94b3-700327c5a152`, PID15728, executable SHA-256 `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`. Steamworks and 15-player support ON, EOS/PlayFab OFF. |
| Capsule/fixture | PASS: exact preserved capsule inspected and all six component hashes rechecked unchanged. Generated room fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. |
| Native restore | PASS for diagnostic restore: `RESTORED`, detail reports checkpoint/world/player restoration validated. The expected recording room was active and `UI_READY` was reached. Local player slot0 alive, level0, HP40/MP20. The bridge does not expose a raw entity pointer/list-membership address. |
| Pending deletion state | PARTIAL: restore did not fail on the strict pending-deletion activation guard. Numerical queue depth and entity lifecycle records were not exposed in this session's bridge evidence, so queue emptiness/count is not independently claimed. |
| Playback suppression | PASS: diagnostic mode true. Action stream present but `INTENTIONALLY_INACTIVE`, playback queue false, replay-origin dispatched=0 and consumed=0. Keyboard/mouse disabled and no input tool invoked. |
| Cleanup | PASS: owned stop reported `process_alive=false`; independent tasklist empty. MCP configs restored identically and active connection reloaded. Status confirms game-control and test-execution disabled/unauthorized, with no session/job. |
| Phase 3E | **FAIL** pending separate normal deterministic replay acceptance. Diagnostic restore is not replay acceptance. |
| Phase 3F / S6 | **NOT TESTED**. |

Evidence: `root0/mcp-game/fc83e33a-e0cd-4df3-94b3-700327c5a152/evidence/run-1794080818-1/`, including `logs/automation.jsonl` and checkpoint screenshot. The stop response recorded exit code1 after supervisor stop; native restore had already reported `RESTORED`, so the exit code is not evidence of restore failure. The one-launch grant is exhausted.

## Corrected diagnostic restore preflight, 2026-11-07 (no launch authorized)

| Requirement | Observation |
|---|---|
| Executable | PASS: SHA-256 `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`. |
| Compatibility | PASS: Steamworks ON, BARONY_SUPER_MULTIPLAYER ON (15 slots/14 remote clients), EOS/PlayFab OFF. Approved licensed Steam data path exists. |
| Capsule | PASS: preserved manifest inspection reports complete required components, valid checkpoint/action stream, `static_restore_preflight=true`, `replay_ready=true`. All six component hashes and room fixture SHA-256 were recomputed and match existing records. |
| No-playback safety | Source preflight confirms diagnostic mode set before restore, action-stream queue/start rejection in diagnostic mode, replay dispatch gate, and dispatch/consumption counters. Not a live proof. |
| Permissions/process | PASS: both MCP configs match; active read-only status reports game control and test execution disabled/unauthorized, no session/jobs; Windows process query has no Barony. |
| Timeout contract | Verified schema supports `startup_timeout_seconds=180` and `active_session_timeout_seconds=600`; omit legacy `timeout_seconds` and null optional args. |
| Authorization | **NOT AUTHORIZED**. Preflight does not itself permit launch. |
| Acceptance labels | Phase 3E **FAIL**; Phase 3F/S6 **NOT TESTED**. |

## Offline player/entity restoration correction, 2026-11-07 (not live accepted)

| Requirement | Observation |
|---|---|
| Source diagnosis | `WorldState::activate()` intentionally binds active Player entity from destination registry, null if absent. Capsule placement targets the saved room, while bootstrap foreground restoration can leave that room's entity unbound before final validation. This is the strongest source-supported explanation for the old combined error; the live run did not identify the exact failing operand. |
| Correction | Capsule finalizer separately validates velocity, Player object, player-to-capsule map identity, loaded map instance, registered entity, and pointer ownership in the instance lists. It reactivates only the recorded player instance when no deletion is pending, then binds the exact list-owned registry entity. No arbitrary fallback, stale-pointer dereference, guard bypass, or global activation rule change. |
| Native coverage | PASS: `automatia_restore_lifecycle` exercises serialized velocity cases and source ordering/guards. `automatia_entity_deletion_lifecycle` uses actual Entity/list objects and the same production activation-binding helper for saved-room→foreground-null→saved-room rebind and invalid/unowned pointers. Limitation: full engine-bound `WorldState::activate()` and full capsule bootstrap are not invoked by the native harness. |
| Windows Release build | PASS; executable SHA-256 `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`. Steamworks ON, BARONY_SUPER_MULTIPLAYER ON (15-player configuration), EOS/PlayFab OFF. |
| Tests | PASS: focused CTests 2/2; `python -B tests/automatia_game_control_tests.py` 69/69; `git diff --check` clean. |
| Artifacts and session | No game launch. Original capsule, generated room, saves, licensed assets, and previous evidence were not modified. No permissions were enabled. |
| Acceptance | Native/source checks do not establish live restore. Phase 3E remains **FAIL**; Phase 3F and S6 remain **NOT TESTED**. A supervised diagnostic needs fresh explicit authorization and desktop confirmation. |

## Latest diagnostic restore verification, 2026-11-07 (not replay acceptance)

| Requirement | Observation |
|---|---|
| Authorized launch | Exactly one process, session `9f329c08-9f5d-40bc-8744-c4b9dc1845a3`, PID16156, approved Release SHA-256 `79dfdb7222304848d2d7e972f7cd4215f4e659c397d9d3c8704ecca8ce973940`. |
| Initialization deletion queue | PASS for this startup: pending and total queued were 0 at initialization, clear/reset, bootstrap entry, before detached restore, and recording-room bootstrap completion. Historical 3,554-marker backlog did not recur. One run does not prove all historical producers/origins. |
| Later deferred deletion | At shutdown-before-drain, 123 list-attached `start.lmp#world` entities were reported pending; shutdown drained 123. The operation tag remained `detached-map-restore`, phase `unclassified`; exact creation boundary is uncertain and callsite capture was zero. Existing native production-linked list/deferred-drain CTest remains passing. |
| Recording-room activation | PASS: fixture loaded, persistent world restored, player placement applied, and `map-bootstrap-complete` recorded. |
| Native capsule restore | FAIL: `capsule player velocity or restored entity is invalid`; failed before UI_READY. Valid living player is not established. |
| Diagnostic playback suppression | PASS: action stream present and `INTENTIONALLY_INACTIVE`; playback queue false; replay-origin dispatch=0 and consume=0. No new gameplay inputs. |
| Process and permissions | PASS: owned stop process_alive=false, exit code0; Windows process list empty. Configs restored byte-identically; active status shows game control and test execution disabled/unauthorized, no session/job. |
| Capsule and fixture | PASS: six original component hashes unchanged; session recording-room fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. |
| Phase 3E | **FAIL**. This diagnostic is not deterministic replay acceptance. |
| Phase 3F / S6 | **NOT TESTED**. |

Evidence: `root0/mcp-game/9f329c08-9f5d-40bc-8744-c4b9dc1845a3`, including `stdout.log`, `log.txt`, and archived native log `logfiles/log_20261106_222858.txt`.

## Offline lifecycle correction status, 2026-11-07

| Requirement | Observation |
|---|---|
| Producer evidence | Supported producer class: common initialization's model-limb data reader constructs unlinked `Entity` values in vectors; prior destructor queued them despite no owned list node. Exact fingerprint-group-to-reader mapping and ordinary-startup live result remain partly unverified. |
| Correction | Built: defer tombstone enqueue/capture only when `mynode != nullptr`. No global queue clear, no guard bypass. List-attached removals retain existing behavior. |
| Native focused regression | PASS: production `Entity` values inserted into a `std::vector` 3,554 times, destruction yields zero tombstone queue growth; existing list-owned and deferred drain regression remains passing. CTest1/1 plus direct executable. |
| Release build | PASS, hash `79dfdb7222304848d2d7e972f7cd4215f4e659c397d9d3c8704ecca8ce973940`; Steamworks and 15-player support ON, EOS/PlayFab OFF. Corrected binary not launched. |
| Python bridge regressions | PASS: game-control69/69; MCP32 passed with one Windows symlink-privilege skip; execution mock21/21. |
| Artifact integrity | PASS: all six capsule component hashes and generated room fixture rechecked unchanged. |
| Live acceptance | NOT RUN on corrected build. Earlier diagnostic failed native restore before UI_READY; replay dispatch/consume zero. Phase3E remains **FAIL**. |
| Authorization/process | No further launch authorized. MCP control/execution disabled and unauthorized; no owned process/session/job. |
| Phase3F / S6 | **NOT TESTED**. |

## Latest supervised diagnostic, 2026-11-07 (diagnostic only)

| Requirement | Observation |
|---|---|
| Authorized run | Exactly one process, session `9c4b19c5-d90a-4618-9cff-e5f4a794d79c`, approved hash `c4fcccc647a58f8432a45648d59f98167246635571172fa9ed419d1b95ff238e`. No retry or input. |
| Diagnostic mode and playback suppression | PASS: mode active before restore; action stream present/intentionally inactive; queue not activated; replay-origin dispatch=0 and consumed=0. |
| Restore result | FAIL: before UI_READY, `capsule player velocity or restored entity is invalid`; strict pending-deletion detached-map guard remained active. Diagnostic is not replay acceptance. |
| Structured log sink | PASS: stdout and archived native log both contained reports 1–12, complete record sequences/counts, every record marked complete. |
| Backlog attribution | Partial: 3,554/3,554 fingerprints captured, six groups, no capture overflow. Matching PDB maps varying frames to `initGameDatafiles()` lines120 (2,590),121 (423),123 (541); internal destruction operation and ownership not established. |
| Queue chronology | 0→1 during process init; 3,554 at clear/reset/bootstrap; zero drained at clear/reset; detached activation refused; teardown +123; shutdown drained3,677. |
| Cleanup | PASS: owned stop returned process_alive=false; tasklist found no Barony; reloaded active MCP reports all game-control/test-execution flags false and no session/job; configs byte-identical. |
| Phase 3E | **FAIL**, historical acceptance unchanged. |
| Phase 3F / S6 | **NOT TESTED**. |

## Final diagnostic preflight, 2026-11-07

| Requirement | Observation |
|---|---|
| Release identity | PASS: executable SHA-256 `c4fcccc647a58f8432a45648d59f98167246635571172fa9ed419d1b95ff238e`. PE CodeView and parsed private PDB GUID/age match exactly (`2F84AB39-D028-40E4-A842-110576453BE0`, age 2). PDB SHA-256 `3d2ee7719b7d940be6dee640ab5ba74ffdd7fa93e913747ff51ed163bc76d536`; ignored local artifact, not for distribution. |
| Compatibility | PASS: Steamworks ON, BARONY_SUPER_MULTIPLAYER ON (15 slots/14 remotes), EOS/PlayFab OFF. |
| Diagnostic no-playback | PASS by source contract: option establishes mode before capsule restore; fails closed if mode/capsule pairing invalid; completion, queue/pending activation, and replay-origin SDL dispatch gates reject playback in diagnostic mode. Zero live-session values are not asserted by this offline preflight. |
| Bounded lifecycle output | PASS by native regression/source: capture starts in Entity destruction before tombstone enqueue; callsite cap 4,096; capture/sample/group overflow explicit; 900-byte structured records below printlog's 1,023-byte format bound. Real game logfile/stdout sink remains UNVERIFIED pending an authorized run. |
| Capsule/fixture integrity | PASS: all six original component hashes match; generated recording-room fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608` unchanged. |
| MCP/process state | PASS: configs byte-identical; active status has game control and test execution disabled/unauthorized, no session/job/process; Windows tasklist empty. |
| Timeout request contract | PASS offline schema: use startup_timeout_seconds=180 and active_session_timeout_seconds=600; omit timeout_seconds legacy alias and null optional arguments. No start request was sent. |
| Diagnostic session authorization | NOT AUTHORIZED. Proposal only: exactly one supervised diagnostic restore, with fresh explicit approval and desktop confirmation. |
| Phase 3E acceptance | **FAIL** historical live result retained. |
| Phase 3F / S6 / S6 focus-loss input rejection | **NOT TESTED**. |

## Offline diagnostic report correction, 2026-11-07

| Requirement | Observation |
|---|---|
| Truncation cause | CONFIRMED: aggregate report was sent as one `printlog()` message and cut at its 1023-byte `vsnprintf` limit before callsite records. This was an output defect, not the cause of the3,554-marker backlog. |
| Production correction | PASS: all ten lifecycle report sites call `emitReport()`, which emits separate records capped at900 bytes with report/record index and total. Includes queue/boundary/sample counters, per-phase/operation values, capture caps/overflow, completeness, module/address kind, and exact fingerprints. No global logger, entity lifecycle, strict guard, or replay behavior change. |
| Safe output | PASS by implementation/test: bounded and control-character-sanitized labels; copied metadata only; no tombstone dereference. `records_complete` is per record and indexed for missing/partial-log detection. Metadata sample loss is distinct from fingerprint completeness. |
| Native regression | PASS:4,101 actual Entity destructions through production list deconstructor; production reporter invoked into a `printlog`-signature sink implementing the real1023-byte `vsnprintf` boundary/newline. Test verified4096 capture cap, five skips, exact grouped offsets, phase/operation, module/RVA label, sequence/total, output length, aggregate counters, and incomplete-capture reporting. CTest1/1 and direct test pass. |
| Release build | PASS: Windows Release `barony` and lifecycle test targets built with Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS/PlayFab OFF. Optional private symbol build enabled locally. Executable SHA-256 `c4fcccc647a58f8432a45648d59f98167246635571172fa9ed419d1b95ff238e`; local matching PDB SHA-256 `3d2ee7719b7d940be6dee640ab5ba74ffdd7fa93e913747ff51ed163bc76d536`. |
| Python regressions | PASS: game-control69/69; MCP bridge32 pass, one Windows symlink-privilege skip; mocked execution lifecycle21/21. |
| Preserved state | PASS: six capsule component hashes unchanged; generated room fixture remains `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. MCP configs match, active status has all game-control/test-execution flags false, no session/job; OS process list has no Barony. No launch, no permission enablement. |
| Remaining evidence | The3,554-marker producer source remains unknown; only a future authorized diagnostic can provide live groups. PDB permits offline symbolization if RVAs are emitted. Historical Phase3E **FAIL**; Phase3F/S6 and S6 focus-loss rejection **NOT TESTED**. Proposal only: one supervised diagnostic after fresh explicit authorization and desktop confirmation. |

## Previous supervised diagnostic restore, 2026-11-07

| Requirement | Observation |
|---|---|
| Preflight | PASS: pinned executable SHA-256 verified; Steamworks and 15-player support ON, EOS/PlayFab OFF; capsule static preflight/replay_ready true; six capsule hashes and room fixture unchanged; licensed data present; configs disabled/equal; no process/session before enable. |
| Diagnostic authorization/run | Exactly one fresh supervised launch, session `cc08930d-d26a-47e0-aa10-b415ee4a76f1`, PID23968, executable SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`. |
| Playback suppression | PASS: diagnostic mode active; action stream intentionally inactive; playback queue false; replay-origin dispatch=0 and consume=0; no new gameplay inputs. |
| Native restoration | FAIL: runner `ERROR/RESTORE`, before UI_READY, `capsule player velocity or restored entity is invalid`; process exit0 after orderly shutdown. Not Phase3E acceptance. |
| Live queue evidence | 0→1 at process initialization; 3,554 pending at first world-state clear; zero drains through reset/bootstrap; bootstrap added zero; detached-map guard rejected saved room; restore teardown added123 map-entity markers; shutdown drained3677. Baseline phase unclassified, owner=other, map=unknown. |
| Callsite fingerprints | NOT CAPTURED IN AVAILABLE LOG: aggregate report is truncated by `printlog()`'s 1023-byte buffer before callsite summary. No module-relative addresses or capture completeness can be claimed. This explains missing attribution, not marker origin. |
| Cleanup | PASS: owned stop; no Barony process per Windows tasklist; configs equal/restored; active MCP reloaded; game-control and test-execution disabled/unauthorized; no session/job. |
| Phase status | Phase3E **FAIL**; Phase3F/S6 and S6 focus-loss rejection **NOT TESTED**. Authorization consumed. |

## Live diagnostic restore result, 2026-11-07

| Requirement | Observation |
|---|---|
| Authorized diagnostic startup | Exactly one process launched under fresh authorization, session `ab97e546-ffe1-4ae0-845c-961aa0c7f68b`, PID25664, executable SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`. |
| Diagnostic playback suppression | PASS: diagnostic mode true; exact capsule identity present; action stream `INTENTIONALLY_INACTIVE`; playback queue false; replay-origin dispatch=0, consumption=0. No inputs sent. |
| Native restore | FAIL before UI_READY: `capsule player velocity or restored entity is invalid`; orderly process exit code0. Not replay acceptance. |
| Lifecycle attribution | INCOMPLETE: returned session state did not include fingerprints/queue chronology. Bounded global artifact discovery did not enumerate this session. First producer, cohort ownership and drain boundaries remain unresolved. |
| Cleanup/permissions | PASS: owned stop confirmed process absent; Windows tasklist empty; configs byte-identical after removing only temporary game-control flags; active connection reloaded; game-control/test-execution enabled and authorized flags all false; no active session/job. |
| Phase acceptance | Phase3E **FAIL**; Phase3F/S6 and S6 focus-loss rejection **NOT TESTED**. No new launch authorized. |

## Phase 3E diagnostic startup readiness, offline 2026-11-07

| Requirement | Observation |
|---|---|
| MCP configurations and permissions | PASS: `.mcp.json` and `.jcode/mcp.json` byte-identical; after active reload game control and test execution disabled/unauthorized; no session, job, or OS `barony.exe`. |
| Timeout contract | PASS offline: 180-second startup and 600-second active-session bounds validated, 69/69 game-control tests pass; no conflicting non-null aliases. |
| Current binary | SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`; stale reported `b01f1b...` not used. Steamworks/15-player ON, EOS/PlayFab OFF. No matching Release PDB/map, so source-symbol attribution remains limited. |
| Capsule and room integrity | PASS: static capsule `replay_ready=true`; direct component hashes match all six preserved records. Original and staged room fixtures match SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. |
| Diagnostic no-playback mode | PASS by source audit: startup flag precedes restore callbacks; pending queue activation and frame dispatch are disabled; replay-origin SDL keyboard/mouse pushes rejected; mode persists until UI teardown. No new live validation. |
| Fingerprint timing | PASS by source audit: first Entity destructor captures stack/scalar data before marker queue insertion. 4096 capture cap with overflow/incompleteness counts; potential truncation if >542 earlier init markers. |
| Authorization and phases | No launch authorized. Fresh exact-hash approval and desktop confirmation required. Phase3E **FAIL**; Phase3F/S6 **NOT TESTED**; S6 focus-loss rejection **NOT TESTED**. |

## Immediate MCP recovery and timeout validation, offline 2026-11-07

| Requirement | Observation |
|---|---|
| Process/session recovery | PASS: pre-recovery and post-reload MCP status showed no owned active session; Windows process listing showed no `barony.exe`. All rejected requests failed argument validation before process creation. |
| Config restoration | PASS: removed only temporary game-control authorization flags from `.mcp.json` and `.jcode/mcp.json`; approved build/data paths preserved; byte comparison clean. Active JCode MCP connection reloaded. |
| Permission state | PASS: post-reload game control enabled=false/authorized=false; test execution enabled=false/authorized=false; active session=false; active jobs=0. |
| Timeout validation cause | CONFIRMED: optional legacy timeout was sent as null but declared integer-only, causing `invalid integer argument: timeout_seconds`; a second request containing both non-null aliases failed the intended conflict check. |
| Correction and tests | PASS offline: null timeout aliases normalize to omission, bounded integer fields remain enforced, and conflicting non-null aliases reject before process creation. Game-control mocks69/69; MCP stdio32 passed/1 Windows privilege skip; execution mocks21/21. No Barony launch. |
| Acceptance boundary | Phase3E remains **FAIL**; Phase3F/S6 and S6 focus-loss rejection remain **NOT TESTED**. No launch authorization is active. |

## Call-site diagnostic preparation, offline 2026-11-07

| Requirement | Offline observation |
|---|---|
| Begins before first deletion | PASS by source: function-local diagnostics state initializes on the first destructor call; copied Entity metadata and caller frames are collected before destructor cleanup and tombstone insertion. This is not a new live startup observation. |
| Sample coverage | 4,096 process-initialization capture attempts maximum; 3,554 historical markers are below the cap, leaving a 542-event margin only if there are no earlier process-init deletions. Every post-cap event is counted, so any truncation at the relevant boundary is visible. |
| Phase and operation association | PASS by source/test: each fingerprint group includes phase and operation; first empty-to-nonempty transition retains and reports its own numeric callsite offsets. |
| Bounded/incomplete output | At most16 groups, six image offsets/group, and existing 12-report ceiling. Missing image frames, cap skips, and excess distinct groups are counted; summary sets `sample_incomplete=1` when attribution is incomplete. Numeric/copy-only records, no tombstone dereference. |
| Actual lifecycle test | PASS: 4,101 production Entity destructions via real list deconstructor; 4,096 captures and five counted post-cap skips; focused CTest1/1 and direct executable pass. |
| Diagnostic restore | Source audit confirms fail-closed allowlisted startup mode before restore callbacks, diagnostic playback/SDL dispatch gates, normal capsule validation, and strict detached-map guard. No new live test; zero dispatch remains to be verified in the authorized diagnostic. |
| Candidate and capsule | Current candidate SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`; Steamworks/15-player ON, EOS/PlayFab OFF. Six component hashes match preserved record; room fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`; static capsule `replay_ready=true`. Release PDB missing. |
| Permission/acceptance | No launch; MCP game control and test execution disabled/unauthorized; no process. Fresh explicit authorization and desktop confirmation required for exactly one diagnostic restore. Historical Phase3E FAIL; Phase3F/S6 NOT TESTED. |

## P0 initialization backlog source tracing, offline update 2026-11-07

| Requirement | Offline observation |
|---|---|
| Confirmed producer | Source audit finds `Entity::~Entity()` appends the tombstone; the owner node's `entityDeconstructor()` invokes it through `list_RemoveNode()`. This confirms the immediate producer, not the higher-level caller of the 3,554 initial destructions. |
| Intended retirement | Simulation drains after a behavior callback and restarts list traversal; shutdown and detached-storage teardown also drain. These distinct boundaries do not establish which owner cohort the initial batch represents. |
| Historical caller attribution | **NOT AVAILABLE:** prior live log did not capture stacks. It reports process-initialization/unclassified for all 3,554. `owner=other` covers any list except the three active map lists recognized by `list_RemoveNode()`, including possible temporary/non-active-instance lists. VR render-only hands and world-UI tooltips are source candidates only, not proven sources. Neither multiple vs repeated caller nor normal-startup prevalence is known. No conclusion based on UID/sprite sentinels. |
| New bounded instrumentation | PASS by build/source: captures at most4,096 initialization stack-capture attempts, groups at most16 distinct signatures, stores at most6 return-address offsets per group, and emits a bounded aggregate at lifecycle reports under the existing 12-report limit. This is superseded by the newer preparation section above, which adds per-group phase/operation and explicit incompleteness counters. No entity-marker pointer dereference or behavior/queue cleanup change. |
| Production regression coverage | PASS: actual production Entity destructor and list deconstructor path exercised for 4,097 destructions; exactly4,096 callsite captures were retained and grouped within the cap; lifecycle CTest1/1 and direct executable passed. |
| Windows Release build | PASS: affected `barony` and lifecycle test target built. SHA-256 `b01f1bcb6e02440ae8d44b18654955c85828930e0b912678dc38afca1a547c2b`; Steamworks/BARONY_SUPER_MULTIPLAYER (15 slots) ON, EOS/PlayFab OFF. New binary is not authorized for launch. |
| Python regressions | PASS: game-control64; MCP bridge32 with one Windows symlink-privilege skip; mocked execution lifecycle21. `git diff --check` passed. |
| Safety and acceptance | No deletion correction; `WorldState::loadDetachedMap` guard unchanged. No game launched, MCP control/execution remain disabled, no process. Capsule, fixture and prior evidence preserved. Historical Phase3E FAIL; Phase3F/S6 and S6 focus-loss NOT TESTED. |

## Authorized live diagnostic restore, 2026-11-07

| Requirement | Observation |
|---|---|
| Authorization and process count | PASS: owner confirmed desktop availability and authorized exactly one diagnostic. Two malformed bridge requests were rejected before process creation; absence was verified before the single actual launch. One process only, session `1b46f32f-dd8d-423f-8eae-7c9de73ed454` / PID 7516. No retry. |
| Preflight | PASS: executable SHA-256 `89F32859018AC22C937B812B719AA2D44B3A523040986C2985FD821BE9A35C78`; feature cache Steamworks and 15-player support ON, EOS/PlayFab OFF; exact capsule static inspection `replay_ready=true`; all six original component hashes and recording-room fixture hashes match; licensed data root exists; no existing process/session. Runtime log says Steam unavailable and continues offline/non-Steam; compile-time Steamworks remained ON. |
| Diagnostic mode | PASS: runtime recognized mode before restore. Protocol capsule identity `2026-11-05T23:52:37Z|automatia_recording_room_v1.lmp#world`, action stream present/`INTENTIONALLY_INACTIVE`, playback queue false, replay-origin dispatched 0 and consumed 0. |
| Native restoration | **FAIL before UI_READY**: native restore status `FAILED`, detail `capsule player velocity or restored entity is invalid`; detailed log identifies pending deletion as the saved map activation blocker. Process exit 0 is orderly cleanup, not restore success. |
| Queue origin/chronology | First empty→nonempty marker: `process-initialization`, phase unclassified, owner other, map unknown, uid4294967294, sprite4294967295, depth0→1. At first clear boundary there were 3,554; all attributed process-initialization/unclassified; reset/clear drained0. Bootstrap retained3,554; detached-map activation guard refused restore. Teardown added123 markers; shutdown drained3,677 total. |
| Root cause | **UNRESOLVED**: earliest observable origin is process initialization, but concrete destructor call sites and entity/list ownership remain unknown. Source interpretation: UID `4294967294` is constructor fallback `-2` when no map owner resolves or client/non-loading applies; sprite `4294967295` is placeholder `-1`. Diagnostic `owner=other` is not definitive actual ownership. These conditions narrow but do not identify the cohort. Normal startup incidence is unknown. No cleanup correction or guard bypass. |
| Evidence and cleanup | PASS: logs/timeline/result retained under `automatia-tests/results/mcp-game/1b46f32f-dd8d-423f-8eae-7c9de73ed454/`. Original capsule components, original fixture and staged fixture unchanged. Both MCP configs restored/reloaded; status says game-control and test-execution disabled/unauthorized; no active session/job; no Barony process. |
| Acceptance status | Diagnostic only, not replay acceptance. Historical native Phase3E `ERROR/RESTORE` and Phase3E **FAIL** remain. Phase3F/S6 and S6 focus-loss rejection remain **NOT TESTED**. No further launch authorized. |

## Offline diagnostic restore profile, 2026-11-07

| Requirement | Offline observation |
|---|---|
| Profile and authorization | PASS by bridge tests/source: optional `capsule_mode=diagnostic_restore` is enum-allowlisted, requires a discovered complete capsule and exact `START CAPSULE DIAGNOSTIC RESTORE` confirmation, and fails before process creation for invalid/missing mode authorization or capsule. Default `replay` behavior and confirmation remain unchanged. |
| Native mode establishment | PASS by Release build/source audit: `--automatia-diagnostic-restore` is handled during startup argument parsing before capsule preparation/restore callbacks; missing capsule or failed mode establishment fails closed. UI telemetry is enabled, keyboard/mouse controls are disabled, and mutating MCP UI commands are rejected. |
| Restore safety | PASS by source audit: native capsule/world/player/S.A.M. validation remains the normal path. Strict `WorldState::loadDetachedMap` guard unchanged. No pending deletion queue clearing or lifecycle correction. |
| Saved action stream | PASS by shared native policy and bridge tests: action stream is validated/present but intentionally inactive; logical replay not activated, MCP playback queue cannot activate at queue/start/UI_READY, and replay-origin SDL push helpers reject diagnostic dispatch regardless of tick/focus. Normal replay mode remains enabled through the prior path. |
| Diagnostic evidence | PASS by source/build and bridge parser tests: records include mode, capsule identity, stream presence/status, actual queue activation, native restore status/detail, and replay-origin dispatched/consumed counts. Records are bounded and captured separately from command acknowledgments, including before UI_READY. |
| Native regression tests | PASS 6/6 focused CTests: replay, bug capsule, restore lifecycle, entity deletion lifecycle, evidence, UI. UI tests exercise production-shared queue/start/activation/dispatch policy with normal, diagnostic, failed-restore, UI_READY/focus, and ticks1396/1397 conditions. These do not run a full Barony startup or actual SDL event loop. |
| Bridge regressions | PASS: game-control64; MCP bridge32 with one Windows symlink-privilege skip; mocked execution lifecycle21. The mocked tests do not substitute for live runtime acceptance. |
| Release build | PASS: `barony.exe` and `automatia_ui_tests` built. Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots / 14 remote clients), EOS/PlayFab OFF. SHA-256 `89F32859018AC22C937B812B719AA2D44B3A523040986C2985FD821BE9A35C78`, configuration compatible but not byte-identical to earlier builds. |
| Preserved inputs | PASS: six original capsule component hashes and generated room fixture SHA-256 were reverified unchanged. Licensed data and historical evidence unchanged. |
| Permissions/process | PASS offline inspection: `.mcp.json` and `.jcode/mcp.json` aligned and omit permission-enabling flags; defaults remain disabled. `tasklist` reports no `barony.exe`. No Barony process was launched. |
| Live diagnostic restore | **NOT RUN.** No fresh authorization exists. Full native bootstrap/restore success/failure and real SDL event-loop suppression remain unverified without an authorized startup. |
| Phase outcome | Historical native runner `ERROR/RESTORE` and Phase3E **FAIL** remain. Offline mode tests do not change acceptance. Phase3F/S6 and S6 focus-loss input rejection remain **NOT TESTED**. The 3,554-marker origin remains unresolved. |

## Authorized diagnostic prelaunch gate, 2026-11-07

| Requirement | Observation |
|---|---|
| Owner authorization | Explicitly granted for exactly one diagnostic with current binary SHA-256 `5840bc5a59ef06c898ac43238011f93844fde8d5aac939ea412067deb8746fa7`, and owner confirmed desktop availability. |
| Executable/capsule/fixture | PASS preflight: binary hash matched; six original capsule component hashes match preserved values; read-only inspection says `replay_ready=true`, `native_restore_validated=false`; generated room fixture bytes hash to `254DDE351BE64918FB612B02D3B76210EF1C8DE6E2542F511C13F13BD9FBA608`. |
| Config/process | PASS preflight: both MCP files aligned and lack permission flags; MCP status says game control and test execution disabled/unauthorized, no session/jobs; OS query found no `barony.exe`. No permissions were changed. |
| No-input guarantee | **BLOCKED before launch.** Successful native restore queues the preserved `mcp_actions` stream and starts it at UI_READY. Its W events are at ticks1396/1397. No supported bridge control cancels queued playback before dispatch; process stop after success could race input. |
| Diagnostic launch | **NOT RUN**, as explicitly required if no-input behavior cannot be guaranteed. No native lifecycle chronology or new session evidence exists. |
| Historical verdict | Native runner `ERROR/RESTORE` and Phase3E **FAIL** unchanged. Phase3F/S6 and S6 focus-loss rejection remain NOT TESTED. |

## Instrumented-startup offline preflight, 2026-11-06 23:35 UTC

| Requirement | Offline observation |
|---|---|
| Earliest producer coverage | PASS by source audit: `Entity::~Entity()` calls diagnostics initialization through `currentPhase()` before its first tombstone append. Queue producer is the destructor; operation starts as process initialization. Startup list-head boundary is sampled in `init.cpp`. This confirms instrumentation coverage, not the historical backlog origin. |
| Safe copied data / queue transition | PASS: copied scalar metadata, owner/map when valid, phase/operation, queue before/after and first empty-to-nonempty marker. No tombstone pointer retained or dereferenced. |
| Bounded impact | PASS structurally: max16 entity samples,16 queue boundaries,12 aggregate reports; no per-marker logging or simulation state mutation. Runtime overhead has not been benchmarked. |
| Root cause of 3,554 markers | **UNRESOLVED**. Normal-startup versus capsule-specific incidence and safe retirement remain unverified. No behavior-changing cleanup; detached-map guard unchanged. |
| Release build | PASS, Steamworks ON, 15-player multiplayer ON (15 slots/14 remote clients), EOS/PlayFab OFF. SHA-256 `5840bc5a59ef06c898ac43238011f93844fde8d5aac939ea412067deb8746fa7`; compatible configuration, not byte identity. |
| Pinned executable acceptance | **BLOCKED for launch**: supplied hash `a1857187e4e487876c86ca3049cd286b86cb0a223db9e93ab847521b8bc88e29` was verified before final instrumentation refinements; current rebuilt output is `5840bc5a59ef06c898ac43238011f93844fde8d5aac939ea412067deb8746fa7`. Require fresh owner approval of the current hash or a matching pinned rebuild. |
| Focused native CTests | PASS 6/6 registered tests: replay, bug capsule, restore lifecycle, entity deletion lifecycle, evidence, UI. |
| Python bridge tests | PASS: MCP32 with1 Windows symlink privilege skip; execution lifecycle21; game-control63. |
| Capsule and fixture integrity | PASS: six local capsule hashes rechecked and match preserved observation; read-only inspection says `replay_ready=true`, valid fingerprint format, zero mods, `native_restore_validated=false`. Preserved and prior failed-session room copies each match SHA-256 `254DDE351BE64918FB612B02D3B76210EF1C8DE6E2542F511C13F13BD9FBA608`. |
| Licensed data / active S.A.M. | Approved Steam data path and `lang/en.txt` present; zero-mod static capsule fingerprint validated. No live active S.A.M. comparison performed because no launch. No data/capsule/evidence modified. |
| Live acceptance and permissions | No launch. Historical runner `ERROR/RESTORE`, Phase3E **FAIL**. MCP gameplay/test gates disabled and unauthorized, no session/jobs, no Barony process. Phase3F/S6 and S6 focus-loss rejection NOT TESTED. |

Stop before launch. A single diagnostic startup requires fresh explicit authorization and desktop availability confirmation. It is not acceptance replay.

## Offline P0 lifecycle follow-up, 2026-11-06 23:02 UTC

| Requirement | Offline observation |
|---|---|
| Historical backlog cause | **UNRESOLVED**. 3,554 baseline markers predated bootstrap in the live run. Source identifies `Entity::~Entity()` as the marker producer and normal simulation/map-transition drain boundaries, but cannot attribute these prior markers or show whether normal startup also accumulates them. |
| Safe cleanup correction | **NONE IMPLEMENTED**. Strict detached-map pending-deletion guard preserved. Existing detached storage teardown still globally drains after owned-list destruction; tests document, not authorize expanding, that behavior. |
| Bounded diagnostics | PASS source/build: lifecycle phase, copied owner context, scalar entity snapshot, player-reference flag, queue depth and aggregate totals. Fixed sample/report bounds. No marker pointer is retained or dereferenced. |
| Production lifecycle regression | PASS: actual production Entity ctor/dtor, list removal/deconstructor, preexisting plus newly appended queue markers, deferred queue drain, detached map storage teardown. Not a full initialization reproduction. |
| Focused native CTests | PASS 6/6: restore lifecycle, bug capsule, replay, evidence, UI, entity-deletion lifecycle. |
| Python unit suites | PASS: MCP32 with1 Windows symlink privilege skip, execution21, game-control63. |
| Windows Release build | PASS. Steamworks ON, 15-player BARONY_SUPER_MULTIPLAYER ON, EOS/PlayFab OFF. New hash `a1857187e4e487876c86ca3049cd286b86cb0a223db9e93ab847521b8bc88e29`, compatible configuration, not byte-identical to earlier hash. |
| Capsule / fixture / evidence | Capsule read-only inspection retains `replay_ready=true`; no artifacts or fixture touched. Historical post-replay six-component/fixture hashes remain in the exact replay report. No new byte-hash recalc was performed in this offline continuation. |
| Runtime acceptance | Historical native `ERROR/RESTORE`, Phase3E **FAIL** unchanged. No launch. Phase3F/S6 NOT TESTED; S6 focus-loss rejection NOT TESTED. |
| Gates / process / diff | MCP status both permissions disabled/unauthorized; no active session/jobs. No `barony.exe`. `git diff --check` passed, line-ending notices only. |

## Latest supervised exact replay, 2026-11-06 05:44 UTC

| Requirement | Actual observation |
|---|---|
| Authorized launch budget | Exactly1 launch used, session `1a3be0e6-bf94-4f59-8087-58c3d13d8d2e`; no retry. Startup/active limits180/600 seconds. |
| Build/capsule/fixture/preflight | PASS: authorized executable hash matched; Steamworks/15-player ON, EOS/PlayFab OFF; exact six-component capsule, valid checkpoint/timing/action stream, zero-mod S.A.M. fingerprint, strict static preflight and replay_ready=true. Runtime build identity v5.0.2 matched capsule. Preserved and session-staged room SHA-256 matched. |
| Native bootstrap deletion lifecycle | FAIL at restore: 3554 pending deletion markers already existed before bootstrap map setup; scoped bootstrap batch handled0 and preserved all3554. |
| Detached room/player/entity restore | FAIL: strict guard rejected `automatia_recording_room_v1.lmp#world` because entity deletion remained pending. Player effects/followers skipped; final runner error `capsule player velocity or restored entity is invalid`. |
| UI_READY / fresh focus / living local player | NOT REACHED / NOT VERIFIED. No telemetry or valid room activation. |
| Checkpoint_boundary tick1124 | NOT REACHED; no sample. |
| W-down/up at1396/1397 | NOT REACHED; dispatched0, consumed0; no shifted/skipped events. |
| State comparison / earliest deterministic divergence | BLOCKED by restore failure; no comparison possible. |
| Native runner vs Phase3E acceptance | Runner **ERROR/RESTORE**, start/end tick0, exit0 on shutdown. Phase3E acceptance **FAIL**. Exit0 is not PASS. |
| Cleanup and permissions | No input sent, held lists empty; release rejected because process already exited. Stop confirmed exited0; OS process absent. MCP configs restored/reloaded, game control and test execution disabled/unauthorized. |
| Phase3F / S6 | NOT TESTED. S6 focus-loss input rejection remains NOT TESTED. |

Evidence `root0/mcp-game/1a3be0e6-bf94-4f59-8087-58c3d13d8d2e/evidence/run-1793943891-1/`; full report `AUTOMATIA_PHASE3E_EXACT_REPLAY_20261106.md`. Offline CTest/Python PASS results remain separate and unchanged. Runtime log noted Steam unavailable/offline mode; no active Steamworks session verified. Original capsule and generated room unchanged. The single authorization is consumed; no retry. Follow up offline on the 3554-marker pre-bootstrap backlog without weakening the guard or clearing queues indiscriminately.

## Historical offline restore verification, 2026-11-06 05:36 UTC

| Requirement | Offline observation |
|---|---|
| Guarded bootstrap deletion correction | PASS at source/build/test level: only post-baseline markers are eligible at the quiescent capsule boundary; baseline queue preserved; invalid accounting fails closed. Strict `src/world_state.cpp` guard unchanged. |
| Focused native regression coverage | PASS: `automatia_restore_lifecycle_tests` built and passed, covering deletion batch accounting, bootstrap ordering, detached-map guard, player/entity checks, failure cleanup, and ordinary non-capsule map path. This uses source-contract/native helper tests, not a launched game. |
| Windows Release build/configuration | PASS: targets built; Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots/14 remote clients), EOS/PlayFab OFF. New `barony.exe` SHA-256 `D5CD718BB5AD9A2AE57145A902A15003A22F54EB90DB0B3FF0F09B977EE84D6B`. Configuration compatibility verified, not byte-for-byte binary parity with old executable. |
| Focused CTests and bridge validators | PASS: CTest 6/6; MCP bridge 32 passed/1 privilege skip; execution lifecycle 21 passed; game-control 63 passed. |
| Capsule and generated room | PASS unchanged: all six original capsule component hashes and room fixture hash reverified. See full report for hashes. |
| Runtime restore / replay acceptance at that checkpoint | NOT TESTED offline. No game launch had been authorized or performed at that time. |
| Live Phase3E result at that checkpoint | Earlier runner `ERROR/RESTORE`, session `8b7451ee-d2ce-4e57-b412-500dcacc0e7e`. The later live result is in the latest section above. |
| Process / MCP permissions | PASS: no Barony process; game-control and test-execution enabled/authorized flags false, no active session/jobs. |
| Phase3F / S6 | NOT TESTED. S6 focus-loss input rejection explicitly remains NOT TESTED. |

Offline follow-up evidence and the subsequently executed replay are documented in `AUTOMATIA_PHASE3E_EXACT_REPLAY_20261106.md`. The offline result did not predict or replace live restoration; historical rows below remain unchanged.

## Historical exact replay acceptance, 2026-11-06 01:00 UTC

| Requirement | Actual observation |
|---|---|
| Exact build/capsule/fixture/data/configuration | PASS: pinned executable and six capsule hashes unchanged; trusted generated replay fixture matches original; approved licensed data; Steamworks/15-player ON, EOS/PlayFab OFF. |
| Strict static preflight / replay_ready | PASS before/after launch; not a native restore certificate. |
| Native restore | FAIL: initial start.lmp bootstrap, saved recording-room activation blocked by pending entity deletion, final restored-player/entity rejection. Runner result ERROR/RESTORE retained. |
| UI_READY / fresh positive focus / living expected spawn | NOT REACHED / NOT VERIFIED; no ready-state telemetry. |
| Checkpoint_boundary tick1124 equivalence | BLOCKED: no replay boundary or state sample. Source phase samples preserved. |
| Actual dispatch / game consumption | Source2, replay dispatched0/consumed0; actual replay ticks absent. Required1396/1397 (+272/+273) remain unverified. |
| Pre-input / post-input / phase-aligned comparison | BLOCKED by native restore failure, zero replay state samples, no computable first deterministic state divergence. |
| Input cleanup | No gameplay input sent, held lists empty; release request rejected because already exited. No successful release acknowledgment claimed. |
| Phase3E / Phase3F / S6 | Phase3E FAIL, successful source recording unchanged. Phase3F/S6 NOT TESTED and outside scope. |
| Budget / process / permissions | Exactly1/1 launch, no retry. Native exited0, OS process absent; original configs restored identically and actual MCP reloaded/status disabled for gameplay and tests. |

Session `8b7451ee-d2ce-4e57-b412-500dcacc0e7e`, evidence `root0/mcp-game/8b7451ee-d2ce-4e57-b412-500dcacc0e7e/evidence/run-1793926778-1/`. Full report `AUTOMATIA_PHASE3E_EXACT_REPLAY_20261106.md`. No remaining launch authorization. Historical rows below remain unchanged.

## Latest recording retry, 2026-11-05 23:53 UTC

| Requirement | Actual observation |
|---|---|
| Native isolated fixture / correct living spawn | PASS: format1 loaded absolute session path, UI_READY tick8, HP40/MP20 at264,264,-1. |
| Focus / ownership / single-player | PASS: fresh0ms SDL+Windows positive, matching session, network disabled. |
| Floor / enclosure / hazards | Native local floor support and visible clear floor PASS; exact loaded file confirms boundary collision tiles and no authored hostile. Physical wall-contact collision NOT TESTED. |
| Atomic tap actual consumption | PASS: W-down1396/up1397, request6, gap1, explicit consumption paths, held keys empty. |
| Early capsule / complete actions / S.A.M. / strict static preflight | PASS: checkpoint1124/capture1637, six nonempty files, two consumed actions, canonical stock empty fingerprint, replay_ready=true. Native restore still NOT TESTED. |
| Source phase boundary evidence | PASS: tick1124 checkpoint_boundary ordinal1 and post_simulation ordinal2, distinct files. Cross-run comparison NOT TESTED. |
| Replay schedule and comparison | NOT STARTED: future required absolute1396/1397, offsets+272/+273 from1124. No replay permission inferred. |
| Phase3E / Phase3F / S6 | Recording/capture sub-milestone PASS. End-to-end replay unverified, historical FAIL unchanged. Phase3F/S6 NOT TESTED. |
| Cleanup / budget | PASS: one authorized retry launch, releases0/0, owned stop/process absent, both configs restored/reloaded and gameplay/test gates disabled. |

Full report and exact capsule/hash pinning: `AUTOMATIA_PHASE3E_RECORDING_RETRY_20261105.md`. Historical failure rows below are not retroactively upgraded.

## Latest supervised fixture/recording attempt, 2026-11-05 23:09 UTC

| Requirement | Observed result |
|---|---|
| Approved build / Steamworks /15-player / EOS/PlayFab | Preflight PASS, exact executable hash recorded. |
| Generated isolated room | File creation PASS, native loading FAIL: relative name resolved under licensed datadir, file absent there. |
| Native readiness/focus/player/spawn/floor/collision/hazards | NOT VERIFIED; INITIALIZING only, run ABORTED tick281. |
| Atomic tap consumed within two ticks / unstuck release | NOT TESTED; no input sent. |
| Checkpoint / complete capsule / canonical S.A.M. / strict preflight / replay_ready | NOT TESTED; no new capsule. |
| Conditional exact replay / correct ticks / phase-aligned equivalence | NOT STARTED / NOT TESTED because Session1 failed. |
| Phase3E / Phase3F / S6 | Fresh Phase3E BLOCKED; historical replay FAIL unchanged. Phase3F/S6 NOT TESTED. |
| Launch budget / retry | One actual new launch, no retry, unused second is conditional replay only. |
| Cleanup | Native shutdown, OS process absent, configs restored, active MCP gameplay/test gates disabled. Stop response timed out; no fake release/stop PASS. |

Session `b45441da-f025-4369-b346-443f48947381`, root `root0/mcp-game/b45441da-f025-4369-b346-443f48947381/evidence/run-1793920082-1/`. Full report: `AUTOMATIA_PHASE3E_FRESH_ACCEPTANCE_20261105.md`. No new launch is permitted after this failed Session1 without fresh authorization. Earlier evidence/status entries remain historical.

## 2026-11-05 UTC offline addendum, no new live result

| Requirement | Current evidence/status |
|---|---|
| Failed Session1 cause | Confirmed bottomless-pit death by screenshot and map/state audit. Last alive2002, HP0 at2003. |
| Historical input consumption | Confirmed consumed down1733/up2361,628 ticks. Owned W still held at2012. |
| Bounded atomic tap and cleanup | Offline implementation/tests PASS: two simulation ticks, focus/player loss, cancellation, timeout, source-aware release and queue-only rejection. Corrected live path NOT TESTED. |
| Capture rejection diagnostics | Offline tests PASS, incomplete evidence replay_ready=false, no completed capsule manufactured. |
| Safe fixture initialization | Deterministic enclosed room bytes and exclusive creation PASS offline. Native spawn/collision/full-state initialization NOT TESTED. |
| Regression/build | Python63 PASS;31 PASS/1 privilege SKIP;20 PASS. Native4/4 PASS. Windows Release build PASS. |
| Live Phase3E / Phase3F / S6 | Prior Phase3E FAIL unchanged; Session1 FAIL/BLOCKED, Session2 NOT STARTED; Phase3F/S6 NOT TESTED. |

Full report: `AUTOMATIA_PHASE3E_RECORDING_FAILURE_20261105.md`. No launch authorization is active. At least two newly authorized sessions are needed for fresh recording and its exact replay. The historical summaries below remain unchanged, including their then-unresolved interpretations.

Evidence date: 2026-11-04. The final one-launch authorization was used exactly once. Native restore, UI_READY/single-player telemetry, deferred dispatcher activation, and actual W down/up dispatch and consumption PASS as individual stages. End-to-end live Phase 3E remains FAIL: source ticks 2778/2788 from checkpoint 1211 should occur at +1567/+1577, while the live run dispatched at ticks 1221/1231 (+10/+20). Replay's forced restore PLAYER hash matches source checkpoint evidence; its first post-simulation sample at tick1211 shows yaw0.26/pitch0.0325 versus capsule checkpoint 0/0 before replay W dispatch. Startup mouse/input or normal simulation may explain this, but evidence does not decide. Raw non-player tick1211 hash differences are not proven equivalent-phase because the source sample lacks phase metadata. The exact first world divergence remains unresolved and the replay state JSON was overwritten. Source ordering confirms simulation ticks can advance before UI_READY/focus replay activation, but no tick-by-tick wait trace survives. Offline phase-aware diagnostics and focused tests pass; they do not alter live FAIL. Phase 3F and S6 remain NOT TESTED. MCP permissions are default-disabled.

## Session 1 fresh recording under new grant (2026-11-05, actual launch 1/2)

| Requirement | Status | Evidence |
| --- | --- | --- |
| Correct approved executable/data/build flags | PASS | Release exe SHA-256 `DFAB7A25BC60EC836514D3D59DF2A9A4C765CE8721A8A9F2B38F9DCD60E21CDE`; licensed `lang/en.txt` exists. Steamworks and BARONY_SUPER_MULTIPLAYER ON; EOS/PlayFab OFF. |
| UI_READY, focus and isolated local gameplay | PASS, initial state | Session `1ebdeb9e-99f2-44ab-bf77-9ad2b111e0a1`; tick1098 fresh telemetry: alive slot0, `start.lmp`, HP40/MP20, network disabled, fresh SDL/Windows focus. |
| Checkpoint arming | PASS | Capsule `session1_20261105_0039`, checkpoint tick1329; MCP and runtime accepted action recorder arming. |
| Bounded W down/up recording | FAIL | Down request queued at tick1733; player telemetry was unavailable by2012; up request queued at2361. Timeline contains queue acknowledgments but no evidenced action-consumed records. 628 simulation ticks elapsed between requests, so action was not bounded as required. |
| MCP capture response | BLOCKED | `automatia_capture_bug_capsule` returned `TEST_EXECUTION_REJECTED`: a fresh live player is required. |
| Capsule completeness | NOT TESTED | No capsule directory/manifest was created. |
| Fingerprint, strict preflight, replay_ready | NOT TESTED | No artifact was captured to validate. |
| Session 1 acceptance | FAIL | Required consumed input, visible/state effect and complete replay-ready capsule were not established. Game-over UI resources appeared later in startup diagnostics; exact cause/player-loss tick is unresolved. |
| Session 2 replay | NOT STARTED | Conditional on full Session 1 pass; prerequisite failed. |
| Cleanup and authorization restoration | PASS | Release-all accepted with zero held inputs; owned stop returned STOPPED/process_alive=false; OS confirms no `barony.exe`. MCP reloaded and status confirms game-control/test-execution disabled, no active session/job/process. |

Evidence: `root0/mcp-game/1ebdeb9e-99f2-44ab-bf77-9ad2b111e0a1/evidence/run-1793839110-1/` (timeline, metadata, startup and post-action screenshots). Actual game launches in this grant: **1/2**. No automatic retry; another Session 1 requires fresh explicit authorization. Historical Phase 3E replay failure below is unchanged.

## New two-launch authorization attempt (2026-11-05)

| Requirement | Status | Evidence |
| --- | --- | --- |
| Desktop confirmation | PASS | Owner confirmed availability before launch request. |
| Session 1 game launch | BLOCKED before process creation | `automatia_enter_test_level` rejected the request because the active bridge defaulted to repository-root data, which did not contain `lang/en.txt`. No process/session/evidence directory was created. No retry was attempted. |
| Session 1 recording/capsule | NOT TESTED | The game never started. |
| Session 2 replay | BLOCKED / NOT STARTED | Strictly contingent on a fully passing Session 1; none exists. |
| MCP permissions and process cleanup | PASS | Configs restored and reloaded; status confirms game control and test execution disabled, no active session/jobs/process. |
| Config correction | PASS, offline only | Both configs now pin the approved project-local Release build and licensed data directory while keeping all authorization flags absent. This does not retry the launch. |

Actual game processes launched under this grant: **0/2**. One session-start request was rejected before process creation. A new explicit owner confirmation is required before retrying Session 1. All historical live replay classifications below remain unchanged.

## Final supervised replay acceptance (2026-11-04, authorized launch 1/1)

| Requirement | Status | Evidence |
| --- | --- | --- |
| Exact capsule native restore and timing acceptance | PASS | Session `647ce490-fc3a-4881-b288-aee0b23bf57f`; checkpoint restored at tick1211 on `start.lmp`; strict timing and S.A.M. checks accepted. |
| Genuine UI_READY and local single-player gameplay | PASS | Fresh telemetry: alive slot0, `start.lmp`, HP40/MP20, network disabled, matching session. Initial fresh positive focus confirmed. |
| Deferred replay activation after readiness/focus | PASS | Automation evidence records replay queued then started after UI_READY/fresh focus. |
| Recorded action count | PASS | Preserved source stream contains 2 consumed events: W down at tick2778/frame557 and W up at tick2788/frame559; checkpoint tick1211. |
| Replay dispatched/consumed input | PASS, limited | Both events dispatched and consumed in the owned process; effective W state true then false; zero replay rejected/skipped events in log. Actual dispatch ticks were 1221/1231. |
| Replay tick scheduling in authorized live run | FAIL, unchanged | Required checkpoint-relative offsets are +1567/+1577; live runtime used frame normalization and dispatched +10/+20. This historical result is not retroactively changed by the offline correction below. |
| Tick-aligned state comparison | FAIL | Replay's forced restore snapshot PLAYER hash matches source checkpoint evidence; the replay's first post-simulation sample at tick1211 changes player rotation to yaw0.26/pitch0.0325 versus capsule yaw/pitch0/0, before replay W dispatch at1221. Raw cross-run ENTITIES/GAMEPLAY_TIMERS/PLAYABLE_Z/RNG hashes differ, but legacy source sample lacks phase metadata, so this is not a verified phase-aligned world-state mismatch. The exact first divergence remains unresolved; tick1211 state JSON was overwritten. |
| Logical replay evidence outcome | PASS, limited scope | Bounded logical replay reached tail tick3303. This indicates orchestration completion only, not complete gameplay replay. |
| Owned process exit | STOP REQUESTED, exit code 1 | Windows cleanup explicitly terminates the owned Job Object with code1. No independent crash evidence. |
| Phase 3E end-to-end acceptance | FAIL | Event delivery/consumption occurred at wrong simulation ticks and aligned state diverged. |
| Phase 3F integrated demonstration | NOT TESTED | Not attempted because Phase 3E did not pass. |
| Focus-loss rejection S6 | NOT TESTED | Focus loss and regain observed, but no input attempted during the false-focus interval. |
| Cleanup and permission restoration | PASS | Release-all reported zero held inputs; stop reported process absent; tasklist confirmed PID25340 absent. Both configs restored to defaults, MCP reloaded/status verified game-control and execution disabled, no session/job/process. |

Exact run evidence and full report: `docs/AUTOMATIA_PHASE3E_LIVE_REPLAY_20261104.md`. Session `647ce490-fc3a-4881-b288-aee0b23bf57f`; PID25340; evidence `root0/mcp-game/647ce490-fc3a-4881-b288-aee0b23bf57f/evidence/run-1793755872-1/`. Exactly 1/1 launch used; no retry or future launch is authorized by this grant.

## Offline checkpoint-relative timing correction (2026-11-04, no game launch)

| Offline requirement | Status | Evidence |
| --- | --- | --- |
| Scheduler root cause | PASS, diagnosed | `ActionStreamPlayback::next()` used `candidate.frame - firstRecordedFrame` relative to activation frame, discarding the restored checkpoint-clock schedule. `processFrameBeforeGui()` runs after `gameLogic()` advances simulation ticks; UI_READY/focus wait does not pause ticks. |
| Canonical due-time rule | PASS, implemented | `due_tick = event.tick = stream.checkpointTick + (event.tick - stream.checkpointTick)`. Dispatch only at exact `currentTick == due_tick`; if `currentTick > due_tick`, cancel with an explicit missed-simulation-tick error. No shifting, skipping, bunching, wall-clock delays, or automatic simulation pause. |
| Readiness/focus policy | PASS, offline coverage | Pending activation still waits for genuine UI_READY and fresh positive focus. Simulation may advance while pending; if it passes an event's due tick, playback fails explicitly. Focus loss after activation cancels playback and invokes release cleanup. |
| Preserved capsule schedule | PASS, offline native | Original unchanged capsule loaded via native test: checkpoint 1211; W down 2778 (+1567); W up 2788 (+1577), 10 ticks apart. Neither fires at 1221 or 1231; both are returned only at their source ticks. |
| Release build and focused CTest | PASS | Final Release `barony`, `automatia_replay_tests`, `automatia_bug_capsule_tests` build exited 0. Focused CTest (`automatia_replay`, `automatia_bug_capsule`, `automatia_ui`) PASS 3/3. Exact preserved capsule native loader/cursor executable PASS. |
| Mocked MCP game-control tests | PASS | `python -B tests/automatia_game_control_tests.py` PASS 56/56. No new MCP/runtime feature gate changed. |
| Live replay and state comparison | FAIL, unchanged | Prior live result remains wrong-tick consumption and state divergence. Offline tests do not execute SDL event loop or prove live tick alignment. |
| Cause of state divergence | PARTIAL / unresolved | Early event delivery is confirmed. Position differences at1221/1231 occur after actual W consumption. Raw tick1211 category hashes differ, but checkpoint-restore and post-simulation samples are phase-ambiguous in the legacy artifacts. No gameplay divergence cause is confirmed. |
| Phase 3F / S6 | NOT TESTED | No additional launch is authorized. |
| MCP/process cleanup | PASS, previously verified | Both MCP configs remain default-disabled, no owned Barony process/session remains. |

The scheduler's exact-tick policy treats late UI_READY/focus as a hard replay failure rather than rewriting the recorded timing contract. A new supervised live authorization is required before acceptance can be reconsidered.

## Offline pre-input evidence audit and phase-aware diagnostics (2026-11-04, no game launch)

| Requirement | Status | Evidence |
| --- | --- | --- |
| Historical evidence integrity | PASS, read-only | The original Session 1 capsule and source/replay evidence were inspected without modification. Source checkpoint state at tick1211 reports player position (88,136,-1), zero velocity and zero rotation; capsule content remains unchanged. |
| Restore-associated hash comparison | OBSERVED, cross-run phase uncertain | Replay's forced restore sample and source tick1211 timeline sample have matching PLAYER, INVENTORY, MAP, WORLD hashes, but differing ENTITIES, GAMEPLAY_TIMERS, PLAYABLE_Z, RNG. The source sample has no phase metadata, so this does not prove a checkpoint restoration defect or locate the first world mismatch. |
| First post-simulation player change before replay W | OBSERVED, causal input unknown | Capsule checkpoint player rotation is [0,0,0]. Replay restore-phase PLAYER hash matches source checkpoint evidence; the first post-simulation tick1211 state JSON shows yaw0.2599999942, pitch0.0324999988, position [88,136,-1], velocity zero. First replay W dispatch is at tick1221. The phase transition is observable, but the records do not show whether startup mouse/input state caused it. |
| Confirmed evidence-capture defect | PASS, diagnosed | `writeState()` opened one tick-only path with truncation, and reference comparison keyed only by tick, replacing duplicate-tick samples without phase awareness. |
| Phase-aware snapshot and file preservation | PASS, offline code/tests | Checkpoint creation and restoration both write the shared `checkpoint_boundary` phase; ordinary samples use `post_simulation`; legacy restore phase is inferred only from a following same-tick `checkpoint_restored`. Same-tick JSON files use `_sample_NN`; reference comparison keys `(tick, phase)` and rejects conflicting duplicates. |
| Divergence diagnostics | PASS, offline code/tests | First mismatch event captures expected/actual root and category hashes, phase/ordinal, replay dispatched/consumed counts, last replay-input tick, and whether replay dispatch preceded the mismatch. |
| Full initial/no-input state equivalence | NOT ESTABLISHED | Replay player rotation changes by the first post-simulation tick1211 sample before replay W dispatch. The source timeline lacks matching phase labels, and existing evidence does not isolate whether startup input or normal simulation caused the change. Raw non-player category differences are not valid cross-phase proof. Source inspection shows simulation ticks can advance before the UI_READY/focus hook, but historical tick-by-tick wait evidence is absent. |
| Release build and focused tests | PASS | Windows Release `automatia_evidence_tests` and `barony` rebuilt after shared checkpoint-boundary instrumentation; focused CTest (`automatia_evidence`, `automatia_replay`, `automatia_bug_capsule`, `automatia_ui`) PASS 4/4; `python -B tests/automatia_game_control_tests.py` PASS 56/56. No game executable was launched. |
| Live Phase 3E / Phase 3F / S6 | FAIL / NOT TESTED / NOT TESTED | Historical Phase 3E remains FAIL due incorrect event ticks and failed state comparison. No further game launch is authorized. |
| Permission and process status | PASS, prior read-only verification | Both MCP configurations remain default-disabled; prior reloaded status showed game control/test execution disabled and no owned session/process. No launch occurred during this audit. |

## Offline replay-session ownership correction (2026-11-04)

| Offline requirement | Status | Evidence |
| --- | --- | --- |
| Root cause identified | PASS, diagnosed | `automatiaFinishBugCapsuleRestore()` called strict playback start before `processFrameBeforeGui()` set `gUiReadyEmitted`; the reason text collapsed that gate into “owned session unavailable.” |
| Deferred playback lifecycle | PASS, code/build | `queueActionStreamPlayback()` validates and holds the stream; activation waits for UI_READY and fresh positive focus, then calls the unchanged strict ownership/single-player/focus gate. |
| Safety and ownership gates | PASS, offline policy tests | Native UI tests cover enabled/owned/windowed/SINGLE/no-splitscreen queue eligibility, UI_READY/focus freshness activation gate, and strict playback gate. Python mocked lifecycle tests cover authorization, stale session/stop and cleanup behavior. |
| Stream scheduling and dispatch path | PASS, offline component coverage | Native replay tests cover frame-relative scheduling and valid/invalid events; compiled runtime logs separate queued/dispatched/consumed/rejected. No offline test executes real SDL event delivery into the Barony event loop. |
| Actual replay input consumption | NOT TESTED | Must observe real W key-down and key-up consumed by game input processing in a supervised session. |
| Tick-aligned replay state comparison | NOT TESTED | Prior endpoint match remains PARTIAL; no qualifying aligned replay observations were produced. |
| Phase 3F / S6 | NOT TESTED | No live demonstration or focus-loss input rejection test. |
| Focused Release validation | PASS | `barony`, `automatia_ui_tests`, `automatia_replay_tests`, `automatia_bug_capsule_tests` build; focused CTest 3/3; mocked game-control suite 56/56. |
| MCP revocation/process cleanup | PASS | Read-only live `automatia_status`: game-control/test-execution disabled, no active session/jobs/process launch; tasklist found no `barony.exe`; both config files contain only `--repo-root .`. |

Live status remains exactly: native restore PASS; MCP replay BLOCKED; state comparison PARTIAL; Phase 3F NOT TESTED; S6 NOT TESTED. Minimum next live acceptance: one freshly authorized supervised launch with the preserved capsule to verify actual event dispatch/consumption and aligned state comparison; no launch is currently authorized.

## Offline Phase 3E timing correction (2026-11-04, historical prerequisite)

| Requirement | Status | Evidence |
| --- | --- | --- |
| Confirmed root cause | PASS, diagnosed | Capture serializes `secret_level` as JSON boolean; runtime finish-restore incorrectly required an integer. This produced the exact observed `capsule timing state is invalid` rejection. |
| Shared strict timing contract | PASS offline | Native parser validates types/ranges and alignment between checkpoint tick, manifest checkpoint tick, level, and failure tick; save/load/restore use it. MCP static readiness enforces equivalent fields and alignment. |
| Preserved Session 1 capsule integrity | PASS offline | Original artifact not modified. MCP inspection reports timing valid (ticks/completion 1211, level 0, secret_level false, map_seed 0), fingerprint valid, two consumed events, strict static preflight and replay_ready true. |
| Native capsule load and replay cursor | PASS offline | Release native capsule test executable loaded the exact preserved capsule and verified its event stream and replay cursor scheduling. This does not exercise graphical runtime restoration or active S.A.M. equality. |
| Release build and focused native tests | PASS | Release `barony`, `automatia_bug_capsule_tests`, and `automatia_replay_tests` build exit 0; `automatia_bug_capsule` and `automatia_replay` CTests passed 2/2. |
| Python/MCP regression tests | PASS | `automatia_game_control_tests.py`: 56 passed; `automatia_mcp_tests.py`: 32 passed, one expected Windows symlink-privilege skip. |
| Previous live native restore | FAIL, unchanged | Session 2 failed before UI_READY with timing-state validation error. Offline fix cannot retroactively pass this live run. |
| Live replay delivery/consumption and comparison | NOT TESTED | Requires a new supervised game launch with explicit owner authorization. |
| Phase 3F integrated demonstration | NOT TESTED | Only after live replay passes and within new authorization. |
| S6 focus-loss rejection | NOT TESTED | No input was attempted while focus was lost. |
| MCP permission/process cleanup | PASS | Reloaded MCP and invoked read-only status: game control and test execution disabled; no active session, jobs, or process launch. |

Minimum future live requirement: one newly authorized supervised launch can test the existing preserved Session 1 capsule's native restore and same-build replay; Phase 3F may be included only after replay passes and if time/scope allow. No live launch is currently authorized.

## Latest authorized two-session acceptance

| Requirement | Status | Evidence |
| --- | --- | --- |
| New checkpoint creation | PASS | Session 1 checkpoint `session1_20261103_1620`, tick 1211, checkpoint armed and recorder active. |
| MCP capture response | PASS | `captured=true`; exact session-scoped artifact returned and independently exact-found/inspected. |
| Capsule completeness | PASS | All required components present/nonempty; action stream valid with 2 consumed W key events and matching session/build/ticks. |
| S.A.M. fingerprint validation | PASS | Canonical fingerprint present; 0 mods; identity format valid. |
| Static restore preflight | PASS | Session 1 artifact passed strict static restore preflight and `replay_ready=true`. |
| Native restore completion | FAIL | Session 2 stdout: `Restore validation failed: capsule timing state is invalid`; process exited before UI_READY. |
| Actual replay-event consumption | NOT TESTED | No successful restore/UI_READY or replay-consumption evidence. |
| Recorded/replayed state comparison | NOT TESTED | Replay did not become gameplay-ready. |
| Phase 3F integrated demonstration | NOT TESTED | Depends on successful replay; not attempted. |
| S6 focus-loss rejection | NOT TESTED | No action submitted while focus was lost. |
| Cleanup and permission restoration | PASS | Session ended, process absent, held inputs none; both configs restored/reloaded and status verifies game control/test execution disabled, no active session/jobs/process. |

Session 1 artifact: `root0/mcp-game/bc6abf94-88ca-4469-97ae-3f0855182bcd/bug-capsules/session1_20261103_1620/manifest.json`. Session 2: `a74925b6-c536-4253-b231-7dba2dfc37c7`. Two of two launches in this grant were consumed; seven total launches across all grants. Steamworks and BARONY_SUPER_MULTIPLAYER/15-slot support remain ON; EOS/PlayFab OFF. No reset/clean/stash/checkout/commit/push occurred.

Offline follow-up required: diagnose the timing-state validation failure before seeking any new live authorization. Do not modify the preserved capsule or infer replay success from startup/log progress.

Offline capsule workflow and automated entry follow-up (2026-11-03): checkpoint/capture/exact lookup and bounded story-skip/fixed test-level startup operations are implemented and offline validated. Capture-path correction passes a controlled fixture. Strict offline review finds the preserved Session A capsule is not replay-ready due missing S.A.M. fingerprint, and no trustworthy migration source exists. Both MCP permissions are restored and verified disabled after server reload.

New authorization preflight (before Session 1): Release `build-codex-master-steam-p3b` executable existed (SHA-256 `0691391F0360755F44EF7479136B125193E76068A0DA3DDF687CFDA8FE2EC835`); cache confirmed Steamworks ON, BARONY_SUPER_MULTIPLAYER ON (15 slots/14 remote clients), EOS/PlayFab OFF; licensed `lang/en.txt` existed in the approved Steam data directory. MCP reload discovered all 21 tools including checkpoint/capture; temporary game-control gates were confirmed, then removed. Re-reload/status confirmed game control/execution disabled, no active session/jobs/process. Session 1 live results are below.

Previous five-launch live result: the original Session A capsule remains preserved and incompatible due missing fingerprint; Session B restore failed before UI_READY. That history is superseded only for the new, separately recorded capsule below.

## New authorized Session 1 - fresh capsule recording (1/2)

- Owner confirmed Windows desktop availability before launch. Session used the exact `build-codex-master-steam-p3b` Release build and approved licensed data directory; Steamworks ON, BARONY_SUPER_MULTIPLAYER ON (15 slots/14 remote clients), EOS/PlayFab OFF. Prelaunch SHA-256: executable `0691391F0360755F44EF7479136B125193E76068A0DA3DDF687CFDA8FE2EC835`; licensed `lang/en.txt` marker `153EF608CAAFEA9226DB4E006AD8D778BFE675CF006227EFE0FB5C5CAC551F40`.
- Owned session `bc6abf94-88ca-4469-97ae-3f0855182bcd`, PID 2648, reached genuine UI_READY. Fresh state before input had positive SDL keyboard/input focus and native foreground match; single-player `start.lmp`, local slot 0 alive, HP 40/MP 20, networking disabled.
- Checkpoint `session1_20261103_1620` creation PASS at tick 1211. A safe uppercase W tap was accepted and subsequently consumed as two validated action events (key down/up); later fresh telemetry showed x=88 to x=99.206381725.
- MCP capture response PASS (`captured=true`), exact artifact `root0/mcp-game/bc6abf94-88ca-4469-97ae-3f0855182bcd/bug-capsules/session1_20261103_1620/manifest.json`. Exact lookup and independent inspect agreed. Required components nonempty; action stream valid, 2 consumed events, session ID and build `v5.0.2` match, ticks 1211/3303. Canonical S.A.M fingerprint present/valid (0 mods); static restore preflight PASS; `complete_replay_capsule=true`, `replay_ready=true`. `native_restore_validated=false` until Session 2 actual restore.
- Cleanup PASS: released keyboard/mouse with zero held inputs; stopped owned process (`process_alive=false`); restored both configs to identical flags-free defaults, reloaded MCP and verified game control/test execution disabled, no active session/jobs/process. One lowercase-key schema rejection was blocked before dispatch; the valid uppercase W tap passed. No manual interaction was needed.
- Session 2 gate: recheck executable and licensed data hashes, same data root, unchanged mod/config inputs, and strict native exact S.A.M. comparison. If compatibility or restoration fails, stop and do not retry. Session 2 is launch 2/2 maximum.

| ID | Check | Status | Evidence / exact proof |
| --- | --- | --- | --- |
| S1 | MCP defaults disabled between supervised sessions | PASS | Current preflight temporarily enabled only the two game-control gates, reloaded and verified the tools/status, then restored identical flags-free configs, reloaded, and verified `game_control.enabled=false`, `developer_authorized=false`, `test_execution.enabled=false`, no active session/jobs/process. |
| S2 | Safe build selection | PASS | `build-codex-master-steam-p3b` CMake cache: `STEAMWORKS=ON`, `BARONY_SUPER_MULTIPLAYER=ON` (15 slots), `EOS=OFF`, `PLAYFAB=OFF`; selected Release executable reached `UI_READY`; licensed `lang/en.txt` marker verified. Runtime reported Steam unavailable/offline; no Steam multiplayer started. |
| S3 | Async startup and UI_READY | PASS | Session 1 reached UI_READY within 180s. Session A startup call exceeded MCP client 30s request timeout, but status and fresh state verified the same owned process reached UI_READY in the authorized startup window. |
| S4 | Owned process cleanup | PASS | Sessions 1-3 timeout cleanup and Session A manual owned-process stop verified process absent. Session A release-all returned true with zero held inputs. Session B had already exited before restore-failure inspection; owned-session status/process check confirmed absence, and release-input was rejected because it was no longer running. |
| S5 | Fresh positive focus | PASS | Fresh state sample reported age 0ms, `ui_ready=true`, SDL keyboard/input focus true, native foreground available+match true, SDL window ID 2. |
| S6 | Focus-loss input rejection live | NOT TESTED | Session 2 recorded genuine focus loss, but no input was attempted while focus was false. Do not infer rejection. |
| S7 | Focus recovery live | PASS | Session 2 focus history recorded actual `SDL_WINDOWEVENT_FOCUS_LOST` at frame 263 and `SDL_WINDOWEVENT_FOCUS_GAINED` at frame 287; a later fresh sample confirmed SDL and native foreground focus true. This does not pass S6. |
| K1 | Keyboard accepted and consumed live | NOT TESTED | No live session; tests validate mocked command/control paths only. |
| K2 | Keyboard visibly affects UI | NOT TESTED | No before/after live UI state or screenshot. |
| M1 | Mouse move accepted and consumed live | PASS | Screenshot `root0/mcp-game/7fba2f0d-decb-4f22-a3b5-d26325ef1562/evidence/run-1793662449-1/screenshots/tick_000000001743_computer_use.png`; screenshot-mode 640,360 mapped to logical 640,360; `automation.jsonl` records EVENT_QUEUED and `motion_consumed`/EVENT_CONSUMED_BY_GAME_INPUT at tick 3613. |
| M2 | Mouse click/down/up consumed; no held buttons | PASS | One bounded left click at screenshot (1192,674); automation evidence records consumed `button_down_consumed` and `button_up_consumed`; subsequent fresh state reports no held mouse buttons; release-all returned released=true, released_count=0. |
| M3 | Mouse visibly affects menu/UI | PASS | Following click, live `ui_state` changed from `MAIN_MENU.STORY_TEXT_BOX` to `MAIN_MENU.BACK` (tick 5453 after input tick 5438); screenshot at tick 6607 shows the story scene advanced. This proves a visible story/menu UI response, not gameplay effect. |
| M4 | Screenshot-to-window coordinate mapping | PASS | MCP-captured screenshot is 1280×720; live logical and drawable window sizes are both 1280×720; caller-supplied full-frame viewport maps tested screenshot positions 640,360 and 1192,674 to identical SDL logical coordinates; runtime accepted and consumed. Only this 1:1 geometry tested. |
| T0 | Versioned fresh menu/session telemetry | PASS | Session 1 returned `gameplay_state_version=1`, matching session ID, `UI_READY`, `fresh=true`, frame/tick/monotonic sample, and explicit null/unavailable map/player/health for the non-gameplay UI context. |
| T1 | Versioned fresh player/map/health MCP telemetry | PASS | Session 2 live fresh gameplay snapshot at tick 558/frame 923, map `start.lmp`, level 0, local slot 0 alive at x=88/y=136, authored layer/playable floor 0, HP 40/MP 20, no unavailable fields. Screenshot `root0/mcp-game/97bccb01-ccde-451a-a9ce-f0084b38d281/evidence/run-1793666668-1/screenshots/tick_000000000105_computer_use.png` shows LVL1 Barbarian with 40 HP/20 MP. Sample session ID matches owned session; fresh focus true. Position/map identity are runtime telemetry values, not visually decoded from the screenshot. |
| R0 | Separate MCP action-stream schema and recorder | PASS | Version-1 strict codec, bounded sequence-assigning recorder, and native record → serialize → deserialize → cursor equivalence test pass. The round-trip preserves key/mouse sequence, payload, geometry and frame scheduling. Game-thread hooks record allowlisted MCP keyboard events at SDL consume and owned MCP mouse events at consume. Release `barony` target builds. Not live-tested and does not establish SDL dispatch or gameplay replay. |
| R1 | Bug Capsule action-stream persistence | PASS | Optional `mcp_actions.json` save/load added; legacy capsules without the file remain valid. CTest `automatia_bug_capsule` round-trip and optional-absence checks pass. Does not provide replay execution. |
| R2 | Side-effect-free action playback cursor | PASS | Release CTest `automatia_replay` verifies recorded sequence, same-frame interleaving, frame scheduling, focus-loss cancellation, geometry rejection, and missed-frame rejection. This cursor does not dispatch input to Barony. |
| R3 | Owned-session runtime action dispatcher and replay outcome comparison | PARTIAL / BLOCKED | Session A's stream records consumed W key-down/up and live telemetry observed X move from 88 to 99.206381725. Session B failed native restore preflight at the logged S.A.M. fingerprint mismatch before UI_READY. Replay dispatch/consumption and comparison NOT TESTED. |
| R4 | Bug Capsule generated from AI testcase | NOT TESTED | No live AI testcase, capsule artifact or replay comparison created. |
| F1 | Integrated observe-decide-act-confirm-record-replay flow | NOT TESTED | No Phase 3F scenario ran. Session B failed before gameplay; no replay pass prerequisite. |
| O1 | No unauthorized actions / cleanup | PASS | Five actual launches total, zero remaining. No multiplayer/LAN/VR, unrelated external input, or real-save mutation. Session B process absent. Both config files restored locally to flags-free defaults; test execution was never enabled. Dirty worktree preserved; no prohibited git operation. |
| P1 | Focused gameplay-control tests | PASS | Final `python -B tests/automatia_game_control_tests.py`: 54 passed, including corrected session-root capsule response lookup and path-confinement cases. Mocked process only. |
| P2 | MCP compatibility tests | PASS | `python -B tests/automatia_mcp_tests.py`: 32 passed, 1 skipped because Windows symlink creation privilege is unavailable, exit 0. |
| P3 | Controlled-execution lifecycle tests | PASS | `python -B tests/automatia_mcp_execution_tests.py`: 20 passed, exit 0. All game startup/control cases use mocks, not a real game process. |
| P4 | Native AutomatiaUI tests | PASS | Built `automatia_ui_tests` target in isolated Release build, executed `build-codex-master-steam-p3b\Release\automatia_ui_tests.exe`, exit 0, no output. |
| P5 | JCode MCP integration | PASS | Active JCode Automatia server reloaded and `automatia_status`, `automatia_get_game_state`, `automatia_capture_screen`, `automatia_send_mouse_input`, and `automatia_release_input` were called through the active connection. |
| P6 | Worktree preservation | PASS | Automatia status observed 197 dirty entries. Existing dirty work was preserved; no reset/clean/stash/checkout/commit/push performed. Additive bridge, tests and documentation edits made. Both MCP configs and live server remain default-disabled. |
| P7 | Safe capsule replay bridge gating | PASS | Mock bridge tests verify discovered artifact confinement, exact `START CAPSULE REPLAY`, complete required components + MCP action stream, network/VR rejection and raw-stream non-disclosure. No live replay claim. |
| P8 | Session-scoped checkpoint/capture tools | PARTIAL | Session A checkpoint succeeded at tick 1110 and Barony's capture command succeeded. The capture MCP method then rejected its own result because it expected the capsule beneath `evidence/` and resolved the runtime's relative path from the server CWD. Root-path handling was fixed offline and regressions pass; the live tool response itself remains a confirmed failure. |
| P9 | Exact owned-session capsule identifier | PASS (artifact inspection), PARTIAL (exact lookup tool) | Read-only `automatia_inspect_capsule` verified the exact artifact `root0/mcp-game/8d5c8349-31ce-4cb0-920c-617daada4809/bug-capsules/sessionA_20261103_0411/manifest.json`. The old live `automatia_find_session_capsule` call failed on the same incorrect `/evidence/` path. Corrected source and exact-path regression passed offline; updated live exact lookup was not rerun. |
| P10 | Capsule completeness and action-stream verification before replay | FAIL under strict offline validator | Required files and two-event stream are present and structurally valid, but checkpoint lacks canonical `world.sam_fingerprint`; static restore preflight false, `complete_replay_capsule=false`, `replay_ready=false`. Earlier live `true` was from the less strict validator and is superseded. |
| P11 | Early checkpoint procedure under active timeout | PASS (documented) | MCP operator docs now direct checkpoint immediately after genuine UI_READY/focus and single-player map confirmation, followed by brief bounded input and capture in the first few minutes of the 600-second active window. |
| P12 | Focused capsule workflow regressions | PASS | Earlier validation: `automatia_game_control_tests.py` 54 passed; MCP 29 passed / 1 Windows symlink-privilege skip; execution 11 passed. New entry-operation coverage is recorded under P15. |
| P13 | Release build and native acceptance | PASS | Rebuild `cmake --build build-codex-master-steam-p3b --target barony automatia_ui_tests --config Release --parallel 4`: exit 0. Focused CTest `automatia_ui`, `automatia_replay`, `automatia_bug_capsule`: PASS 3/3. First build surfaced missing direct include, fixed before successful rebuild. |
| P14 | Bounded story skip and isolated local test-level entry | PARTIAL | Isolated test-level entry live-verified through same-session status/state: UI_READY, start.lmp, alive local player, HP 40/MP 20, single-player, network disabled. Story skip was not applicable to fixed quickstart and remains NOT TESTED live. |
| P15 | Offline regression tests | PASS | MCP tests: 32 passed, 1 Windows symlink-privilege skip; controlled execution: 20 passed; after the path fix, game-control/capsule suite: 54 passed. |
| P16 | Session A recording and capsule inspection | PASS with capture-wrapper defect | Checkpoint armed and capsule runtime capture wrote the files. Live inspect verified replay_ready with 2 consumed W events. Capture wrapper returned an artifact-not-found error, now fixed offline. Mouse motion was queued but not consumed; focus-loss rejection remains NOT TESTED. |
| P17 | Session B native restore and same-build replay | FAIL at restore preflight; replay NOT TESTED | Session `58951f10-5619-4914-8290-8db23e13bfa5` did not reach UI_READY. Preserved stdout lines 470-490 reports the persistent-world snapshot S.A.M. fingerprint mismatch. Offline source review confirmed capsule checkpoints bypassed the map-scoped serializer where the fingerprint was stamped, so `checkpoint.world.sam_fingerprint` was missing. A narrow checkpoint-stamping fix and strict native stamp/validation tests were added; Release build PASS and focused CTest PASS 3/3. No event delivery, consumption, state comparison, or Phase 3F occurred. No retry authorized. |
| P18 | Strict replay readiness and native static restore preflight | PASS offline | Native restore preflight is shared with capsule loading and validates canonical S.A.M. fingerprint, checkpoint/world/manifest, RNG/player, character identity and logical replay. Release build succeeded; focused `automatia_bug_capsule`, `automatia_replay`, `automatia_ui` CTests passed 3/3. No graphical restore claim. |
| P19 | MCP capture-path resolution and exact lookup | PASS controlled fixture offline | Mocked MCP capture runtime response resolves relative path against the owned session CWD and returns the exact `root0/mcp-game/<session>/bug-capsules/<name>/manifest.json`; exact lookup and ownership remain enforced. Actual Session A live MCP response remains FAIL pending new authorization. |
| P20 | Permission revocation and process cleanup | PASS read-only verification | Both MCP configs identical/flags-free; server reloaded and `automatia_status` confirmed game control/execution disabled, no active session/jobs/process launch. Previously owned PIDs absent and no Barony process found. |
| P21 | New Session 1 checkpoint and capture acceptance | PASS | Checkpoint tick 1211; MCP capture response PASS; exact artifact path verified; all required files nonempty; canonical S.A.M. fingerprint present (0 mods); static restore preflight PASS; 2 consumed W events; `replay_ready=true`. Native restore remains unverified pending Session 2. |
| P22 | Session 1 movement effect and cleanup | PASS | Telemetry changed local player x=88 to 99.206381725 after consumed W down/up. `automatia_release_input` returned true with zero held keys/buttons; owned PID 2648 stopped; MCP permissions disabled and verified after reload. |

## Authorization and live-session ledger

- Owner authorization: original maximum four supervised local sessions; on 2026-11-03 04:05Z owner superseded conditional Session 4 and approved up to two more, maximum five actual launches. Exact approved Release build/data and 180s startup/600s active bounds applied. Sessions 1-3 preceded the new authorization; Session A was launch 4 and Session B launch 5. Zero launches remain.
- New authorization: owner approved at most two additional supervised local launches on 2026-11-03 16:12Z, one fresh recording and one conditional same-build replay/Phase 3F. Session 1 below used 1/2. Do not exceed two or retry.
- New Session 1: owned ID `bc6abf94-88ca-4469-97ae-3f0855182bcd`, PID 2648, fixed `start.lmp` local quickstart. Captured capsule `session1_20261103_1620` at checkpoint tick 1211; consumed W key-down/up; observed X movement; MCP capture response and strict static readiness passed. Exact capsule and full validators are described above. Cleanup/revocation passed. Session 2 is authorized only for this exact capsule and same build/data/configuration, and only if native exact S.A.M. restore proceeds; no retry if it fails.
- Session 3/4 (approved retry, consumed): owned session `0564cd70-b56c-4b99-a65d-aab45f668d28`, PID 24580, ended TIMEOUT. Menu navigation failed to reach verified gameplay. No checkpoint, capture, capsule or replay-ready stream. Process absent; inputs released; both MCP configs restored/default-disabled.
- New Session A: `8d5c8349-31ce-4cb0-920c-617daada4809`, PID 16744, owned Release build, evidence `root0/mcp-game/8d5c8349-31ce-4cb0-920c-617daada4809`. Fixed test-level operation reached verified single-player `start.lmp`; checkpoint at tick 1110; W down/up consumed; telemetry showed position change; capture wrote a capsule. Exact capsule path: `root0/mcp-game/8d5c8349-31ce-4cb0-920c-617daada4809/bug-capsules/sessionA_20261103_0411/manifest.json`. MCP inspect verified `replay_ready=true`, 2 consumed events. Capture response assembly failed due a relative path/root mismatch; source fix and 54-test regression suite passed offline.
- Session B (final launch 5/5): owned session `58951f10-5619-4914-8290-8db23e13bfa5`, PID 22060, exact Session A capsule and same Release build. Restore stopped before game start on S.A.M. fingerprint mismatch. Process absent, no replay delivery/consumption, no Phase 3F, and no further launch authorized.
- After Session 3 timeout, both MCP configs were restored to baseline and reloaded; status confirmed game-control and test-execution disabled/unauthorized and no active process.
- Final statuses: Phase 3C.1 M1-M4 PASS; S7 PASS; S6 NOT TESTED. T1 PASS. Test-level entry live PASS; story-skip live NOT TESTED. Session A checkpoint and capsule inspection PASS with live capture-wrapper response failure. Session B restore preflight FAIL on S.A.M. fingerprint mismatch; native restore completion, replay delivery/consumption and comparison NOT TESTED. Phase 3F NOT TESTED. Budget 5/5 exhausted.

## Required proof separation

- MCP accepted: active JCode session successfully invoked status, game-state, screenshot, mouse input and release tools. Session 2 also verified live gameplay telemetry.
- SDL/game event consumed: session 1 `automation.jsonl` records mouse motion and click down/up consumed. No session 2 test action was recorded.
- UI/game action observed: story/menu UI state changed after click in session 1; no gameplay action was attempted.
- Deterministically replayed: NOT TESTED; no capsule/action stream was captured, and runtime dispatch has no live verification.

## Authorization gate

Phase 3C.1 live checks require explicit owner approval for exact session count, build/data, inputs, manual focus changes, and bounded timeouts under the master plan. Until approval, live criteria remain NOT TESTED/BLOCKED; no surrogate test upgrades them.

## Superseding native-restoration status, 2026-11-09

Bounded runtime-graph capture now includes core map geometry and can reconstruct that geometry into an isolated candidate map. Focused tests validate captured geometry, floor association, canonical ordering, bounds, malformed/truncated input rejection, and failure isolation. This does not constitute a complete candidate-world restore, activation, or equivalent post-simulation state. Player state, full object ownership, all canonical state, RNG restoration, full initialization, and external-write containment remain unverified. Keep native full-state capability at 0 and normal replay blocked. No launch was performed. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding integrated candidate round-trip, 2026-11-12

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Single payload: core map geometry + registered Entity/Item graph | PASS, bounded candidate | Production runtime capture and `CandidateMap::restoreRuntimeGraph()` exercised together. |
| Entity/item identity and relationships | PASS, bounded fixture | Exact runtime UIDs, allocator cursors, ages, parent/child links, inventory owner/NPC references, map/list/registry ownership verified. Fixture age advances 579→580. |
| Canonical category comparison | PASS, bounded fixture only | ENTITIES, INVENTORY, PLAYABLE_Z hashes match captured fixture. Not whole-world or post-activation equivalence. |
| Candidate failure/destruction isolation | PASS, tested paths | Invalid binding identity is rejected; no partial candidate is published; source fixture/active-world observables remain unchanged. |
| Player state and binding | PARTIAL / NOT FULLY VERIFIED | Production capture reads matching global Player entries. Candidate resolves exact UID to a real reconstructed Entity and stores a binding projection. Positive test uses a controlled binding payload, not a constructed/restored production `Player` object; full Player/Stat/equipment/hotbar restoration is missing. |
| Native deterministic restoration capability | 0 / NOT SUPPORTED | Full-world contract and startup initialization/post-update equivalence are absent; MCP gate remains fail-closed. |
| Phase 3E | FAIL | No live replay acceptance. Phase 3F/S6 NOT TESTED. |

Windows Release `barony` build succeeded. Focused Release CTest subset passed 4/4; evaluator 24/24; new-reference fail-closed gate regressions 8/8. Executable SHA-256: `b6373b56c9ebade8ae1ace48f35ede1f74b56054979260f4a630fac18ce4bf68`. Steamworks/15-player ON; EOS/PlayFab OFF. No game launch or permission change.

## Superseding Player restoration result, 2026-11-12

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Production Player-object restoration | BLOCKED | Detached `CandidatePlayerBinding` was removed. Nonempty `player_bindings` now fail before staging. No production Player object is assigned a candidate-owned Entity. |
| Player/Entity ownership safety | PASS for rejection path | Regression verifies active `players[]` and `Player::entity` pointers, active map, allocators, and candidate contents are unchanged when Player state is unsupported. |
| Full Player/Stat/equipment/hotbar restoration | NOT IMPLEMENTED | Requires tested candidate ownership transfer and production Player/Stat lifecycle integration. |
| Native deterministic restore capability | 0, fail-closed | No capability increase. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. |

Verification: Release build succeeded; focused CTest 4/4; evaluator 24/24; new-reference gate 8/8. Executable SHA-256 `083cc9c279b4ebe8bc13509f06b3504837664e299dd0d1f964f64ac547e47c0b`. Steamworks/15-player ON, EOS/PlayFab OFF. No Barony launch.

## Superseding candidate-owned canonical Player-state result, 2026-11-12

| Requirement | Result | Evidence / limitation |
|---|---|---|
| Existing full-runtime Player schema parsing | PASS, bounded | Production checkpoint-v2 serializer/parser reused; no competing Player serialization format. |
| Candidate Player-to-Entity/map/floor validation | PASS, bounded | Exact Entity UID, map identity, floor/layer and transform checked; no global `players[]` / `Player::entity` publication. |
| Canonical Player/inventory/equipment/hotbar projection | PASS, bounded candidate state | Hash and UID/reference validation; equipped projection Items are candidate-owned. Positive fixture uses controlled PlayerState, not an instantiated Player/Stat object. |
| Integrated category hashes | PASS, fixture only | PLAYER, INVENTORY, ENTITIES, PLAYABLE_Z match after geometry + Entity/Item candidate reconstruction. No first `gameLogic()` update. |
| Negative evidence and isolation | PASS | Missing state, bad UID, transform/floor mismatch, invalid hotbar reference and mismatched PLAYER hash reject without active-world/global allocator mutation. |
| Production Player/Stat object and ownership transfer | BLOCKED | Player lifecycle/global UI/camera references and entity destruction ownership are not integrated; runtime-only Stat/Item fields remain missing. |
| RNG/full-world restore and startup initialization | BLOCKED | Full multi-floor/world state, RNG stream state, derived initialization and post-update canonical equivalence remain unsupported. |
| Native deterministic restore capability | 0, fail-closed | Bounded canonical-state candidate success does not qualify capsules for replay. |
| Phase 3E | FAIL | No live replay acceptance; Phase 3F/S6 NOT TESTED. |

Verification: Windows Release targets built; focused CTest 4/4; evaluator 24/24; MCP bridge 31 passed/1 Windows symlink-privilege skip; execution lifecycle 21/21; game-control/prelaunch 89/89. `git diff --check` passed. Release executable SHA-256 `b0b4223d4927344b8456b5f5e56be9512b743f1cc3517be31e03c36858493964`. Steamworks/15-player ON; EOS/PlayFab OFF. No Barony process or launch.
