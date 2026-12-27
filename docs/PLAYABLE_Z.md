# Playable-Z

Last verified against `HEAD` `17d226ce` on 2026-10-13.

Playable-Z supports authored vertical map structure without conflating an
authored layer with the playable floor identity used by runtime behavior.

## Model

- A map may contain authored structural layers. `PlayableFloorID` identifies
  the playable floor used for player/entity state, collision, navigation,
  rendering visibility, and persistence.
- Geometry and metadata retain the authored layer relationship, including
  stairs/transitions, ceilings, lighting, structural map data, and generated
  children.
- Entities, players, followers, projectiles, dropped items, and path data carry
  floor-aware state where their behavior needs it.
- Save/load and persistent-world serialization preserve the floor mapping and
  related map metadata. Custom S.A.M. item data is preserved independently.
- ZED exposes layer switching, floor/stair editing, entity properties,
  model/rotation/offset data, save/load, and 3D preview paths.

## Current capability matrix

| Capability | Status | Verification |
| --- | --- | --- |
| Floor data and authored-layer mapping | AUTOMATED VERIFIED | Playable-Z characterization and source contracts |
| Structural geometry, ceilings, and visibility data | AUTOMATED VERIFIED | Characterization tests; no full graphical claim |
| Stairs and transitions | AUTOMATED VERIFIED | Deterministic transition/source coverage |
| Entity/player floor assignment | AUTOMATED VERIFIED | Entity, player, generated-child, follower, projectile, and item cases |
| Collision and vertical navigation | AUTOMATED VERIFIED | Vertical navigation and cross-floor path tests |
| Lighting behavior | STRUCTURALLY VERIFIED | Current source/characterization contracts; display-dependent acceptance pending |
| Save/load and persistent world | AUTOMATED VERIFIED | Save schema and Playable-Z persistence tests |
| Multiplayer synchronization | STRUCTURALLY VERIFIED | Local deterministic replay/capsule evidence; no external live session |
| Bug Capsules and state hashes | AUTOMATED VERIFIED | Capsule/evidence tests include Playable-Z state |
| ZED/editor workflow | STRUCTURALLY VERIFIED | Source and characterization coverage; pointer/spatial manual work pending |
| Full graphical runtime sequence | BLOCKED | CTest test is disabled by default on Windows |

## ZED multi-floor authoring update (2026-12-18)

**VERIFIED source/build improvement:** The ZED sidebar now shows the selected authored map layer and its structural role, then separately reports the corresponding playable-floor ID when that floor is registered, or `ID: not mapped` otherwise. The controls help now calls this map-layer navigation rather than describing it as wall-only. The `Ctrl+L` preview toggle is labeled `Tile Stack` to distinguish the tile-layer stack from sprite/entity visibility. With Tile Stack and Hover Text enabled, hovering an entity position on a lower displayed layer now shows its map-layer number alongside its name, without drawing overlapping lower-layer sprites. These are editor-visualization changes, not a new floor-selection model or a claim of graphical acceptance.

**VERIFIED bounded checks:** The Windows Steamworks Release `editor` target built successfully, and `playable_z_characterization` passed 1/1 with source assertions for the readout, unmapped-floor state, clarified labels, and lower-layer hover metadata. Pointer interaction and graphical/manual acceptance remain **NOT TESTED**.

**VERIFIED marker-pick improvement:** While choosing a playable floor for a dialogue marker, the editor now switches its visible map-layer preview to the authored layer registered for that floor. The floor-cycle controls update the preview and sidebar together. Finishing or cancelling the picker restores the layer that was selected before the picker opened, so this temporary navigation does not change the user's editing context. Invalid/unmapped floor entries are excluded from cycling. This fixes a mismatch where the selected marker floor could change while the editor continued showing a different layer.

**VERIFIED bounded checks:** Windows Steamworks Release targets `editor`, `custom_dialogue_document_tests`, and `playable_z_characterization_tests` built successfully in task `508199l91g`. CTest `custom_dialogue_document` and `playable_z_characterization` passed 2/2. Source assertions cover preview switching, restoration, and the visible picker hint. The rebuilt `editor.exe` is 2,774,528 bytes, SHA-256 `84F76189E4547101057BF461BE73319B3B8D2E840C2A2539D4A969FE7CBF3453`. Actual pointer interaction and graphical/manual acceptance remain **NOT TESTED**.

**VERIFIED stair-authoring boundary fix:** The virtual one-floor UP/DOWN palette choices now reject an authored layer when the existing source-floor mapping or adjacent destination would be outside the runtime-supported playable-floor range, and show the valid range in the editor message. For the current 32 authored layers and highest playable floor 29, UP placement is valid on layers 0–29 and DOWN placement on layers 2–30. The stair source-floor calculation is shared as a small constexpr helper and has direct boundary coverage. This does not change valid stair placement, multi-floor runtime behavior, existing property-edit behavior, serialization, or runtime fallback.

**VERIFIED bounded checks:** Steamworks Release targets `barony`, `editor`, and `playable_z_characterization_tests` built successfully in task `802392qhza`; `custom_dialogue_document` and `playable_z_characterization` passed 2/2. The focused test checks valid and invalid upper/lower boundaries plus malformed layer/delta inputs. Release cache confirms Steamworks and `BARONY_SUPER_MULTIPLAYER` ON, EOS and PlayFab OFF. `barony.exe` is 20,961,792 bytes, SHA-256 `352C8D88DF64EE899C58DD33531E4721C02E6A6139C062D89D120A929383EBB8`; `editor.exe` is 2,775,040 bytes, SHA-256 `A2B16618D36F53A21994F0A59225B2FE90EDF25B15FC7159D0F83A74D1422C1E`. Scoped `git diff --check` passed. Actual editor interaction and graphical/gameplay stair acceptance remain **NOT TESTED**.

## Playable-Z floor-classification cache fix (2026-12-18)

**VERIFIED gameplay/engine defect and fix:** `map_t::hasAuthoredPlayableFloorStack()` caches whether any nonzero floor is derived from the authored map-layer stack. Converting an existing floor to explicit copied geometry, or converting it back to a layer-derived floor, previously changed `derivedFromMapLayers` without invalidating that cache. The stale answer could keep lighting/render selection on the wrong legacy-versus-stacked path after the geometry mode changed. `ensurePlayableFloorGeometry()` now invalidates the cached classification on either mode transition. The existing runtime characterization now checks both conversion directions.

**VERIFIED bounded engine characterization:** The initial run exposed a separate fixture error: a round-trip stair faced north from the map boundary although its intended landing tile was south; the fixture was corrected to face south. After the cache fix and fixture correction, the existing `--automatia-stage4d-z3-transition-characterization` command passed (task `656257mxxo`, exit 0). This is a bounded pre-SDL engine characterization, not graphical lighting or player-interaction acceptance. The Windows CTest entry remains disabled by the existing `BARONY_ENABLE_GRAPHICAL_RUNTIME_CTEST=OFF` policy. Release `barony.exe` is 20,961,792 bytes, SHA-256 `66C0A0386EA5FA64656B06183366152BC789C295C0FFE7D17DA79D275B8209FC`; Steamworks and `BARONY_SUPER_MULTIPLAYER` are ON, EOS and PlayFab are OFF. Scoped `git diff --check` passed.

**VERIFIED source-level explicit-FLOR preservation fix:** `assignActions()` previously called `ensurePlayableFloorGeometry(..., false)` for every entity assigned to a nonzero floor. On a map whose existing floor came from an explicit FLOR chunk, that could replace its independent tile geometry with an authored-layer-derived view. Map setup now refreshes missing and already-derived floors but leaves a valid explicit FLOR floor untouched. The existing Playable-Z source-contract test checks that the explicit-floor guard encloses the refresh call. The first CTest attempt exposed an incorrect single-line marker in the new source assertion; after correcting that test-only marker, `playable_z_characterization` passed 1/1 in task `210126gxbs`. The Steamworks Release `barony` and characterization targets built successfully in task `107037fio7`; the characterization test target was rebuilt after the marker correction in task `188659c5iz`. The bounded pre-SDL engine characterization also passed on the rebuilt game in task `1498542qic`. `barony.exe` is 20,961,792 bytes, SHA-256 `6DB73C82ACDC568A43BAE3FF22E6AEBD1FEFA5CF69EB16400B6FB1C415E06D1F`; Steamworks and `BARONY_SUPER_MULTIPLAYER` are ON, EOS and PlayFab are OFF. `BARONY_ENABLE_GRAPHICAL_RUNTIME_CTEST=OFF` remains unchanged. Actual explicit-FLOR map loading through graphical `assignActions()` and player collision/visibility remain **NOT TESTED**.

**VERIFIED behavior-level floor-preparation policy:** The preservation/refresh decision now lives in `map_t::ensurePlayableFloorGeometryForEntity()`, the production helper called by `assignActions()`. The existing bounded engine characterization verifies that a derived floor refreshes after its authored tile changes, an explicit floor retains a distinct tile value through entity preparation, and a missing floor is created as a layer-derived floor with the authored tile. Steamworks Release `barony` and `playable_z_characterization_tests` built successfully in task `564800ffxz` (exit 0); after restoring unrelated escaped-newline literals touched during line-ending normalization, `barony` was rebuilt in task `9484081kve` (exit 0). Focused CTest `playable_z_characterization` passed 1/1 in task `984060zr25` (16.25 seconds), and bounded pre-SDL `--automatia-stage4d-z3-transition-characterization` passed in task `9883127imt` (exit 0). Final `barony.exe`: 20,963,328 bytes, SHA-256 `2B330A5A3C03F268CCD0331CF2EEF0B411E13E18AEDBC6ED5B3FB813E94FE316`. Cache confirms Steamworks and `BARONY_SUPER_MULTIPLAYER` ON, EOS and PlayFab OFF. This tests the production preparation policy, not full `assignActions()` map loading, graphical collision, or visibility; those remain **NOT TESTED**.

## Normal startup and floor-mode persistence (2026-12-18)

**VERIFIED production map-load behavior:** A disposable V4.9 map was loaded through normal isolated offline game startup, not `/loadmap`. Its player start had layer-0 ELYR provenance and explicit floor-1 EFLR membership. After full `assignActions()`, real scripted movement advanced the player from `(56,88)` to `(91.860563992448,88)` and stopped against the X=6 wall present only in FLOR geometry. The game reported 1 passed/0 failed and exited 0. Evidence is under `%TEMP%/playable-z-flor-2kk1snau`. The wrapper failed afterward while printing Unicode, not during gameplay. This verifies the tested placement and collision path, not every entity type or graphical lighting/transition combination.

**VERIFIED map persistence fix:** LMP save/load previously discarded `derivedFromMapLayers`, so a saved derived collision slice could reload as an independent rendering/lightmap world. Optional `FDRV` metadata now preserves derived-floor identity without changing the FLOR tile payload or explicit-floor classification. Its payload is a little-endian `uint32` count followed by that many `int16` floor IDs. The decoder rejects duplicate metadata, duplicate IDs, nonexistent/Z0/out-of-range floors and count/length mismatches. Unknown chunks remain skippable by older readers. Maps without `FDRV` retain the existing explicit classification, rather than guessing from geometry equality. This does not retroactively recover missing classification in older files.

The existing bounded map roundtrip suite reproduced the defect before the fix and passes afterward, including explicit-floor preservation, derived shared-render geometry selection, malformed metadata and missing-metadata compatibility. Game/editor Release builds and focused CTest passed. Graphical appearance remains a separate acceptance requirement.

**VERIFIED mod lighting query fix:** `sam_get_light_at` now samples the active playable-floor lightmap and structural slice for shared/AI queries. A valid player-camera query samples that player's floor and canonical structural light slice. Previously both forms read the legacy Z0/layer-0 buffer, so a mod could receive unrelated downstairs brightness while upstairs. Existing explicit-floor (70 versus Z0's 20) and derived-slice (90) regressions reproduce the old defect and pass with the fix. The shared-versus-camera slot policy and fortress/shadow reduction math are unchanged. These are numeric engine checks, not proof of displayed lighting appearance.

**VERIFIED normal-startup numeric controls:** A matching base-floor game crosses the absent FLOR-only wall while its camera light remains zero. The explicit-floor game stops at that wall and reads torch light 165, with base light zero. A derived-floor map carrying `FDRV` also passes full startup, wall collision and canonical structural-slice camera light (140, base zero). These are normal production games, not live map replacement or helper-only checks.

**VERIFIED endpoint lifetime fix:** A legacy ladder reused as a ZTRN endpoint previously deleted itself when its zero-initialized generic skill[6] was interpreted as an east-wall attachment requirement. Attachment checks now apply only to authored nonzero-delta decoration stairs. The existing engine characterization calls the actual behavior and verifies both legacy endpoint survival and required-wall deletion for an authored stair. Live ordinary-Use acceptance is still under investigation and is not implied by that bounded result.

## Historical issue status

The old generated-map `assignActions(map_t*, ...)` crash path was addressed by
separating authored-layer handling from generated-floor routing. Current source
contracts and deterministic characterization pass. Status:
**STRUCTURALLY ADDRESSED BUT NOT LIVE-VALIDATED**.

Current deterministic coverage also exercises the historically sensitive areas:

- previous-floor visibility and floor-aware rendering data;
- lighting/ceiling and structural propagation contracts;
- stair decorations, properties, transitions, and offsets;
- model selection, rotation, multipart/generated child floor assignment;
- death-camera structural Z;
- projectile, item, follower, and path behavior across floors.

These tests establish application-state and serialization behavior, not every
possible graphical combination. The old notes should not be read as a current
claim that every visual issue is open or every visual sequence is live-fixed.

## Acceptance boundary

`playable_z_characterization` is runnable and passes. The Windows CTest
registration for `playable_z_runtime_characterization` remains disabled unless
`BARONY_ENABLE_GRAPHICAL_RUNTIME_CTEST=ON`; its existing CTest comment describes
a full graphical loop, but `main()` dispatches the explicit
`--automatia-stage4d-z3-transition-characterization` argument before normal
network/game initialization. Direct invocation runs a bounded synthetic engine
characterization and exits. Its PASS does not establish graphical visibility,
lighting appearance, editor interaction, or full gameplay acceptance.
