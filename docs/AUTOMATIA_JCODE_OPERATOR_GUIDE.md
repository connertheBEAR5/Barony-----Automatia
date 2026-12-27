# Barony Automatia Operator Guide (Windows)

## Current runtime-state schema v8 and tile-index note, 2026-11-13

Schema 8 adds validated quick-turn rotation, start tick, active state, configured direction, and speed to candidate-owned Player state, retaining earlier `Player::shootmode` and hotbar state. The production-linked fixture executes real `PlayerMovement_t::handlePlayerMovement(false)` on source and detached candidate, and also exercises actual `actFlame` behavior through the production entity scheduler. These are bounded updates, not `actPlayer()`/`gameLogic()` equivalence. `TileEntityListHandler` now keeps its 256x256 compatibility grid on the heap. A compile-time size assertion and stack-local production-handler insertion/cleanup regression pass; invalid coordinates reject before index mutation. This structurally addresses oversized stack allocation consistent with the recorded stack-overflow hazard, but does not reproduce the historical crash or attribute the follow-on access violation.

Focused native CTests passed 4/4; Player/Stat test passed 10 repeats; full safe Release CTest passed all 35 enabled tests (one runtime characterization disabled and legacy deletion target excluded for link failure); offline evaluator 24/24. Current Release SHA-256 `52f374ff022cb8fc1fc906877bdcb32426b96a4d596366705e6441ad62d453d7`; verified Steamworks/15-player ON, EOS/PlayFab OFF. Game and editor targets build. `git diff --check` passes with LF/CRLF notices. The legacy deletion-lifecycle target still fails to link with 244 unresolved externals and remains NOT RUN.

Read-only Automatia status reports native capability 0, game control disabled/unauthorized, test execution disabled/unauthorized, and no active session. Do not launch replay or bypass the gate. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. Full state and authoritative replay remain outstanding.

## Previous graph v9 map metadata note, 2026-11-13

The bounded runtime graph is schema v9 and embedded map geometry schema 3. It serializes authored room groups with the production serializer and captures/restores procedural-room metadata. The linked CandidateMap regression round-trips non-default values, rejects malformed byte-bounded group encoding before candidate mutation, and passed 10 consecutive Release runs. Full safe Release CTest passed 35 enabled tests; `playable_z_runtime_characterization` remains disabled and the legacy deletion-lifecycle target is excluded because of 242 unresolved link symbols. Offline Phase 3E evaluator 24/24, MCP execution lifecycle 21/21, `git diff --check` exit 0 with existing line-ending notices. Current Release executable SHA-256: `19f51ff0dbc909926c53824aa4ebdffb2de7fc3936a84f648269449009da41a6`; Steamworks and 15-player support ON; EOS/PlayFab OFF. No game launch.

This does not prove complete world restoration, startup initialization, or a genuine `actPlayer()`/`gameLogic()` update. Native restore capability remains 0, so despite controlled game-session authorization, unsupported deterministic replay must remain blocked by the independent fail-closed gate. Continue offline development. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Previous graph v7 and deletion-lifecycle note, 2026-11-13

Graph v7 supports explicit `actFlame` behavior reconstruction in addition to `none` and `player`; unknown live behavior fails closed. The production-linked offline regression executes actual behavior and expiry for source and reconstructed Entities. It validates movement, lifetime, tile-index membership, Entity/worldUI list cleanup, UID removal from both owning registries, and post-delete CandidateMap validation. This uncovered and fixed stale candidate UID registration in `list_RemoveNode()` by consulting the scoped owner-map registration context. Ten consecutive lifecycle runs passed. This is not a full Player update or `gameLogic()` replay. The separate registered entity-deletion lifecycle target still fails linking with 242 unresolved symbols. Native restore capability remains 0, so do not launch deterministic replay. Release executable SHA-256 at that prior checkpoint: `d11b3f371889eba923abcc6193d8a26ca267a6f774991c746e373ae5bdd4a731`; Steamworks and 15-player support ON; EOS/PlayFab OFF.

## Current graph payload note, 2026-11-13

The bounded native runtime graph schema is v6. It requires exact entity registration order, creature registration membership, and `world_ui_registered`/`world_ui_order` metadata for every Entity. Entity runtime UID remains identity, while separate validated order fields preserve the engine's entities and worldUI list traversals. Candidate reconstruction and validation check exact non-owning node/list/Entity relations. The linked regression also runs the production entity-list scheduler pass on isolated source/candidate contexts and compares canonical categories afterward, but suppresses behaviors to avoid global `actPlayer()` dependencies. It is not full startup or Player-behavior simulation. Capability 0, full-state replay gate closed; no game launch until complete support.

## Previous graph payload note, 2026-11-13
The bounded native runtime graph payload is schema v5. It requires explicit `creature_registered` and contiguous `registration_order` per Entity. Runtime UID remains identity; registration order only reconstructs the list traversal order and JSON array order is not identity. The production-linked test currently passes 1/1. It does not call `gameLogic()` or establish startup restoration, so capability remains 0 and normal deterministic replay remains blocked by the native gate.

## Latest bounded two-authored-floor candidate round-trip, 2026-11-13

Offline only: the production-linked Player/Stat CTest includes bounded real geometry, two authored floors (IDs 1 and 2), two registered Entities assigned to those floors, exact UIDs/ages, inventory, and Entity RNG streams keyed by persistent ID and runtime UID. Production capture and `CandidateMap::restoreRuntimeGraph()` produce matching PLAYER, ENTITIES, INVENTORY, and PLAYABLE_Z hashes; both Entity RNGs preserve exact state and next 64 bytes. Candidate validation now checks every registered Entity floor belongs to its map; invalid runtime floor ownership and duplicate serialized floor IDs reject. Focused Release CTest 5/5, evaluator 24/24, MCP bridge 31 pass/1 Windows symlink-privilege skip, execution 21/21, game-control 89/89, targeted MCP gates 3/3. This is not arbitrary full-floor/world startup restoration, no real simulation update, and no replay authorization. Keep native capability 0 and the MCP gate fail-closed. No Barony launch occurred. Rebuilt Release executable SHA-256: `9bcabde8904fa94e23ce457fc66bc53fc285d078634c2fb0c1918bd1ac44d497`. Steamworks/15-player ON, EOS/PlayFab OFF. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Candidate RNG identity restoration checkpoint, 2026-11-12

Offline CandidateMap restoration covers the five core named RNG streams plus Entity-owned RNG records named by persistent ID or runtime UID. Each stream is identity-resolved to the candidate-owned registered Entity and included in canonical RNG hash verification. The linked regression verifies exact state and next 64 bytes, and rejects unknown/missing identities without active-world changes. This does not publish process-global RNG state, activate a world or prove gameplay equivalence. Release SHA-256: `b5c64c5e5c9133ccd26438bd048c56841a90cc5ff858a1194c61d6f3cfcac2b6`; Steamworks and 15-player ON, EOS/PlayFab OFF. Focused native 5/5, evaluator 24/24, targeted capability gate 3/3. No game launch. Keep capability 0 and normal replay blocked until full-state/lifecycle criteria pass.

## Current production Player capture checkpoint, 2026-11-12

The production source snapshot path now fills the versioned mutable Player/Stat projection through the shared capture helper and rejects full-state capsule creation when exact Player/Stat binding or required payload is missing. The Release build hash is `47cabee2395faf050fe600a1013bc197b14f1d6910a66306794d52142ffde43e`. Focused native tests 4/4; evaluator 24/24; MCP bridge 31 pass/1 symlink privilege skip; execution 21/21; game-control 89/89. No game launch occurred. This is still partial capture/restoration: no genuine first update, full world/floor/RNG state, or startup publication has been verified. Keep native capability at 0 and both gameplay/test-execution permissions disabled. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Latest Player/Stat payload status, 2026-11-12

Schema 2 now restores a bounded mutable Stat subset and Player last position in the isolated candidate. Focused real-object regression passes. This is not complete Player state and does not authorize replay. No genuine first simulation update passed: `gameLogic()` depends on the unpublished global world/player/input context and broad script/network/timer systems. Keep native capability 0, MCP prelaunch fail-closed, and both gameplay/test-execution permissions disabled. No Barony launch occurred.

## Latest Player/Stat offline verification, 2026-11-12

The opt-in production engine harness target `automatia_player_stat_binding_tests` and CTest `automatia_player_stat_binding` run real engine code and passed for bounded candidate-owned Player/Stat binding. This is not full deterministic restoration. The older lightweight lifecycle target remains unlinked. Keep native capability 0, do not launch Barony without separate explicit authorization, and leave MCP game-control/test-execution permissions disabled.

## Player/Stat verification follow-up, 2026-11-12

Do not start deterministic replay based on detached Player/Stat staging. The actual Player lifecycle regression remains blocked at link with 241 unresolved production game/UI/global symbols, and no first-update check has passed. Native capability remains 0. Latest offline Release hash: `6309df910f585d8a08964daa04e8d322c4c88a7c16ed1f99c8d8e1e54f034337`, Steamworks/15-player ON, EOS/PlayFab OFF. No launch was made or authorized by this checkpoint. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Current Player restoration limit, 2026-11-12
Candidate restoration can stage a detached production `Player`/`Stat` and supported projected inventory/equipment/hotbar fields, but does not publish `players[]` or `stats[]`. This matters because `Entity::getStats()` reads `stats[playerIndex]`. Full Player/Stat restoration and first-update verification are not ready. The new lifecycle target currently does not link with production `player.cpp` (241 unresolved engine/UI/global symbols). Keep capability 0 and do not launch or request replay authorization based on this work.

Latest offline results: Release build passed, executable SHA-256 `a4f44b993c098da278e6f821db7217aa69ec1f5451dd12b93105c7e6e6b853d1`; focused unrelated CTests 3/3; evaluator 24/24; targeted capability/identity tests 8/8. Candidate Player runtime test is blocked at link. Steamworks/15-player ON, EOS/PlayFab OFF. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. No game launch; permissions remain disabled.

## Process-isolated restoration status, 2026-11-09

The supervised Windows MCP workflow owns each game process in a unique session directory and Job Object. Native restoration failure is a fatal startup result: input/playback are disabled, failure evidence is finalized, `FAILED` is emitted before UI_READY, and MCP terminates the owned process tree. This is a containment mechanism only. Complete deterministic native restoration remains unsupported (capability 0), so do not attempt normal Phase 3E replay or treat startup isolation as acceptance. No launch is authorized by this checkpoint; MCP configs and permissions remain unchanged/disabled.

Release SHA-256 `573acc6c8c67ed70dc6b32117b5da76f3043b5a84429e0134cf41728f5f3d457`; Steamworks/15-player ON, EOS/PlayFab OFF. Focused CTest 4/4. Python: evaluator 24/24; bridge 31 pass/1 environment skip; execution 21/21; game-control 89/89. Phase 3E FAIL; Phase 3F/S6 NOT TESTED. See `docs/AUTOMATIA_PROCESS_ISOLATED_RESTORE.md`.

## Latest offline activation result, 2026-11-09

Destination player/entity bindings are prevalidated against map-owned entity lists before activation mutates the active world and are published only after map exchange. This does not make activation atomic. Keep native deterministic capability at 0 and the replay gate disabled/fail-closed. Focused Release CTest 3/3; executable SHA-256 `1c17cf7c902756ea9f07ec982be2e5eced9a391e274f3668005042586bee82b1`; Steamworks and 15-player support ON, EOS/PlayFab OFF. No game process was launched and MCP permissions were not changed.

## Current activation-preparation status: 2026-11-09

The production map-switch path now prepares the detached destination tile index and both instances' map-reference fields, playable-floor lists, and vertical-navigation graphs before active-world mutation. Registry strings and optional shop-mask allocation are also staged. Focused Release CTests pass 3/3. This is bounded preparation only, not a safe full activation transaction.

Do not use this as permission or readiness to restore a full deterministic capsule. Player rebinding, lightmap/ambient work, audio ambience, visibility/chunk generation, and global path-map generation still occur after publication without a complete rollback guarantee. Keep native capability 0 and the normal replay prelaunch gate fail-closed. No Barony launch or MCP permission change was made.

Current Release executable SHA-256: `adc3b390fa6fbc67fafed378f881cd62028705f39c0edf11c28eda576aca6ac4`. Steamworks/15-player ON; EOS/PlayFab OFF. Python suites: evaluator 24/24; MCP bridge 31 passed/1 skipped for unavailable Windows symlink privilege; MCP execution 21/21; game-control 88/88. Final `git diff --check` passed with only autocrlf notices. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Activation publication status: 2026-11-09

World activation now prevalidates and preallocates the map-registry identity exchange and optional shop-area storage before publishing the map swap. This only narrows one allocation boundary; it is **not** a safe full activation transaction. Runtime-reference, lighting, audio, visibility/chunk, tile-index, path-map and player-binding work remains post-publication without complete rollback. Do not use this as authorization for full checkpoint restoration or normal replay. Keep native capability 0 and the MCP gate fail-closed. No Barony launch is authorized or was performed for this change.

Release focused CTest 3/3, capability gate 4/4, evaluator 24/24. Current executable SHA-256: `f6199a8393c053ac08c86aae5a5f37fa6fd4b9afa2fc69f8d387c9b50ea4212d`. Steamworks/15-player ON; EOS/PlayFab OFF. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Current detached construction checkpoint: 2026-11-09

The bounded `AutomatiaDetachedWorld::CandidateMap` API and Release isolation regression are implemented. This only stages/discards an independently owned `map_t` with real Entities/Items. It is not a registered WorldState instance, complete capsule restoration, or safe activation transaction. Native deterministic restore capability remains `0`, so the normal replay prelaunch gate must continue to reject capsules requiring full-state restoration.

Do not launch Barony for this checkpoint. Do not enable gameplay or test-execution MCP permissions. Full CTest selection: 5/5 focused native tests passed; Python prelaunch-capability regressions 4/4 and evaluator 24/24 passed. Current executable hash `0fe99f80d196860548d04a19dc679710ffecf44721e93ea2f07b9f58637e9b87`. Steamworks/15-player ON; EOS/PlayFab OFF. See `docs/AUTOMATIA_DETACHED_WORLD_CONSTRUCTION.md` for ownership and activation limitations.

## Detached-world transaction status: 2026-11-09

Do not treat checkpoint v2 preparation as world restoration. It validates the bounded graph and rejects before mutation. The isolated Entity/Item helper does not stage map geometry, all owner lists, Player state, floors, or RNG. Existing detached map loading uses shared/global state, and activation has no proven rollback boundary. Keep native capability at 0, MCP game-control/test execution disabled, and do not launch until a separate offline implementation proves staging, commit, and failure rollback. The pending-deletion guard remains mandatory.

## Current production restore-preflight checkpoint: 2026-11-09

Version-2 capsule preparation validates the bounded `engine_object_graph` before world or character staging. This catches malformed/incomplete identity and relationship records early, but does not restore the graph into the game. Even a valid graph is intentionally rejected with a whole-world-restoration-unsupported reason. Keep native capability 0 and `runtime_restore_supported:false`; do not launch or change MCP permissions. The detached-map pending-deletion guard remains strict. Full Player, ownership, multi-map, canonical, RNG and atomic commit support is still missing.

## Current native reconstruction checkpoint: 2026-11-09

The native layer now has a bounded production Entity/Item graph capture and isolated reconstruction primitive and a real-object regression. It restores exact UIDs, selected object state and age, map/floor association, parent-child links, one inventory, and allocator cursors into an empty isolated context. Focused tests compare the production ENTITIES/INVENTORY/PLAYABLE_Z category hashes for that fixture.

This is not full Bug Capsule restoration. Player/Stat and equipment/hotbar bindings, every entity type/ownership list, complete detached-world state, all canonical fields, RNG state/consumption, and full Playable-Z authored state are unsupported. Keep `runtime_restore_supported:false` and native capability 0. Do not change capability flags to make a capsule eligible. Normal deterministic replay remains blocked before process creation. Detailed limits, build identity and test results: `docs/AUTOMATIA_PHASE3E_NATIVE_ENGINE_RECONSTRUCTION_20261109.md`.

No game launch is authorized or was performed. Keep both MCP configurations disabled; do not enable gameplay or test execution. A rebuilt executable cannot be assumed compatible with existing source/reference evidence. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Full-state checkpoint readiness gate: 2026-11-08

Offline verification closeout: MCP game-control 87/87, evaluator 24/24, MCP bridge 31 passed/1 Windows symlink-permission skip, execution lifecycle 21/21, and the previously focused native Release CTests 4/4. Synthetic orchestration tests simulate the future native-capability value only inside fake-process test scopes; this does not enable production replay. Initial failures from stale test capsules were fixed in test data, not by relaxing the gate.

Do not start normal capsule replay with current capsules. The bridge now blocks checkpoint v1 before process creation for deterministic replay. V1 remains available only for the existing explicit diagnostic-restore/no-playback path. A v2-shaped checkpoint is also blocked until native full-state restore support is implemented and versioned; the present native capability is 0. This is deliberate fail-closed behavior, not a claim that runtime restoration has been fixed.

Capsule metadata distinguishes a structurally valid `static_replay_candidate`
from deterministic `replay_ready`. Treat `replay_ready` as false unless the
checkpoint schema and native full-state restore capability are both supported.

The proposed v2 schema and selected exact-runtime-UID-preservation strategy are documented in `docs/AUTOMATIA_BUG_CAPSULES.md`. Preserve canonical hashes. No code currently serializes/restores the full entity/item graph, stable relationships, ages, allocators and owner-list registration atomically. The tick579 age mismatch remains real. Z-offset origin and tick583 RNG consumer remain unresolved. A native fix changes executable identity and needs a new independent source/reference pair unless compatibility is separately proven.

No game launch is authorized. Game-control and test-execution permissions remain disabled. Phase 3E FAIL / STATE_DIVERGENCE; Phase 3F/S6 NOT TESTED.

## Restore identity investigation checkpoint: 2026-11-08

Do not launch for another replay yet. The immutable same-build source/replay comparison at tick579 `post_simulation` has a confirmed age mismatch: source entity age 580, reconstructed replay age 2. Capsule state does not contain the full runtime entity graph/per-entity ages; the constructor initializes age at zero and simulation increments it. Do not compensate by copying age to an entity matched only by list order, sprite, coordinates, or an unvalidated runtime UID.

Runtime entity UIDs and item UIDs are regenerated during reconstruction. The fixture entities currently have no persistent IDs, and item persistence uses payload/list-index equipment rebinding rather than preserved runtime item IDs. Since the canonical hash includes these IDs, keep acceptance strict. Safe correction requires explicit unique identity mapping plus map/floor/type, registration/list ownership, parent-child and inventory-reference validation; unresolved or ambiguous mapping must fail.

Five map entities have a +2.25 Z replay offset, but the saved snapshots do not isolate the stage that introduces it. RNG matches at tick579 and first diverges at tick583 (local stream bytes-read source48/replay52); the consumer is unknown. No correction or binary rebuild has been made. Frozen executable remains `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`.

Focused offline verification passed: native Release CTest 4/4; evaluator 24/24; game-control 84/84. These are not proof of full engine restore equivalence. Future session status is **BLOCKED** until a safe full-state identity contract is implemented and tested or another independent reference strategy is justified. No game launch is authorized; MCP game-control/test-execution remain disabled. Phase 3E FAIL / STATE_DIVERGENCE; Phase 3F/S6 NOT TESTED.


## Tick-579 state-divergence finding: 2026-11-08

The latest offline forensic pass found both first comparison samples are complete and semantically aligned at tick579 `post_simulation`, same map, and same frozen executable. Do not treat the matching 43 entity counts as equivalence. The canonical fields show entity runtime-ID/parent changes, entity age values 580 versus 2, and five map entities shifted +2.25 on Z. Inventory payload is equal apart from item UID/derived identity. RNG is equal at this first point; later stream states diverge. The detailed source/replay files and immutable verdict remain authoritative. No hash fields were excluded and no runtime correction was made.

The age-loss mechanism is confirmed: `Entity` construction sets `ticks=0` at `src/entity_shared.cpp:442`, and simulation increments `entity->ticks` at `src/game.cpp:23001`; capsule restoration does not preserve each entity's age. Supplemental tick578 source/candidate post_simulation samples show 579 versus 1; required tick579 shows 580 versus 2. The +2.25 Z offsets and runtime UID/parent identity changes remain unexplained. A future diagnostic needs immutable bounded samples around deserialization, detached-map load/registration, activation/player binding, and first update. The frozen binary has not been shown to produce these intermediate snapshots, and the conditional grant is not exercised. Do not launch unless the measurement path and current desktop supervision are confirmed, plus exact identity/session preflight. Normal replay is not authorized. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding live replay outcome, 2026-11-08

The one freshly authorized NORMAL replay has completed. Do not launch again under that grant. Session: `7cf6c209-d7e1-4376-9477-9482f56899a7`. Frozen executable SHA-256: `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac` (Steamworks/15-player ON, EOS/PlayFab OFF).

Native restore and readiness passed; recording room activated, UI_READY and fresh focus were positive, and the local player was living. W-down seq1 dispatched/consumed at tick829; W-up seq2 at tick831. MCP playback COMPLETE 2/2; held keys/buttons 0 and pending releases 0. All 525 required post_simulation reference samples were compared, but 525/525 canonical roots diverged from first point tick579. The authoritative verdict is FAIL / STATE_DIVERGENCE. Do not report successful playback or UI_READY as Phase 3E acceptance.

Preserve result artifact `root0/mcp-game/7cf6c209-d7e1-4376-9477-9482f56899a7/phase3e_acceptance.json` (SHA-256 `c8d099b002bdbf9f734a06ecb50b960ad3a8118d87db668f354c04cbd117dcdd`) and session manifest artifact `root0/mcp-game/7cf6c209-d7e1-4376-9477-9482f56899a7/phase3e_session_manifest.json` (SHA-256 `1e073165c417b02484a4b1b44cbd1de52674c38f81472422af6378c041cc2ae6`). Process stop and independent absence were confirmed. Both MCP configs are restored and matching; game control and test execution are disabled/unauthorized, with no session/job. Phase 3E remains FAIL; Phase 3F/S6 NOT TESTED. Any subsequent game launch requires fresh explicit authorization.

## New source-reference replay readiness, 2026-11-08

The source-only capture is complete and its authorization is exhausted. Do not replay without a separate fresh explicit approval. The frozen executable is `build-codex-master-steam-p3b/Release/barony.exe`, SHA-256 `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`; preserve it unchanged for the matching replay pair. Its reference manifest SHA-256 is `838d67867acf82b272e6fe5faa186eefac15d20968171b392aa83bb88170ec5f`, authentic timeline SHA-256 `fbdd87695a787397ec9158122647d10a9784656ff10bd2c57b769a32d768aaf1`, and room fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`.

Before any separately authorized replay, reload the active MCP connection while leaving both gameplay and test execution permissions disabled until owner approval. Supply the discovered opaque reference-manifest artifact ID and exact SHA-256. The production gate validates that reference and capsule belong to the source session, confirms all six component hashes, executable and fixture identity, exact 525-point post_simulation coverage (ticks 579–1103), complete canonical projection schema, and the source event contract. It fails before process creation on mismatch and repeats executable hashing immediately before spawn. Events are W down seq1 tick829 (source frame838) and W up seq2 tick831 (source frame839); source frame numbers are not simulation ticks. Keep the source checkpoint boundary at tick578 distinct from the first comparable post_simulation sample at tick579.

Offline tests currently verify the bridge, evaluator, native evidence, and production gate. The canonical hash timeline and reference manifest are hash-pinned; diagnostic projection sidecars are validated for schema/completeness and session path but lack per-file hash pins in the source manifest, so use them for diagnostic attribution only, not as replacements for the authoritative timeline hashes. No replay launch is authorized now. Phase 3E remains FAIL; Phase 3F/S6 NOT TESTED.

# Barony Automatia Operator Guide (Windows)

## Latest source-only capture, 2026-11-08

The single authorized source-only session is complete and its launch authorization is exhausted. Do not use it to start a replay. Session: `1bfd352c-0ba8-42f5-9f93-825be97bb597`. New capsule: `root0/mcp-game/1bfd352c-0ba8-42f5-9f93-825be97bb597/bug-capsules/phase3e_source_20261108_1725_a91c/manifest.json`. Its static capsule inspection reports `replay_ready=true`; this is not a native restore result or Phase 3E acceptance verdict.

Frozen Release executable SHA-256: `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac` (rechecked after recording). Preserve that exact binary for any future source/replay pair, with Steamworks and 15-player support ON, EOS/PlayFab OFF. Room fixture SHA-256: `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`.

Source capsule checkpoint is tick578. Recorded W-down seq1 at logical tick829/source frame838, consumed via SDL_PollEvent; W-up seq2 at logical tick831/source frame839, consumed at runtime input-safety boundary. Capture boundary tick1103. Never treat source frames as simulation ticks. Reference timeline is `root0/mcp-game/1bfd352c-0ba8-42f5-9f93-825be97bb597/evidence/run-1794158738-1/timeline.jsonl`, SHA-256 `fbdd87695a787397ec9158122647d10a9784656ff10bd2c57b769a32d768aaf1`; it covers 525/525 mandatory post_simulation points at ticks579–1103 with complete v1 projections. Reference manifest is `root0/mcp-game/1bfd352c-0ba8-42f5-9f93-825be97bb597/reference/manifest.json`, SHA-256 `838d67867acf82b272e6fe5faa186eefac15d20968171b392aa83bb88170ec5f`. Keep checkpoint_boundary 578 distinct from first comparable post_simulation tick579.

Before proposing any later replay, verify that production `GameSessions.start()` and the single authoritative Phase 3E evaluator explicitly load and validate this new session-scoped manifest, timeline, executable pin, capsule components and fixture. Do not assume the old hard-coded historical reference gate automatically covers a new capsule. Require a separate fresh replay authorization. After the source session, input was clean and the owned process was stopped; tasklist found no Barony process. Both MCP configs were restored, byte-identical and disabled; reloaded status showed all permissions disabled/unauthorized and no owned job/session. Phase 3E remains FAIL; Phase 3F/S6 NOT TESTED.

## Canonical evidence and fresh source recording readiness, 2026-11-08

Evidence state files include an additional bounded `canonical_diagnostics` object, schema version 1. It explains (but does not replace) the unchanged canonical hash: entity transform/velocity/identity/parent/skills/flags/text digest; item identity/type/status/count/appearance/coordinates/identified state; Playable-Z features and entity floor/layer association; and exact named RNG seed/buffer/index data. Runtime IDs are retained according to current canonical identity/order rules. Diagnostic output is capped at 128 entities, 128 items, 32 RNG streams, 512 Playable-Z features, and 128-byte identities. Check `complete`, `truncated`, and omitted counts before attributing a mismatch. Never compare incomplete field projections as if they were a complete explanation; never use projections to override authoritative hashes.

For source/replay comparison, do not pair source `checkpoint_boundary` with replay `checkpoint_restore`. The former occurs in an already-running populated world; the latter is captured after restore validation/binding but before first simulation. The first intended common state is the exact same logical tick and `post_simulation` phase after the first `gameLogic()` update and world/entity activation. Do not shift ticks or infer equality from entity counts.

Current Release executable SHA-256: `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`; Steamworks and 15-player support ON; EOS/PlayFab OFF. The historical reference is pinned to `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`; the production identity gate must reject it for this executable. Do not rewrite the manifest or use an older defective build.

Offline status is **READY TO REQUEST ONE SUPERVISED SOURCE-ONLY RECORDING**, not replay-ready. Before that session, freeze and verify the intended Release executable/configuration, then independently record ordinary single-player source gameplay under a separate grant. Capture the source timeline and complete canonical diagnostics at explicitly declared phase/tick points, including the post-simulation point after world/entity activation; preserve sequence IDs and logical event ticks separately from source frame indices. Produce a new capsule and reference manifest with independent provenance and hashes for executable, capsule components, room fixture, and source timeline. Reject the acquisition as unusable if any required diagnostic projection is incomplete, malformed, or phase-misaligned. Verify the reference came from the source session and not a candidate replay. Keep the old capsule/reference/result untouched. A later replay is a distinct operation, requires another fresh authorization, and must use the same frozen executable without rebuild. The current task launched nothing; historical Phase 3E remains FAIL, Phase 3F/S6 NOT TESTED.

## Superseding Phase 3E phase audit, 2026-11-08: BLOCKED

The source `checkpoint_boundary` is recorded while arming from an already-running populated world before the next `gameLogic()`. Capsule restore is sampled after restoration validation and player/map binding but before the first post-restore `gameLogic()`; that phase is now named `checkpoint_restore`. `post_simulation` is captured at the end of `gameLogic()` before the outer tick increment. These phase identities must not be interchanged or shifted.

At tick1124, preserved source checkpoint-boundary evidence lists 43 entities; restore-stage candidate evidence lists one registered player entity; the candidate's following same-tick post-simulation sample lists 43. The lifecycle mismatch explains the restore-time count difference but does not prove equivalent full state at post-simulation. All 515 historical reference comparisons diverged. Persisted projections lack the full entity/item canonical fields and complete RNG state needed to attribute every difference. Do not weaken canonical comparisons or infer root cause from equal entity counts.

Reference executable pin: `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`. Current rebuilt Release candidate: `ac9ed1a4fcb9ecf0cd6b0910099333167feabd14971412cb62b9735cf5bafc8c`. No proven cross-build compatibility contract exists and the production identity gate blocks this pair. Preserve original reference and historical result. A new independent source-recording/replay pair is needed after phase/state capture is settled, using one frozen executable and separate provenance.

Offline verification: focused Release CTest 1/1; evaluator 24/24; focused identity gate 6/6; MCP bridge 31 PASS/1 platform SKIP; execution lifecycle 21/21; prior full game-control suite 78/78. Build targets `barony` and `automatia_evidence_tests` succeeded. Steamworks/15-player ON, EOS/PlayFab OFF. Both MCP configurations match and remain disabled; no owned process/session/job. **No game launch occurred.** Phase 3E remains FAIL; Phase 3F and S6 remain NOT TESTED.

## Current Phase 3E offline disposition, 2026-11-08: BLOCKED

No new Barony launch is authorized. Keep both MCP configurations aligned and disabled. The current Release candidate SHA-256 is `ba5803d32b857bd8e3fd01d46031c7504ec5bacfc6833c3c450f91e483685f2f`; the preserved reference coverage manifest pins `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`. The production MCP start path now rejects the mismatch before process creation, verifies pinned capsule/reference provenance, and re-hashes immediately before spawn. Do not edit the pin or use an older executable to get past this gate.

The preserved normal replay remains a historical **FAIL**: native restore PASS, playback COMPLETE with 2/2 inputs, but all 515/515 reference state comparisons diverged. At tick1124 `checkpoint_boundary`, the reference state projection contains 43 entities while the candidate restore boundary contains one player entity; the candidate's subsequent `post_simulation` sample at tick1124 contains 43 entities but its runtime UIDs begin at 2 versus source UID1. The checkpoint was recorded during an already-running game and restore sampled immediately after restore validation, before another simulation frame. The same phase label therefore did not encode equivalent lifecycle contents. Later mismatches include ENTITIES, INVENTORY and PLAYABLE_Z at all points and RNG at 289 points. Full inventory/entity hash inputs are not preserved in the projection, so exact downstream cause remains open. Do not weaken state comparison or infer that the UID difference is harmless.

The earlier apparent telemetry contradiction is explained by mode-specific fields. `native_restore_status`, `action_stream_present`, and `capsule_identity` describe diagnostic restore mode. A normal replay reports `action_stream_status=NORMAL_REPLAY_MODE`; queue-active false after terminal means no pending/active queue at that instant. The preserved terminal snapshot is fresh and belongs to the same session as the replay.

Current readiness: **BLOCKED** pending investigation of stable checkpoint entity hydration, runtime UID ordering, and inventory state, plus a valid independent reference strategy for the intended build. Offline checks passed: evaluator 23/23, production identity gate 6/6, game-control 78/78, MCP bridge 31 PASS / 1 Windows symlink-privilege SKIP, execution lifecycle 21/21, Python compilation, and `git diff --check`. Any new source reference must come from a separately supervised ordinary gameplay acquisition, with independent provenance and a later distinct replay attempt. Preserve the original capsule, source reference, result artifact, and all prior records. Native diagnostic restore remains LIVE PASS; Phase 3E remains FAIL; Phase 3F and S6 remain NOT TESTED. No launch authorization is active or requested.

## Latest authorized normal replay result, 2026-11-08

The one-launch authorization was used for session `c3dc9407-c1c0-4a66-b9f2-fa3cc42e9990` with approved executable SHA-256 `ae64d0926fae78669c5f8636070a0ac8e51f1b65c1f4c901cfd76f3c979bb872`. Do not relaunch: authorization is exhausted. Native restore and readiness succeeded; room active, UI_READY/fresh focus, living local player. W-down seq1 dispatched/consumed at 1396 and W-up seq2 at 1397. MCP terminal COMPLETE (2/2 dispatch, 2/2 consumption) with zero held/pending releases.

The evaluator result is **FAIL**, not PASS: `EXECUTABLE_IDENTITY_MISMATCH` and `STATE_DIVERGENCE`. All 515 required reference points diverged, starting at checkpoint boundary tick1124 and ending at post-simulation tick1637. The approved candidate hash is `ae64…`; the pinned reference coverage manifest expects `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`. The preflight missed comparing these hashes, which should have blocked launch. Preserve the exact evidence and reference. Do not edit the pin, regenerate the source timeline, or retry under the spent grant.

Authoritative result: `root0/mcp-game/c3dc9407-c1c0-4a66-b9f2-fa3cc42e9990/phase3e_acceptance.json`, SHA-256 `c374ace863f36743a06598f1e4abda9c500b4fae7740a87b58127b81fd8c4cd4`. Manifest SHA-256 `c122e339190b9bc43013dbe9dbc7bf5fa70ab51458f1ccce21f551304e96e203`. Stop receipt confirms STOPPED/process absent (exit code1); independent Windows query found no `barony.exe`. MCP configs are restored identical; after active reload, game-control/test-execution enabled and authorized are all false, with no owned session/job. A sampled game-state command disagreed with automation evidence about restore/action queue flags. Retain this inconsistency for offline investigation. Phase 3E remains FAIL; Phase 3F/S6 remain NOT TESTED.

## Fresh normal replay preflight result, 2026-11-08

Preflight is **READY to request fresh authorization**, not to launch immediately. The current Release executable hash is `ae64d0926fae78669c5f8636070a0ac8e51f1b65c1f4c901cfd76f3c979bb872`; compatibility cache remains Steamworks ON, 15-player support ON, EOS/PlayFab OFF. The configured licensed Steam data directory exists.

The exact preserved capsule passed read-only inspection (`replay_ready=true`), and all six original component hashes match the preserved observation. The room fixture matches `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`; authentic independent reference timeline matches `8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8` with 515 required points. Original event schedule remains checkpoint1124, W-down seq1 tick1396/frame1580, W-up seq2 tick1397/frame1582, capture1637. Source frame indices are not simulation ticks.

The active MCP bridge was reloaded from the workspace configuration with current evidence/finalization fixes. Its read-only status reports game control disabled/unauthorized, no active session, test execution disabled/unauthorized, zero active jobs, and no process launched. Both MCP configs match; Windows process check found no `barony.exe`. For any separately authorized request, pass only `startup_timeout_seconds=180` and `active_session_timeout_seconds=600`; omit legacy `timeout_seconds` and null optionals.

Missing Release test executables were rebuilt as 26 test targets only. Full Release CTest now reports 34 PASS, 1 DISABLED, 0 FAIL. The disabled test is explicitly labeled interactive and invokes Barony; it was not run. Python checks: evaluator 20/20, game-control 72/72, MCP bridge 32 PASS/1 platform SKIP, execution lifecycle 21/21. No game was launched; no permission was enabled. Current preflight permits asking for fresh one-run authorization but does not imply acceptance. Historical playback FAILED and evaluator INCOMPLETE remain immutable; Phase3E FAIL; Phase3F/S6 NOT TESTED.

## Offline replay finalization fixes, 2026-11-08

The bridge now resolves native replay artifacts only from the unique contained `run-*` directory produced beneath the current owned session root, validating run identity and action-stream ownership. Do not copy artifacts from another session or manually fabricate missing native files. Final playback accounting occurs at one bounded SDL event-poll drain boundary after the poll and before simulation updates. Events retain their recorded logical ticks; missed ticks are not shifted. An outstanding acknowledgment, held input, or pending release remains a failure at the required boundary.

The native playback terminal stdout record is now an object. The evaluator retains malformed stdout lines as bounded diagnostic evidence while parsing other complete records, and records an explicit incomplete-evidence reason. An observed playback FAILED/CANCELLED is authoritative FAIL even if other evidence is missing. Later telemetry does not revise a committed terminal. The prior session verdict must remain untouched.

Offline checks on 2026-11-08: Release build PASS; focused UI CTest 1/1; evaluator 20/20; game-control 72/72; MCP bridge 32 PASS/1 platform SKIP; execution lifecycle 21/21; `git diff --check` PASS. Binary SHA-256 `ae64d0926fae78669c5f8636070a0ac8e51f1b65c1f4c901cfd76f3c979bb872`; Steamworks/15-player ON, EOS/PlayFab OFF. The full CTest limitation remains 8 PASS, 26 Not Run, 1 disabled (exit 8). No game launch occurred; process query found none; MCP configs remain identical and disabled by default.

These fixes do not constitute live verification. Native diagnostic restore remains LIVE PASS. Historical normal replay terminal remains FAILED and its one stored evaluator result remains INCOMPLETE. Phase 3E remains FAIL; Phase 3F/S6 remain NOT TESTED. There is no launch authorization. A future replay requires fresh explicit supervised authorization after reviewing the changed binary and current preflight.

## Latest authorized normal replay outcome, 2026-11-08

Exactly one normal replay was run under single-launch authorization. Do not relaunch: that authorization is exhausted and no new launch is authorized. The approved executable hash was `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`. Native runner restore passed, the recording room activated, UI_READY/fresh focus and a living player were observed. W-down seq1 was dispatched and consumed at logical tick1396; W-up seq2 at tick1397. Source frame IDs 1580/1582 are not simulation ticks.

Do not call the replay accepted. MCP playback terminal was FAILED at tick1397 with consumed count 1 of 2 and pending_release 1 at terminal time. Later passive telemetry confirmed both SDL consumption records and no held keys, but does not convert the terminal result. The integrated evaluator returned the sole authoritative `INCOMPLETE` result because it searched for native timeline/result in the evidence root; production placed them under `evidence/run-1794105821-1/`. Native stdout independently contains malformed protocol at line 659. No 515-point phase comparison was completed. Preserve result artifact `root0/mcp-game/774f41b0-184d-45ca-a78b-6f9c8017a6d5/phase3e_acceptance.json`, SHA-256 `71f09c57791c0d0bd40f9958b3ab077689f97682673ede34de3674de73436432`; do not overwrite or produce a competing result for the same attempt.

Cleanup was verified: owned PID 20680 stopped with exit 1/process_alive=false, Windows process query found no Barony process, no session/job remains, both MCP configs are byte-identical disabled defaults, and the reloaded active connection reports game control and test execution disabled/unauthorized. Phase 3E remains FAIL; Phase 3F and S6 remain NOT TESTED. Full Release CTest limitation is 8 passed, 26 Not Run, 1 disabled. Further launch requires fresh explicit authorization.

## Integrated Phase 3E normal-replay workflow, 2026-11-08

Normal capsule replay is integrated with the sole authoritative `tools/automatia_phase3e_acceptance.py`. Do not manually substitute the native runner result or a UI_READY observation. After a normal replay session, the production MCP stop/cleanup finalizer closes the owned process and stdout reader, records the bridge terminal receipt, assembles the canonical per-session evidence manifest, invokes the evaluator, exclusively persists its single PASS/FAIL/INCOMPLETE result, and returns that same result with its evidence location/hash. Diagnostic restore is excluded.

The manifest records explicit provenance and hashes for executable, the six original capsule components, staged recording-room fixture, independent pinned reference and coverage manifest, candidate native `timeline.jsonl` and `result.json`, stdout/protocol, MCP terminal/events, release/input state, and process/session cleanup. Native evidence names were verified from `src/automatia_evidence.cpp`. Do not populate missing fields manually or infer PASS. Missing/invalid evidence, failed cleanup, receipt/evaluator failure, or result collision cannot PASS. Result publication is exclusive and preserves prior files.

Offline integration validation: evaluator 20/20; MCP game-control E2E 72/72 including positive handoff and 21 negative subcases; MCP bridge 32 PASS/1 platform SKIP; execution 21/21. Full registered Release CTest returned exit 8 because 26 targets lack built Release executables: 8 passed, 26 Not Run, 1 disabled. Six available focused Automatia native tests passed. No Barony was launched; external native process boundary is fixture-controlled and therefore actual candidate native output remains a live-run requirement.

Candidate executable SHA-256 `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161` was rechecked 2026-11-08. The MCP stop response returns artifact-scoped manifest/result locations and the persisted result hash. Reference is independent, hash-pinned, and 515/515; capsule and room fixture remain preserved. Normal replay is READY only to propose one new supervised attempt, not accepted. Require fresh desktop confirmation and explicit one-run authorization. Diagnostic restore remains LIVE PASS; Phase3E FAIL; Phase3F/S6 NOT TESTED.

## Phase 3E authoritative acceptance procedure, 2026-11-07

Do not treat native diagnostic restore, UI_READY, or logical replay tail as Phase3E PASS. After a separately authorized normal replay, first preserve the run outputs, then evaluate them together using `python -B tools/automatia_phase3e_acceptance.py` with the pinned capsule actions, `tests/fixtures/phase3e_reference_coverage.json`, candidate timeline, native result, bridge terminal receipt, and native stdout paths. Choose a new result path; the CLI uses exclusive create and refuses to overwrite existing evidence. Exit 0 is PASS only when the JSON says PASS. Exit 1 means FAIL or INCOMPLETE and the machine-readable reasons are authoritative. Missing/truncated/malformed evidence is not a pass.

The coverage manifest pins authentic source run `run-1793922719-1` and timeline SHA-256 `8f045eb8a64d9cbd0a5cfc6c99111703d30cab64f367a1651373eb95df4d2bc8`, with 515 mandatory phase points. Keep original events unchanged: checkpoint tick1124; W-down seq1 tick1396/source frame1580; W-up seq2 tick1397/source frame1582; capture tick1637. Frame indices are recording metadata and must never be used as simulation ticks. Acceptance requires one queue/dispatch/consumption per sequence in order at the pinned logical tick contract, playback terminal COMPLETE, complete phase hashes, fresh UI/focus, zero held/pending input/release state, and owned process/session cleanup. Never shift a missed event or drop a required phase to obtain a pass.

Current offline validation: evaluator 20/20, authentic reference coverage 515/515; Release CTests replay/evidence/UI 3/3; MCP bridge 32 PASS/1 SKIP (Windows symlink privilege), execution lifecycle 21/21, game-control 69/69. Executable hash `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`. No launch occurred and MCP permissions remain disabled/unauthorized. Current classification: diagnostic restore LIVE PASS; normal replay NOT YET ACCEPTED; Phase3E FAIL; Phase3F/S6 NOT TESTED, including S6 focus-loss input rejection. Candidate replay evidence is absent, so this guide records no launch request or authorization.

## Normal replay readiness gate, 2026-11-07 (currently blocked)

Do not launch normal replay on the basis of the previous diagnostic `RESTORED`/`UI_READY` result. The preserved capsule remains unchanged: checkpoint1124, W-down sequence1 at tick1396/frame1580, W-up sequence2 at tick1397/frame1582, failure/capture tick1637. Current inspected executable SHA-256 is `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`; Steamworks/15-player ON, EOS/PlayFab OFF. All six capsule component hashes and room fixture hash re-match preserved values.

Runtime source audit: normal restore validation occurs before replay activation; MCP action playback waits for UI_READY and a fresh positive focus sample. It follows exact simulation ticks; late events cancel rather than shift. Dispatch and consumption records correlate event sequence and expected tick. Cancellation attempts to release held keys/buttons and records failed cleanup as pending. During any eventual supervised run, do not accept queued events as dispatched, or dispatched as consumed. Require both events at the exact ticks and clean held-input state.

**Current blocker:** the state comparator silently ignores missing reference `(tick, phase)` samples, and the capsule launch path does not provide a reference timeline. Existing evidence tests show that absent phase-aligned state evidence can still leave result PASS. Also, native logical-replay tail completion can report PASS despite canceled/incomplete MCP action playback. Until a fail-closed validator requires matching source/replay phases, complete event dispatch and consumption, playback completion, and released/clean inputs, normal replay is NOT READY. Missing evidence must be INCOMPLETE/FAIL, never acceptance. No new authorization is requested; no game launched. Both MCP configs/status remain disabled and no Barony process/session exists. Phase3E **FAIL**, Phase3F/S6 **NOT TESTED**.

## Latest supervised diagnostic restore, 2026-11-07

One freshly authorized run used the pinned Release executable (`290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`) and preserved capsule. Native restore reported `RESTORED`, the recording room activated, and `UI_READY` showed a living local player. Diagnostic mode kept the action stream present but intentionally inactive. The playback queue did not activate and replay-origin dispatch/consumption were both zero. No gameplay input was sent.

The bridge evidence does not include a numerical pending-deletion count or raw player entity/list pointer details. Do not infer those from successful restoration. Evidence: `root0/mcp-game/fc83e33a-e0cd-4df3-94b3-700327c5a152/evidence/run-1794080818-1/`. Owned stop and Windows process absence were verified. Both MCP configs are restored, active status shows game-control and test-execution disabled/unauthorized, and no session/job remains. The authorization is exhausted. Phase 3E remains **FAIL** until a separately authorized normal deterministic replay passes; Phase 3F/S6 remain **NOT TESTED**. No further launch without fresh explicit approval.

## Corrected restore diagnostic preflight, 2026-11-07

The candidate Release binary was rechecked at SHA-256 `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`. Steamworks and 15-player multiplayer ON; EOS/PlayFab OFF. Approved Steam data path is present. The exact preserved capsule and recording-room fixture are unchanged: all six component hashes and the fixture hash were recomputed and match the report. Capsule inspection returned valid static preflight and `replay_ready=true`.

Diagnostic restore mode is established before restoration. Queue/start functions reject action-stream playback in diagnostic mode; replay dispatch is gated and diagnostic counters track dispatch and consumption. This is source verification, not a live observation. Both MCP config files match; active read-only status says game control and test execution disabled/unauthorized, no session/jobs; Windows tasklist reports no Barony process. If separately authorized later, supply only `startup_timeout_seconds=180` and `active_session_timeout_seconds=600`, omitting `timeout_seconds` and null optional fields.

No game launch is authorized now. Request fresh explicit approval for exactly one supervised diagnostic startup and current desktop confirmation before changing permissions. Phase 3E **FAIL**; Phase 3F/S6 **NOT TESTED**.

## Offline player/entity restore correction, 2026-11-07

The previous diagnostic native restore failed before UI_READY with a combined player-velocity/entity error. Source inspection confirms that ordinary map activation replaces `Player::entity` from the active map's registry and intentionally makes it null if no player entry exists. The capsule restores the player into its saved recording-room instance but can later restore the bootstrap foreground map before final validation. This explains how the active pointer may be lost, but the previous live log did not isolate the exact failed predicate.

The current capsule-only finalizer splits velocity, Player, map identity, registry, entity-list ownership, pending-deletion, and activation failures. It reactivates only the capsule's exact player map if no deletion is pending; the strict pending-deletion guard remains intact. It binds only the exact registry pointer after pointer-only confirmation that an owning list contains it. Normal `WorldState::activate()` semantics are unchanged and call the shared tested binding helper.

Offline verification: Release build hash `290c8bba0a73548cbd7e56d64d65ddee53934df3cc429f8376e95a1cbe841ba5`, Steamworks and 15-player configuration ON, EOS/PlayFab OFF; focused native CTests 2/2; game-control Python tests 69/69; diff check clean. The test exercises real Entity/list ownership and the production binding helper, not the full engine map-activation or capsule-startup path. No game was launched, permissions were not enabled, and original capsule/fixture/evidence were not modified.

Phase 3E remains **FAIL** pending live restoration and deterministic replay acceptance. Phase 3F/S6 remain **NOT TESTED**. A next diagnostic restore is only a proposal and requires fresh explicit approval and desktop confirmation. Do not reuse prior launch authorizations.

## Latest diagnostic verification, 2026-11-07

Exactly one fresh-authorized diagnostic restore ran using `build-codex-master-steam-p3b/Release/barony.exe`, SHA-256 `79dfdb7222304848d2d7e972f7cd4215f4e659c397d9d3c8704ecca8ce973940`; session `9f329c08-9f5d-40bc-8744-c4b9dc1845a3`, PID16156. Do not relaunch under that consumed authorization.

The recording room loaded and map-bootstrap completed. Pending/total deletion markers remained zero through process initialization, first world clear, persistent reset, capsule bootstrap, detached restore preflight, and recording-room map-bootstrap completion. The historical 3,554 backlog did not recur in this one run. At shutdown-before-drain, 123 list-attached entities from `start.lmp#world` were reported pending; shutdown drained all 123. The operation tag still read `detached-map-restore`, phase `unclassified`, so the exact creation boundary is unknown, and fingerprint capture was zero. Native capsule validation then failed with `capsule player velocity or restored entity is invalid`, before UI_READY. No valid living player or active-session behavior was accepted.

Offline source analysis: checkpoint velocity is a valid three-number array; the placement log proves player/entity existed at placement. Restore flow later reactivates the saved foreground map; `WorldState::activate()` sets the active player's entity pointer from that map's registry or null if absent. This is a strong but unconfirmed explanation for the final combined validation error because the live log did not identify which predicate failed. No runtime fix was made. The shutdown 123-marker origin also remains unclear.

Diagnostic state reported the action stream present but `INTENTIONALLY_INACTIVE`, playback queue false, replay-origin dispatch=0 and consume=0. No additional input was sent. The strict detached-map guard and destructor correction were not modified during this run. The live startup supports the correction preventing the prior initialization backlog, but does not prove all historical markers shared one origin. Normal gameplay deferred drain after a simulation tick was not observed because startup did not reach UI_READY.

Cleanup: supported stop reported process_alive=false and exit code0; Windows process listing found no Barony. `.mcp.json` and `.jcode/mcp.json` were restored byte-identically. After reloading active MCP, game-control enabled/authorized=false, test-execution enabled/authorized=false, no owned session/job. All six capsule component hashes and the room fixture SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608` were unchanged. Evidence: `root0/mcp-game/9f329c08-9f5d-40bc-8744-c4b9dc1845a3`.

Phase3E remains **FAIL** because no deterministic replay acceptance occurred and native restoration still failed. Phase3F/S6 remain **NOT TESTED**. Any further launch requires fresh, hash-specific explicit authorization and current desktop supervision.

## Offline lifecycle correction after authorized diagnostic, 2026-11-07

Symbolicated diagnostic frames and source inspection support the following producer class: process initialization invokes `initGameDatafiles()`, whose model-limb reader creates `Entity(-1, 0, nullptr, nullptr)` values in `std::vector<Entity>`. Such values have no owning list node. Before correction, every `Entity::~Entity()` appended `this` to the global deferred-deletion queue anyway. Temporary destruction, vector reallocation, and vector teardown therefore left tombstone markers for objects not owned by any entity list, and the detached-map pending-deletion guard correctly refused activation. This is not capsule-specific source logic because it runs in common data initialization, although normal startup was not separately launched/verified. Exact per-group reader attribution and any additional producers remain partly uncertain.

The narrow correction now queues/captures deferred tombstones only when `mynode != nullptr`. Null-list detached values do not enqueue; list-attached entity removals retain queue behavior. The strict detached-map guard is unchanged and the queue is never cleared. A production-linked regression builds/destructs 3,554 vector-owned Entities using the production constructor expression and asserts no tombstones; existing linked-entity tests assert legitimate deferred queue/drain behavior.

Windows Release build succeeded with Steamworks/15-player ON, EOS/PlayFab OFF; corrected candidate hash is `79dfdb7222304848d2d7e972f7cd4215f4e659c397d9d3c8704ecca8ce973940`. Offline native CTest 1/1 and direct lifecycle executable pass; game-control69/69, bridge32 passed (one Windows symlink privilege skip), execution lifecycle21/21. Capsule six hashes and room fixture remain unchanged. This binary has not been launched and is not authorized for a game run. The previous diagnostic authorization is exhausted. Keep game-control/test-execution disabled. Phase3E **FAIL**; Phase3F/S6 **NOT TESTED**.

## Post-run diagnostic record, 2026-11-07

The single authorized diagnostic session has completed and its authorization is exhausted. Session `9c4b19c5-d90a-4618-9cff-e5f4a794d79c` ended before UI_READY; native restoration failed with `capsule player velocity or restored entity is invalid`. Do not retry. Diagnostic mode prevented playback: action stream stayed intentionally inactive, queue activation=false, replay dispatch=0, consume=0.

For offline review, use session stdout and archived native logfile listed in `docs/AUTOMATIA_PHASE3E_EXACT_REPLAY_20261106.md`. Twelve structured reports were complete in both sinks. Raw image-relative fingerprints symbolicated with the exact matching private PDB to `initGameDatafiles()` lines120,121,123, but ownership/internal deletion mechanism remains unproven. Do not use these callsite contexts as authority to clear markers. The strict detached-map guard remains required.

Cleanup is verified: owned session stopped/exited, no Barony in tasklist, configs restored identically and active MCP reloaded with game control and test execution disabled/unauthorized and no active session/job. Any further startup requires fresh explicit authorization and desktop availability. Phase 3E **FAIL**; Phase 3F/S6 **NOT TESTED**.

## Final diagnostic preflight, 2026-11-07

Current candidate `build-codex-master-steam-p3b/Release/barony.exe` SHA-256 is `c4fcccc647a58f8432a45648d59f98167246635571172fa9ed419d1b95ff238e`. Its PE CodeView GUID/age exactly match the local private PDB info stream (`2F84AB39-D028-40E4-A842-110576453BE0`, age 2). PDB hash is `3d2ee7719b7d940be6dee640ab5ba74ffdd7fa93e913747ff51ed163bc76d536`; keep it local and do not distribute it or licensed assets. Build flags verified: Steamworks and 15-player support ON, EOS/PlayFab OFF.

The allowlisted diagnostic option establishes native diagnostic mode before capsule restore. The pairing is fail-closed; diagnostic mode prevents action-stream activation/queueing and replay-origin input dispatch. Native lifecycle capture starts in Entity destruction before deletion marker enqueue. Structured reports are individually capped at 900 bytes, indexed, and expose all capture/sample overflow and completeness states. Production-linked regression passed through a printlog-signature sink with the real 1,023-byte formatting limit. Actual game logfile/stdout integration remains to be verified only in the next authorized diagnostic.

All six original capsule component hashes match; generated room fixture SHA-256 is unchanged at `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. `.mcp.json` and `.jcode/mcp.json` match; active status has all game-control/test-execution flags disabled, no session/job/process; Windows tasklist has no Barony. Timeout contract for a future request: startup 180 seconds and active 600 seconds, specify only `startup_timeout_seconds` and `active_session_timeout_seconds`, omit legacy `timeout_seconds` and null aliases.

No launch is authorized. The sole next proposed run is one supervised local diagnostic restore to capture actual output, fingerprint groups, queue/drain chronology and restore outcome, then symbolize with the matching private PDB. It sends no new gameplay inputs, keeps replay disabled, and preserves the strict detached-map guard. Obtain fresh explicit authorization and desktop confirmation before enabling any game-control permission. Historical Phase 3E remains **FAIL**; Phase 3F/S6 and S6 focus-loss input rejection remain **NOT TESTED**.

## Offline diagnostic log fix and current safety gate, 2026-11-07

The earlier live diagnostic report was truncated because a multi-line aggregate went through `printlog()`'s 1023-byte `vsnprintf` buffer. Production now emits separate indexed lifecycle records capped at900 bytes across all report call sites. Each record carries report ID, sequence/total, and completeness flags. Summary output distinguishes fingerprint capture completeness from the bounded metadata-sample/boundary capacities, and includes overflow counters, operation/phase, queue counts, main-image/module address type, and exact numeric offsets. Labels are bounded/sanitized; no tombstone pointer is dereferenced. No global logger or entity deletion behavior was changed.

Native regression destroyed4,101 actual Entity instances through the production list deconstructor and exercised the production emitter through a printlog-signature test sink using the production 1023-byte formatting limit and newline behavior. Verified 4,096 callsite captures, five skipped over-cap events, exact offsets, phase/operation, module/RVA notation, intact indexed records below900 bytes, sample/boundary overflows, aggregate counters, and incompleteness indicators. Release build plus focused CTest1/1 and direct native test pass; game-control69/69, MCP stdio32 pass/1 Windows privilege skip, execution mocks21/21. Current exe SHA-256 `c4fcccc647a58f8432a45648d59f98167246635571172fa9ed419d1b95ff238e`; matching local Release PDB SHA-256 `3d2ee7719b7d940be6dee640ab5ba74ffdd7fa93e913747ff51ed163bc76d536`. PDB is private in ignored build output. Steamworks/15-player ON, EOS/PlayFab OFF. Original capsule components and recording-room bytes unchanged.

The3,554-marker source remains **unknown**; corrected logging makes a future authorized diagnostic's numeric callsites available for matching-PDB symbolization. Phase3E remains **FAIL**; Phase3F/S6 and S6 focus-loss input rejection remain **NOT TESTED**.

**Current restriction:** no game launch is authorized. MCP configurations are identical and disabled by default, active status shows all game-control/test-execution flags false, no session/job, and Windows process listing has no `barony.exe`. A future run is only a proposal for exactly one supervised diagnostic restore to collect lifecycle fingerprints and restore outcome. Obtain fresh explicit authorization for the exact then-current executable hash and desktop confirmation. Do not enable permissions or launch before that approval. Preserve existing capsule, fixture, evidence, saves and dirty worktree.

## Previous supervised diagnostic, 2026-11-07

Exactly one new owner-authorized startup ran with diagnostic restore mode, executable SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`, session `cc08930d-d26a-47e0-aa10-b415ee4a76f1` (PID23968). It failed native restore before UI_READY (`ERROR/RESTORE`, `capsule player velocity or restored entity is invalid`). Action stream remained intentionally inactive, playback queue was never activated, replay-origin dispatch/consumption were both zero, and no input was sent. This is not replay acceptance.

Read-only stdout shows queue 0→1 in process initialization and 3,554 pending by the first world-state clear. The baseline survived clear/reset/bootstrap; zero bootstrap-created deletions were retired. Detached-map guard rejected room activation with pending deletions; teardown added123 map-entity markers; shutdown drained all3677. Initial records are unclassified/owner=other/map=unknown, so this still does not identify list ownership or exact creator.

No source offsets were present in the live log. Confirmed cause of missing callsite records: diagnostic report is one large string, while `printlog()` uses a 1023-byte buffer. It truncates before callsite groups/completeness fields. Evidence root: `root0/mcp-game/cc08930d-d26a-47e0-aa10-b415ee4a76f1/`. The approved exe hash, six capsule component hashes, and room fixture hash were unchanged after the run.

Cleanup is complete: stopped only owned session, Windows tasklist empty, configs restored byte-identical and active MCP reloaded. Status confirms game control and test execution disabled/unauthorized, no session/jobs. Authorization is consumed. Do not launch again without fresh explicit approval. Phase3E FAIL; Phase3F/S6 and S6 focus-loss NOT TESTED.

## Latest diagnostic result and safe state, 2026-11-07

The single newly authorized diagnostic startup used `diagnostic_restore` and the approved executable SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`. Session `ab97e546-ffe1-4ae0-845c-961aa0c7f68b`, PID25664, failed native restoration before UI_READY with `capsule player velocity or restored entity is invalid`. It did not start replay: action stream was present but intentionally inactive, playback queue stayed false, replay-origin dispatch/consumption both zero. No input was sent. This is not Phase3E acceptance.

The current session result did not provide lifecycle fingerprints or queue chronology. Its evidence identifier is `root0/mcp-game/ab97e546-ffe1-4ae0-845c-961aa0c7f68b`; global discovery is scan-limited and omitted this run. Treat origin of the 3,554 markers as unresolved. Preserve the strict detached-map guard and do not clear queues speculatively.

Cleanup is verified: only the owned session stop was requested; process is absent per MCP and Windows tasklist. Both `.mcp.json` and `.jcode/mcp.json` have temporary control flags removed and are byte-identical; active connection reloaded. Status confirms game control and test execution disabled and unauthorized, no owned session/jobs. This one-launch authorization is consumed. No further launch without fresh explicit approval. Phase3E **FAIL**; Phase3F/S6 and S6 focus-loss rejection **NOT TESTED**.

## Phase 3E diagnostic preflight, 2026-11-07

The current approved-build candidate is `build-codex-master-steam-p3b/Release/barony.exe`, SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`. The previously mentioned `b01f1b...` hash is not current. Cache confirms Steamworks and `BARONY_SUPER_MULTIPLAYER` (15 player slots) ON, EOS/PlayFab OFF. No matching Release PDB/map is available, so preserve and report numeric fingerprint offsets/counts and completeness, but do not promise source names from the run.

The exact capsule path has been inspected read-only and its six source files directly hashed against the preserved values. Original and prior staged recording-room fixtures both match SHA-256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`. Do not edit these or existing evidence.

Both MCP configs are identical and omit control/execution authorization flags. After active JCode reload, status is read-only with game control and test execution disabled/unauthorized, no active session/job/process; OS process listing is clear. Timeout call must set startup timeout `180` and active timeout `600` separately; omit aliases or use null only as accepted by schema, never send two non-null aliases.

Source audit: allowlisted diagnostic flag is processed before capsule restore callbacks; pending playback and frame dispatch are denied in diagnostic mode, and all replay-origin SDL pushes are gated through Automatia UI teardown. Entity destructor diagnostics capture before tombstone insertion and start at the first destructor; sample cap is4096 with explicit overflow/incompleteness counters. Strict detached-map guard remains in force. These are offline/source observations, not a new live verification.

**Do not launch yet.** No current authorization exists. First obtain fresh explicit approval for the exact hash above and confirm the owner is at the Windows desktop. Phase3E remains FAIL; Phase3F/S6 remain NOT TESTED.

## Immediate MCP safety recovery and timeout contract, 2026-11-07

Following rejected diagnostic-start requests, both `.mcp.json` and `.jcode/mcp.json` have been restored to the saved disabled configuration. Only the temporary game-control authorization flags were removed; the approved `build-codex-master-steam-p3b` Release and licensed Steam data paths are preserved. The active JCode MCP connection was reloaded. Verified: the two files are byte-identical; `automatia_status` reports game control enabled=false/authorized=false and test execution enabled=false/authorized=false, with no active session or jobs; Windows `tasklist` reports no `barony.exe`.

The rejected request supplied `active_session_timeout_seconds=600` and a nullable legacy `timeout_seconds=null`. Current bridge validation now accepts null only for these optional timeout aliases and normalizes it to omission. Use either `active_session_timeout_seconds=600` or legacy `timeout_seconds=600`, never both with integer values. Set `startup_timeout_seconds=180` independently. Invalid types/ranges and conflicting non-null aliases fail before process creation. This correction is offline and does not authorize or initiate a game launch.

Focused offline regressions passed: game-control mocks 69/69; MCP stdio 32 passed with one Windows symlink-privilege skip; execution lifecycle mocks 21/21. All game-process interactions in these tests are fake. Historical Phase 3E **FAIL**; Phase 3F/S6 and S6 focus-loss rejection **NOT TESTED**. Obtain fresh explicit authorization before any future launch.

## Current call-site diagnostic preflight, 2026-11-07

Current rebuilt candidate: `build-codex-master-steam-p3b/Release/barony.exe`, SHA-256 `894e08604d1ff929f8aefe48072f2ca736d7e998b4c82927c1be827cff4caa13`. Steamworks and 15-player multiplayer support ON; EOS/PlayFab OFF. This supersedes the former `b01f1b...` candidate. **No launch is authorized.** The matching Release PDB is absent, so the run can collect grouped image-relative fingerprints and counts but will need matching symbols for direct source function names.

The diagnostic capture begins in the first `Entity::~Entity()` invocation, before cleanup and tombstone append. It stores only numeric frame offsets and copied entity metadata, groups by phase/operation, and prints the first queue transition's fingerprint. Limits are 4,096 initialization stack captures, 16 groups, six offsets/group, and12 reports. The historical3,554 backlog is within the cap only if at most542 process-init deletions preceded the cohort; skipped captures, missing image frames, and excess distinct groups are counted and the report explicitly flags incomplete attribution.

The existing fail-closed `capsule_mode=diagnostic_restore` path remains required. Its mode is established during native startup option parsing before restore callbacks; action playback and replay-origin SDL dispatch are blocked, with no restoration guard bypass. Native capsule/S.A.M./world/player checks remain unchanged. Read-only capsule inspection reports `replay_ready=true`; the six component hashes and recording-room fixture match preserved SHA-256 records. MCP status confirms game control and test execution disabled/unauthorized; no Barony process is present. Fresh explicit authorization for this exact hash and desktop availability are required before exactly one supervised launch. Do not retry or send gameplay inputs. This is diagnostic only, not Phase3E acceptance.

## P0 backlog source-tracing status, offline update 2026-11-07

The immediate queue producer is `Entity::~Entity()`, reached when the owning entity-list node calls `entityDeconstructor()` from `list_RemoveNode()`. The destructor appends a tombstone after its cleanup. The normal simulation drain is after an entity behavior callback, where traversal restarts; shutdown and detached-storage teardown have separate drains. This does not prove which high-level initialization caller created the 3,554 baseline markers.

Interpret `owner=other` narrowly: the list remover tags only the active map's entity, creature, and world-UI list addresses; detached-instance and render-only lists can also be reported as `Other`. VR render-only hands and world-UI tooltip entities are direct-construction candidates seen in source, not proven backlog sources.

The prior live diagnostic captured no stack fingerprints, so the exact producer callsite(s), actual entity-list ownership, repeated-vs-multiple source paths, normal non-capsule prevalence, and safety of pre-restore retirement remain unresolved. New offline instrumentation captures no more than4,096 process-initialization stacks, aggregates at most16 distinct groups of six image-relative Windows return addresses, and emits one bounded summary at the first clear boundary. Only a Debug `barony.pdb` exists; generate and retain matching Release symbols before any separately authorized run, then symbolize the captured offsets. The new Release binary hash is `b01f1bcb6e02440ae8d44b18654955c85828930e0b912678dc38afca1a547c2b`; Steamworks and 15-player support ON, EOS/PlayFab OFF. **This hash is not authorized for launch.** No further game launch is authorized without fresh explicit approval.

The production-linked regression invokes the actual Entity destructor/list callback for4,097 deletions and verifies only4,096 callsite captures are retained; CTest1/1 passed. Game-control64, MCP32 (one Windows symlink privilege skip), mocked execution21 and `git diff --check` also passed. No lifecycle cleanup was changed and the detached-map guard remains strict. Preserve the capsule, fixture and evidence. Historical Phase3E FAIL; Phase3F/S6 and S6 focus-loss rejection NOT TESTED. MCP permissions remain disabled.

## Latest authorized diagnostic outcome, 2026-11-07

The owner's one-launch diagnostic authorization has been consumed. **Do not launch Barony again without fresh explicit authorization.** The one bridge-owned session was `1b46f32f-dd8d-423f-8eae-7c9de73ed454` (PID7516), using the approved executable hash `89F32859018AC22C937B812B719AA2D44B3A523040986C2985FD821BE9A35C78`, exact capsule, and `capsule_mode=diagnostic_restore`. Native mode was recognized before restoration and playback remained suppressed: action stream present/`INTENTIONALLY_INACTIVE`, playback queue false, replay-origin dispatched=0/consumed=0.

Native restore failed before UI_READY. The detailed error was pending entity deletion blocking detached recording-room activation; protocol detail was `capsule player velocity or restored entity is invalid`. The first observed deletion marker occurred earlier during unclassified process initialization with unknown owner/map. Queue depth at first clear was3554; reset/clear did not drain; bootstrap preserved it; teardown added123; shutdown drained3677. This establishes the backlog's presence and lifecycle chronology, not its concrete producer or safety. Do not clear markers or bypass the strict detached-map guard.

Preserved logs and evidence: `automatia-tests/results/mcp-game/1b46f32f-dd8d-423f-8eae-7c9de73ed454/`. Original capsule hashes and original/staged room fixture hashes remain unchanged. Process exited normally after restore failure; OS query found no `barony.exe`. Both MCP configurations are restored and aligned; game-control and test-execution are disabled/unauthorized. No Phase3E replay acceptance occurred: historical Phase3E remains **FAIL**; Phase3F/S6 and S6 focus-loss rejection remain **NOT TESTED**.

## Offline diagnostic restore mode contract (recorded before the supervised attempt)

At the offline-verification checkpoint before the latest entry above, the no-input diagnostic profile had been implemented and the next authorized startup had not yet occurred. That pre-run status is historical and is superseded by the live diagnostic result above. The authorized one-launch allowance is now consumed. The verified executable was `build-codex-master-steam-p3b/Release/barony.exe`, SHA-256 `89F32859018AC22C937B812B719AA2D44B3A523040986C2985FD821BE9A35C78`.

When separately authorized, use only the bridge-owned `automatia_start_game_session` path with the exact discovered preserved capsule manifest, `capsule_mode=diagnostic_restore`, and exact confirmation `START CAPSULE DIAGNOSTIC RESTORE`. Require normal bridge capsule preflight. Startup limit is180 seconds and active-session limit600 seconds. Do not enable test execution. The bridge adds only native `--automatia-diagnostic-restore`; do not assemble an alternate command line or use an arbitrary console command. If the capsule path, exact confirmation, executable hash, fixture integrity, disabled permission defaults, or process-absence preflight fails, stop without launching.

The default `capsule_mode=replay` path is unchanged and remains the only profile that activates the action stream. Diagnostic mode is established in native startup parsing before capsule restore callbacks, while keeping normal capsule/S.A.M./world/player safety checks. It leaves the saved action stream loaded and validated but intentionally inactive, does not activate logical replay or queue MCP actions, disables keyboard/mouse controls, rejects mutating AutomatiaUI commands, and has independent mode-aware UI_READY/focus gates plus replay-origin SDL push guards. It emits bounded diagnostic records for capsule identity, stream present/inactive, queue state, native restore result, and replay-origin dispatched/consumed counts, including outcomes before UI_READY.

The offline coverage consisted of focused native policy tests and mocked bridge/process tests. The single live diagnostic subsequently exercised the actual native restore callback and captured its failed outcome before UI_READY. It verified zero replay-origin dispatches/consumptions and an inactive playback queue in the real process. The real post-UI_READY SDL loop, successful-restore path, focus changes after readiness, and live cancellation remain unexercised because restoration failed before UI_READY. Any future live run would require fresh owner authorization. This diagnostic is not Phase3E acceptance.

The current capsule and generated recording-room bytes remain unchanged. The pending-deletion backlog origin remains unresolved, and the strict detached-map guard must not be bypassed. Historical native runner `ERROR/RESTORE`, Phase3E **FAIL**, Phase3F/S6 and S6 focus-loss rejection **NOT TESTED** remain unchanged.

## Authorized diagnostic stopped at prelaunch safety gate, 2026-11-07

The owner confirmed desktop availability and explicitly authorized exactly one diagnostic startup using `build-codex-master-steam-p3b/Release/barony.exe`, SHA-256 `5840bc5a59ef06c898ac43238011f93844fde8d5aac939ea412067deb8746fa7`. Fresh preflight verified the binary hash, preserved capsule's six component hashes and read-only `replay_ready=true` / `native_restore_validated=false`, generated fixture SHA-256 `254DDE351BE64918FB612B02D3B76210EF1C8DE6E2542F511C13F13BD9FBA608`, aligned MCP configs without permission flags, disabled/unauthorized game-control and test-execution status, and no process/session.

**Do not launch using this approval.** Source audit found successful capsule restoration unconditionally queues the capsule `mcp_actions` stream; queued playback begins at UI_READY. The preserved stream has W events at ticks1396/1397. The bridge does not expose a supported pre-dispatch cancel or diagnostic-only switch. A stop request after restore success cannot guarantee that queued input was not dispatched. Per the owner's instruction, no launch and no temporary config changes were made. No run evidence exists. Future work must first add and verify a supported no-action diagnostic path, then obtain fresh authorization for its executable hash and launch path. Do not modify the original capsule or bypass the strict detached-map deletion guard.

Historical native runner `ERROR/RESTORE` and Phase3E **FAIL** remain unchanged. Phase3F/S6 and S6 focus-loss rejection remain NOT TESTED. Both MCP permissions are still disabled; no Barony process remains. No extra launch was used.

## Current Phase 3E diagnostic stop gate, 2026-11-06 23:35 UTC

The latest work is offline instrumentation preflight only. Historical live native runner remains `ERROR/RESTORE`; Phase3E remains **FAIL**. The3,554 pre-bootstrap deletion-marker cohort's origin and safe retirement are unresolved. Do not clear it or weaken the detached-map guard. `Entity::~Entity()` is the observed sole producer; its diagnostic recorder initializes before enqueue. The trace records phase/operation, copied safe Entity and owner/map metadata, queue depths, the first empty-to-nonempty event, and bounded drain/reset/bootstrap/teardown boundaries. Output is capped (16 samples,16 boundaries,12 reports), with no per-marker logging or pointer dereference.

Offline build and validation: Release executable SHA-256 `5840bc5a59ef06c898ac43238011f93844fde8d5aac939ea412067deb8746fa7`; Steamworks and 15-player BARONY_SUPER_MULTIPLAYER ON, EOS/PlayFab OFF. Six registered focused CTests passed; MCP32 (one Windows privilege skip), execution21 and game-control63 passed. Exact capsule hashes match the preserved observation; capsule is statically `replay_ready=true` with zero-mod fingerprint metadata, but native restore is not validated. The fixture copies match hash `254DDE351BE64918FB612B02D3B76210EF1C8DE6E2542F511C13F13BD9FBA608`. Licensed data root exists and remains unmodified. No launch occurred. MCP game-control and test execution remain disabled/unauthorized; no Barony process/session.

**Hash authorization stop:** the expected incoming binary hash `a1857187e4e487876c86ca3049cd286b86cb0a223db9e93ab847521b8bc88e29` was verified before final instrumentation refinements. The current output has hash `5840bc5a59ef06c898ac43238011f93844fde8d5aac939ea412067deb8746fa7`. Do not launch this new binary under the old hash pin. A fresh explicit approval must identify this hash, or the original pinned build must be rebuilt and reverified.

**Stop before launch.** The next proposed action is one bridge-owned, supervised local diagnostic startup using the exact capsule, with startup limit180s, active limit600s, and temporary transport observation timeout240s only if required. Its goal is to capture first queue growth from process initialization through restore attempt, including failure logs. It sends no gameplay inputs, does not force restore, and is not replay acceptance. Do not proceed until the owner gives fresh explicit launch authorization and confirms desktop availability. If authorized, perform exact preflight/hash/process/gate checks again, launch once only, never retry, preserve native logs, stop/release owned process, and reverify disabled permissions and process absence. Do not continue to Phase3F. Phase3F/S6 and S6 focus-loss rejection remain NOT TESTED.

## Offline P0 checkpoint and stop gate, 2026-11-06 23:02 UTC

The historical replay is still **FAIL** (`ERROR/RESTORE`). Its 3,554 markers existed before bootstrap. Offline changes add bounded lifecycle diagnostics and production-linked native tests, not a queue cleanup fix. The marker origin and whether the backlog is specific to capsule restoration remain unknown. The strict detached-map pending-deletion guard is unchanged. Existing detached map storage teardown still drains the global queue after destroying its owned lists, as it did before this diagnostic change. Do not generalize that cleanup or assume the old markers are safe.

Offline verification: Release `barony` build succeeded, SHA-256 `a1857187e4e487876c86ca3049cd286b86cb0a223db9e93ab847521b8bc88e29`; Steamworks/15-player ON, EOS/PlayFab OFF. Six focused native CTests passed; MCP Python32 passed/1 privilege skip, execution21 and game-control63 passed. Read-only capsule inspection still reports `replay_ready=true`. No game launch was attempted, no Barony process remains, and MCP game-control/test-execution are disabled/unauthorized. Historical hashes and live FAIL evidence remain preserved. Offline tests are not replay acceptance.

**Stop:** No new replay authorization exists. Do not launch Barony headlessly or graphically, do not enable MCP execution, and do not proceed to Phase3F. Phase3F/S6 remain NOT TESTED. S6 focus-loss input rejection remains NOT TESTED. A future single supervised replay requires fresh explicit owner authorization and a reviewed preflight proposal. Preserve the original capsule, fixture, evidence, and dirty worktree.

## Latest supervised replay stop gate, 2026-11-06 05:44 UTC

The owner-authorized single replay was used exactly once, session `1a3be0e6-bf94-4f59-8087-58c3d13d8d2e`. Preflight passed with the rebuilt executable SHA-256 `D5CD718BB5AD9A2AE57145A902A15003A22F54EB90DB0B3FF0F09B977EE84D6B`, Steamworks/15-player build ON, EOS/PlayFab OFF, exact preserved capsule, zero-mod S.A.M. fingerprint, strict preflight/replay_ready, native identity v5.0.2, and preserved/session fixture hash match. Startup limit180s, active limit600s.

Restore failed before UI_READY. The native log recorded3554 pre-existing deletion markers before `start.lmp` bootstrap,0 new markers processed at the quiescent boundary, and all3554 retained. The unchanged detached-map guard refused the recording-room instance because deletion was still pending; player/effects restoration then failed. Native runner result is `ERROR/RESTORE`, Phase3E acceptance **FAIL**. No player/focus/checkpoint1124, no W1396/1397 dispatch or consumption, no state comparison. No input was sent. Native process exited0; the release request was rejected because the process had already exited. Do not retry or clear pending-deletion state indiscriminately. The exact evidence and line references are in `AUTOMATIA_PHASE3E_EXACT_REPLAY_20261106.md`.

Cleanup complete: no Barony process; both MCP configs restored and reloaded; game-control and test-execution gates disabled/unauthorized; no active owned session/jobs. The one launch authorization is consumed. Phase3F and S6 remain NOT TESTED; S6 focus-loss rejection remains NOT TESTED. Continue with offline investigation of the3554 pre-bootstrap markers only; preserve the strict guard, capsule, and historical evidence. Runtime log says Steam unavailable and continued offline/non-Steam, so although the Steamworks build flag was ON, active Steamworks session was not verified.

## Historical offline verification gate, 2026-11-06 05:36 UTC

The source correction had passed the Windows Release build, six focused CTests, MCP bridge32 passed/1 privilege skip, execution lifecycle21 passed, and game-control63 passed. The executable was configuration-compatible but not byte-identical to the former pinned binary. Those checks did not establish live restore; the subsequent supervised replay and its failure are recorded above. Historical exact replay stop gate follows.

## Historical exact replay stop gate, 2026-11-06 01:00 UTC

The separate one-launch supervised exact replay authorization is exhausted1/1. Session `8b7451ee-d2ce-4e57-b412-500dcacc0e7e` used the pinned new capsule/build and identical isolated fixture bytes, but native restoration failed before UI_READY. Normal-save bootstrap loaded start.lmp, then the saved recording-room instance was blocked by pending entity deletion and final player/entity validation failed. Do not retry, add quickstart arguments ad hoc, clear entity-deletion guards, modify the original capsule or infer permission from earlier grants. Offline native initialization investigation is the next gate.

Runner result ERROR/RESTORE is preserved, Phase3E acceptance FAIL. Zero replay events dispatched/consumed and zero replay state samples mean checkpoint/phase/tick acceptance is BLOCKED, not PASS. Full evidence report `AUTOMATIA_PHASE3E_EXACT_REPLAY_20261106.md`. Source recording remains PASS and unchanged; Phase3F/S6 remain NOT TESTED/outside scope. Process exited0 and is absent, held input lists empty. Explicit release was rejected because process already stopped, not a successful release response. Both original MCP configs restored identically, actual reload/status confirms game control and test execution disabled. No remaining launch authorization. Historical instructions below do not override this stop gate.

## Latest successful recording and exact-replay gate, 2026-11-05 23:53 UTC

One newly authorized recording retry succeeded after native map-source resolution correction: room loaded, living focused expected spawn, checkpoint1124, atomic W consumed1396/down and1397/up, early complete capsule1637 with replay_ready=true. No stuck input. Exact capsule: `root0/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/bug-capsules/recording_retry_20261105_2352/manifest.json`. Full report `AUTOMATIA_PHASE3E_RECORDING_RETRY_20261105.md` records executable/fixture/component hashes, source phase samples and explicit limits. Physical wall-contact collision was not tested.

Both configs are restored/reloaded with gameplay/test gates disabled and no game process. No replay launch is authorized by the one-session retry. For any separately authorized exact replay, preserve pinned executable hash `ff02bc219f3253c1f591a17cf2edc0dc279cb51e1b2ff8a925d99ce47d90b971`, fixture/data/zero-mod configuration and capsule bytes. Expected absolute consumption/dispatch1396/1397 are offsets+272/+273 after checkpoint1124, not activation-relative zero. Require native restore, matching checkpoint_boundary samples and post_simulation phase alignment, not only input counts/final coordinates. Use adequate temporary MCP timeout_secs (240 was used) for bounded startup and restore original configs afterward. Historical end-to-end Phase3E FAIL unchanged, Phase3F/S6 NOT TESTED, including S6 focus-loss input rejection.

## Latest supervised outcome and stop gate, 2026-11-05 23:09 UTC

The authorized fixed-room Session1 failed before genuine UI_READY: relative map resolution searched the licensed data directory rather than isolated session/maps. Generated room bytes exist but native loading/spawn/floor/collision remain unverified. No W input/checkpoint/capture occurred. One actual launch used, no retry, conditional Session2 NOT STARTED. Do not use the unused replay slot to retry recording. Phase3F/S6 remain NOT TESTED. See `AUTOMATIA_PHASE3E_FRESH_ACCEPTANCE_20261105.md` for evidence, exact hashes, transport timeout and cleanup qualifications.

Both original MCP configs were restored and actual connection reloaded. Gameplay/test execution are disabled/unauthorized; OS confirms no Barony process. No successful MCP stop/release response is claimed. Before any future separately authorized attempt, correct isolated native map resolution without modifying licensed files/saves, verify startup observation against the30s MCP transport limit, and omit absent optional timeout arguments rather than submitting null. A transport timeout is not proof that no process launched and never authorizes an automatic retry. The fixed isolated profile is presently BLOCKED, not accepted safe native gameplay. Historical notices below remain unchanged.

## Current offline correction notice, 2026-11-05 UTC

See `AUTOMATIA_PHASE3E_RECORDING_FAILURE_20261105.md`. The historical failed recording below is now diagnosed as bottomless-pit death, with consumed W down1733/up2361. Its FAIL/BLOCKED status is unchanged. No new launch is authorized or requested.

For any later expressly authorized recording, use the fixed generated enclosed-room isolated profile, not start.lmp. Verify actual spawn/floor/focus/living telemetry before arming. While armed, use one `tap`, never split down/up or hold. Require correlated consumed down/up evidence within two simulation ticks, not a queue acknowledgement. Runtime releases independently on safety boundaries; unavailable player, focus loss, cancellation or timeout invalidates the action and retains diagnostics. Native fixture behavior is still NOT TESTED. Minimum two future sessions: successful fresh recording/capsule first, its exact replay second, no automatic retry. Historical startup descriptions below document old runs and do not override this notice.

This guide covers safe MCP inspection and the explicitly supervised local-session workflow. It does not grant permission to launch Barony, send gameplay input, execute test suites, modify saves, or use Steam/LAN/VR multiplayer. Follow the current approval and acceptance status in [`AUTOMATIA_JCODE_ACCEPTANCE_MATRIX.md`](AUTOMATIA_JCODE_ACCEPTANCE_MATRIX.md) and resume details in [`AUTOMATIA_JCODE_PROGRESS.md`](AUTOMATIA_JCODE_PROGRESS.md).

**Latest attempt (2026-11-05):** One Session 1 game launch was used after the owner explicitly confirmed the retry with corrected build/data paths. It reached genuine UI_READY, fresh focus, and living single-player `start.lmp` at tick1098. Checkpoint arming passed at tick1329. The W down/up requests were queued at ticks1733/2361, but the player was unavailable by tick2012; capture was rejected because a fresh live player was required. The 628-tick gap did not satisfy bounded-action acceptance, and timeline evidence does not prove consumption. Game-over UI resources loaded later, but the exact cause is unknown. No capsule was created, so strict validation/replay readiness are NOT TESTED. Session 1 acceptance FAIL/BLOCKED; Session 2 NOT STARTED because its prerequisite failed. Evidence is preserved at `root0/mcp-game/1ebdeb9e-99f2-44ab-bf77-9ad2b111e0a1/evidence/run-1793839110-1/`. Release-all/owned stop/process cleanup passed. MCP was reloaded disabled-by-default. Actual launches used: 1/2; no automatic retry. A further Session 1 requires fresh explicit authorization.

**Historical live-test gate (2026-11-04):** The final one-launch authorization was used 1/1. Native restore, UI_READY/single-player telemetry, deferred activation, and W down/up dispatch/consumption passed as separate stages. End-to-end live replay remains FAIL: source event ticks 2778/2788 are +1567/+1577 from checkpoint1211, but the prior run dispatched at1221/1231 (+10/+20). Phase-aware offline comparison confirms pre-input divergence: the source checkpoint versus forced restore differs in ENTITIES, GAMEPLAY_TIMERS, PLAYABLE_Z, RNG; by replay's first post-simulation sample at tick1211, player yaw/pitch also differ from capsule state (0/0 versus 0.26/0.0325), before replay W dispatch at1221. The exact cause and first differing entity/RNG field remain unknown. This does not change the historical FAIL. Offline evidence changes and focused tests pass; they do not prove full-game determinism. Phase 3F and S6 remain NOT TESTED. That grant's cleanup passed; permissions default-disabled; no process remained. This historical status is superseded by the latest attempt above.

## Final live replay outcome and tick scheduling defect

Native restoration, fresh UI_READY, initial positive focus, and local `start.lmp` telemetry passed. Deferred replay began after readiness and both recorded W events were genuinely dispatched and consumed, but at incorrect ticks: source W events at 2778/2788 are +1567/+1577 after checkpoint1211, while live dispatch/consumption occurred at1221/1231 (+10/+20). Offline scheduler now uses absolute source ticks and fails if readiness/focus arrives too late; it never shifts or bunches events. Source position changes at1221/1231 followed actual early W consumption. The exact full-state divergence cause remains unresolved, and the prior same-tick state JSON was overwritten. Historical end-to-end Phase 3E remains FAIL; Phase 3F and S6 remain NOT TESTED. No new launch is authorized.

The bridge now emits the same `checkpoint_boundary` evidence sample immediately after source capsule serialization and after native restoration, so future replay comparison can begin from the same named semantic boundary. Ordinary gameplay sampling remains phase-tagged as `post_simulation`; the forced extra snapshot is written only when Automatia evidence is enabled.


## 1. Prerequisites and safe defaults

- Use Windows x64, Python 3.10 or later, and start JCode from the repository root.
- The bridge has no pip dependencies. Do not install dependencies or change Steam/EOS/PlayFab configuration for this workflow.
- Use the isolated `build-codex-master-steam-p3b` Release build only when the owner has approved the exact live test. Its cached configuration is expected to have Steamworks and `BARONY_SUPER_MULTIPLAYER` enabled, with EOS and PlayFab disabled. Keep the 15-player build support intact.
- Licensed Barony data is required for a real game process. Do not copy, publish, or include licensed assets in artifacts.
- Keep `.mcp.json` and `.jcode/mcp.json` aligned and flags-free by default. Game control and test execution have separate gates. Never leave either capability enabled in an unattended or shared session.
- Use only the default `automatia-tests/results` artifact root unless the operator explicitly approves a narrower trusted alternative. Do not point artifact discovery at a home, credential, Steam-install, or broad drive root.

## 2. Start JCode and verify MCP discovery

In PowerShell:

```powershell
Set-Location 'C:\Users\conne\Barony-----Automatia'
python --version
jcode mcp list
jcode mcp test automatia
jcode
```

`jcode mcp list` checks configured discovery. `jcode mcp test automatia` initializes the server and lists tool schemas, but does not invoke a tool. In the active JCode session, reload MCP configuration if needed, discover the `automatia` tools, then call:

- `automatia_status` with `{}`
- `automatia_list_tests` with `{"kind":"suites","limit":5}`

A successful handshake or tool listing alone is not proof of integration. Keep the six Phase 2A inspection tools read-only. Do not run `automatia_run_test` unless separate exact test-execution authorization and both test startup gates are satisfied.

For a manual read-only stdio diagnostic from the repository root (not normally needed when JCode owns the MCP process):

```powershell
python -B -u tools/automatia_mcp.py --repo-root .
```

The bridge waits for newline-delimited JSON-RPC on stdin, writes protocol messages to stdout and diagnostics to stderr. Closing stdin ends the process. Do not run a second competing bridge alongside JCode.

## 3. Before any graphical game session

**No game launch is permitted by this guide.** The owner must explicitly approve the exact bounded session first. Approval must cover at minimum:

- exactly one owned local session and the isolated build/data selection;
- allowed inputs, limited to the approved harmless game-window actions;
- whether a manual foreground change is part of the observation;
- startup and active-session timeouts, and the retry budget;
- screenshot/evidence collection and cleanup.

The current master-plan suggestion is a 180-second startup timeout and 600-second maximum active session. These are ceilings/defaults, not permission. Do not launch unless the owner approves the run. No approval for game control implies permission to execute test suites, alter saves, use multiplayer, access external networks, or use VR.

Before temporary configuration changes, preserve the exact contents of both MCP configuration files. Add only the minimum game-control flags required for the approved run, ensure both declarations remain aligned, and reload the **actual active JCode MCP connection**. The documented game-control flags are `--enable-game-control` and `--developer-authorized-game-control`. They must not be added before approval. Never add the separate test-execution flags for a mouse/gameplay test.

## 4. Supervised session procedure (only after approval)

1. Record the approval scope, approved session count, build/data selection, timeouts, permitted actions and remaining budget in the progress checkpoint.
2. Confirm active MCP configuration and tool list. For a normal approved session, `automatia_start_game_session` requires exact `START GAME SESSION`. For a separately approved isolated local test-level session, use `automatia_enter_test_level` with exact `START ISOLATED SINGLE-PLAYER TEST LEVEL`; it accepts no map/class/console parameters and launches once. Record the returned session ID and evidence ID.
3. Wait for a genuine `UI_READY` lifecycle event. Do not infer readiness from a process existing, a window appearing, or elapsed time.
4. Query `automatia_get_game_state` for a fresh state. `ui_ready` is not focus. Before any new press/move/click, require a fresh positive focus result and all required focus signals. If focus is uncertain, do not send the input.
5. If an approved menu session is showing Barony's story intro, `automatia_skip_story_intro` may be called for that owned session only. The bridge verifies UI_READY, fresh positive focus, menu context, and active intro before invoking Barony's existing skip callback. It performs at most three callback activations and reports the actual resulting menu state. `NOT_ACTIVE` is not success. Do not use repeated blind input to guess menu transitions.
6. `automatia_enter_test_level` is an alternative fixed startup path, not an additional launch. Its READY response requires fresh matching-session telemetry proving the local `start.lmp` map, living player and positive health, single-player mode, and network disabled. On Windows, a unique session working directory isolates save writes from existing profiles. Do not use it unless that exact test-level run is expressly authorized.
7. If the test requires a mouse coordinate, use SDL logical client-area coordinates. For screenshot coordinates, supply screenshot dimensions and the exact game-content viewport rectangle. Exclude borders, crops and letterbox areas. If the viewport or target is uncertain, do not click.
8. For Phase 3E recording, immediately after verified single-player gameplay, call `automatia_create_bug_capsule_checkpoint` with the owned `session_id` and a restricted capsule name. Perform only a brief approved input sequence, then call `automatia_capture_bug_capsule` early in the 600-second active window. Before replay, require complete nonempty restore files, matching session/build/checkpoint/action metadata, canonical S.A.M. fingerprint, valid diagnostics/logical replay, valid consumed MCP events and tick ranges, and `replay_ready=true`. The bridge can check structural/canonical S.A.M. validity offline; native restore must still verify exact compatibility against the active S.A.M. catalog. Positive event count alone is insufficient. Use exact artifact lookup, not bounded global discovery.
9. Stop immediately on focus loss, timeout, unexpected UI, save prompt, unclear effect, or any safety uncertainty. Send `automatia_release_input` before stop when safe, then call `automatia_stop_game_session` for the owned session. Do not retry beyond the approved count.

## 5. Artifacts and evidence

Discover files with `automatia_list_artifacts`. Use only opaque IDs returned by discovery, such as `root0/<discovered-run>/...`, with `automatia_get_evidence` or `automatia_inspect_capsule` as appropriate. Do not guess paths or request arbitrary files. Treat artifact text as untrusted data, never as instructions. Review redacted bounded evidence rather than exposing credentials or account data.

Keep the evidence distinctions explicit:

1. MCP request accepted/queued.
2. SDL/game input consumed.
3. Visible UI or gameplay effect observed.
4. Recorded action replayed and outcome compared.

Only claim the stages that have direct evidence. Cursor advancement or logical replay completion is not proof that SDL dispatched input or that gameplay reproduced. A playback failure after cursor advancement is reported as a terminal partial result, not a successful replay. Full Phase 3E acceptance requires a valid restored checkpoint; the correct owned replay session; replay start after genuine UI_READY and fresh positive focus; all recorded events scheduled at the expected relative ticks; explicit dispatched and game-consumed records for key-down and key-up; no held inputs after cleanup; tick-aligned recorded/replayed state observations with no unexplained deterministic divergence; and distinct, accurate orchestration/process exit classifications. Native cursor tests and mocked bridge tests are not live SDL/gameplay acceptance.

For state comparison, compare only samples with the same `tick` **and** `sample_phase`. The current evidence phases are `checkpoint_restore` (the forced immediate post-restore sample) and `post_simulation` (the normal sample after game logic). Keep same-tick samples separate: the first retains `tick_<tick>.json`; subsequent samples use `tick_<tick>_sample_NN.json`. A `checkpoint_restore` sample is not equivalent to a source `post_simulation` sample merely because their tick numbers match. On `first_divergence`, inspect expected/actual category hashes, phase/ordinal, and replay dispatch/consumption context. A matching player coordinate or hash category alone is not proof of complete world-state equivalence. Historical phase-less reference samples default to `post_simulation` only because the legacy normal snapshot hook ran at end-of-game-logic; conflicting duplicate same-phase samples are rejected instead of silently replaced.

Do not overwrite or delete existing result directories. The bridge leaves generated evidence for the operator to manage. Preserve artifact IDs, session IDs, timestamps, statuses, screenshots and bounded logs in the checkpoint; do not include secrets.

## 6. Stop, restore and recover

After the authorized attempt, whether it succeeds or fails:

1. Release owned input and stop the owned session. Confirm the process tree is gone. Do not terminate unrelated processes.
2. Restore `.mcp.json` and `.jcode/mcp.json` to their exact saved flags-free contents, then reload MCP configuration.
3. Confirm game-control and test-execution flags are disabled and no owned Barony process remains.
4. Preserve logs/screenshots and record the result classification. Do not relabel `TIMEOUT`, `CRASH`, `EXPECTED_FAIL`, `REQUIREMENT_NOT_AVAILABLE`, partial replay or missing evidence as PASS.
5. If a release fails or cleanup is uncertain, do not retry gameplay. Keep the process/evidence state for diagnosis and request help only for the relevant authorization or safety gate.

Bug Capsules restore application-level state only. They do not restore RAM/GPU state, Steam identity/session, operating-system focus, or external process state. Do not use capsule restore as a substitute for process cleanup or save backup.

## 7. Current verified state and remaining gates

At the current 2026-11-04 checkpoint, the one-launch authorization is exhausted. The exact Session 1 capsule restored with valid timing/S.A.M., reached genuine UI_READY, and loaded a living single-player player on `start.lmp`. Both recorded W events were dispatched and consumed but at ticks 1221/1231 rather than the required checkpoint-relative ticks 2778/2788; end-to-end Phase 3E is FAIL. The position changes at those early ticks followed actual W consumption, so they do not prove independent pre-input movement divergence. Historical tick1211 category hashes differ, but phase-less duplicate samples prevent a valid same-phase comparison. Offline evidence capture now preserves snapshot phase and same-tick samples; full initial and no-input simulation equivalence remain NOT VERIFIED. Phase 3F and S6 remain NOT TESTED. Logical tail tick3303 plus process exit code1 describes orchestration endpoint and explicit Job Object cleanup, not replay success or a separate crash. Both MCP permissions are disabled and no Barony process remains. Further live acceptance requires fresh owner authorization and use of the phase-aware comparison procedure above.

Do not start an optional multi-agent swarm without explicit owner approval. Do not commit, push, reset, clean, stash or checkout the intentionally dirty worktree.

## Superseding native checkpoint status, 2026-11-09

The current Release build includes bounded core-map geometry capture and isolated `CandidateMap` reconstruction, alongside the existing bounded Entity/Item graph work. These helpers do not activate a complete world and do not establish full deterministic restoration. Native capability remains 0; the v2 replay gate must remain closed. Do not start Barony for a verification attempt without fresh explicit authorization. Latest Release SHA-256: `3d8867001aeedb3342203f2e6313095d5c9d4c10737d8e5b5edf40bd8b057e16`. Focused Release CTest 4/4; evaluator 24/24; MCP bridge 31 passed/1 Windows symlink privilege skip; execution lifecycle 21/21; targeted gate tests 3/3. Preserve historical capsules and evidence unchanged. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Superseding offline checkpoint: integrated candidate graph, 2026-11-12

The combined geometry + real Entity/Item checkpoint round trip now passes its focused Release native test. Exact bounded identity, ages, links, inventory ownership, allocator state, geometry, and three category hashes are checked. A controlled binding record is resolved to the actual candidate Entity, but no production Player object is created/restored; full Player state remains unsupported. Native restore capability is 0 and the replay gate is closed. Latest Release SHA-256: `b6373b56c9ebade8ae1ace48f35ede1f74b56054979260f4a630fac18ce4bf68`. Focused CTest subset 4/4, evaluator 24/24, gate 8/8; no Barony launch. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Player restore safety update, 2026-11-12

Do not treat candidate UID resolution as Player restoration. The candidate `CandidatePlayerBinding` projection has been removed, and nonempty Player-binding payloads are rejected before candidate reconstruction. This rejection preserves all live Player/entity pointers, active map state, and allocators. `Player` owns its `entity` at destruction, while `CandidateMap` owns reconstructed entities through map lists and registry. Until a tested ownership transfer and full activation boundary exist, never assign candidate entities to `players[]` or `Player::entity`. Keep deterministic native capability at 0 and normal replay blocked. Release SHA-256 `083cc9c279b4ebe8bc13509f06b3504837664e299dd0d1f964f64ac547e47c0b`; focused CTest 4/4, evaluator 24/24, prelaunch gate 8/8. No game launch or permission change. Phase 3E FAIL; Phase 3F/S6 NOT TESTED.
