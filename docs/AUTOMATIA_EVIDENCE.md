# Automatia evidence and state hashing

## Current bounded evidence projection addendum: 2026-12-07

Non-player `Stat::player_lootbags` is now captured as bounded pointer-free evidence. Each record retains the map key, spawn coordinates, `spawnedOnGround` and `looted` flags, and the stored ordered vector of exact copied Item values, including `ownerUid` and `interactNPCUid` reference fields. Lootbag Item values are not counted as unique global owners: during a death/drop transfer they may temporarily share a UID with an Item still present in a source container. Capture marks the projection invalid if a value carries a non-null Item list-node backlink, and caps the capture at 65,536 bags and 65,536 total Item values. Per-bag Item order is deliberately hashed because `emptyLootingBag` consumes stored values in sequence; bag records are canonicalized independently of map iteration order. ENTITIES hash v13 includes these values and capture count/validity/truncation; versions v1-v12 preserve their established contracts. Canonical diagnostics schema v12 reports bounded bag metadata and Item fields, including owner/interact-NPC UIDs, while digesting stable IDs rather than exposing their raw strings. This is evidence only: it does not resolve global ownership aliasing or enable restore, and `runtime_restore_supported` remains false.

Non-player `Stat::PLAYER_LVL_STAT_BONUS` and `PLAYER_LVL_STAT_TIMER` are now copied in full into pointer-free evidence arrays. `Entity::increaseSkill` and `applySkillDelta` update level bonuses, so these values can affect non-player behavior. ENTITIES hash v14 includes both ordered indexed arrays and uses them in duplicate-entity ordering; v1-v13 retain their previous contracts. Canonical diagnostics schema v13 reports bounded values and counts. This remains evidence only: the projection is still partial, full-runtime capsules continue rejecting non-player Stat evidence, and `runtime_restore_supported` remains false.

Non-player `Stat::magic_effects` now has a pointer-free bounded active-spell evidence projection. It records the ordered list and recursively captured spell elements with limits of 128 spells, 4,096 elements, and depth 32. Malformed topology, unsupported channelled ownership, invalid scalar/name values, or exceeding a limit fails closed. Canonical ENTITIES hash v12 includes active spell state and capture-valid/truncated markers; versions v1-v11 preserve their prior contracts. Diagnostics schema v11 emits bounded spell state digests, count and capture status, never raw spell names or pointer values. This is evidence only and does not restore non-player Stat state. The closed restore gate, protected-test exclusions, and independent replay status are recorded in `AI_CHECKPOINT.md`.

Non-player `Stat::monster_sound` diagnostics now expose only observation availability, channel-pointer presence, and sampled playing state. These booleans are never direct hash payload fields. Hash versions v1-v10 omit them from entity ordering; for strict compatibility, v11 retains its historical entity tie-break behavior. Hash v12 excludes sound observations from entity ordering while including the newly hashed owned-item and active-spell state. Diagnostics schema v9 uses the observation as a deterministic serialization tie-breaker. The backend pointer is not serialized or reconstructed. Source inspection confirms that `actMonster` sound-channel presence gates a branch with local RNG calls, so resetting or fabricating a channel would not preserve behavior. The configured Release validation used OpenAL. This does not enable non-player Stat restoration or change the closed native restore gate; see `AI_CHECKPOINT.md` for test results, binary fingerprints, and remaining Phase 3E limits.

Non-player Stat owned-item state is now included in the bounded projection as evidence, not as a restore capability. ENTITIES hash v11 incorporates the ordered Item values from `Stat::inventory` and `void_chest_inventory`, detached equipment values, item counts and capture status, plus the ten equipment-slot container/ordinal bindings. Hash versions v1-v10 retain their prior field contract. Canonical diagnostics schema v10 emits at most 256 values per owned-item collection, including detached equipment, plus counts and slot bindings; malformed, clipped, or invalid captures make diagnostics incomplete. Production capture validates list and Item backlinks and limits each source list to 65,536 nodes. Detached items are deduplicated only within the sample and no process address is serialized. These records remain partial: lootbag/global ownership links and native linked-list reconstruction are not established, so generic non-player Stat restore remains disabled. Active/magic-effect spell evidence is added separately in the v12 addendum above. See `AI_CHECKPOINT.md` for verified build, CTest, binary fingerprints, and remaining Phase 3E limits.

Non-player `Stat::itemLastDegradeTick` is included as a bounded diagnostics-only projection. Canonical ENTITIES hash v10 incorporates sorted exact `ItemType`/tick pairs and capture-validity markers; earlier hash versions retain their established field contract. Canonical diagnostics schema v8 emits a bounded sorted prefix, count, and validity/truncation status. Invalid or oversized captures fail closed, and diagnostic clipping marks the projection incomplete. This does not make non-player Stat state restorable. The full-runtime state still declares `runtime_restore_supported: false`, and the native restore gate remains closed. Release focused tests and the exact standing-authorized production-generated progressed-restore CTest #55 passed; see `AI_CHECKPOINT.md` for task IDs, binary fingerprints, and scope limitations.

Non-player Stat ranged accuracy (`lastTarget`, accuracy, and `lastTick`) is captured as diagnostics-only Entity evidence. Canonical ENTITIES hash v9 includes the tuple and canonical diagnostics schema v7 exposes the same values; versions before v9 preserve their established hash field contract. This does not make the partial non-player Stat DTO restorable. Full-runtime capsule state continues to declare `runtime_restore_supported: false`, and the native full-state schema gate remains closed. The focused Release regression suite and the registered generated progressed-restore CTest #55 passed after the v9 category descriptor and shared-fixture contamination corrections; see `AI_CHECKPOINT.md` for exact task evidence, hashes, configuration, and scope limitations.

## Superseding canonical diagnostics addendum: 2026-11-08

Canonical state hash version 1 is unchanged. State files now include an additional `canonical_diagnostics` projection, schema version 1, at each persisted snapshot. The projection is diagnostic only and never substitutes for the root/category hashes or acceptance comparison. It carries the exact tick and lifecycle phase, deterministic sorted rows, per-category record counts, collection limits, and explicit `complete`/`truncated` indicators. Limits are 128 entities, 128 inventory entries, 32 RNG streams, 512 Playable-Z features, and 128 bytes per exported identity string. Exceeding a limit or capturing a truncated entity text field marks the projection incomplete; no missing field is fabricated. Entity text itself is not exported, only its captured-size/truncation status and a digest.

The diagnostic projection exposes the existing canonical hash inputs for `ENTITIES`: effective persistent/runtime identity, kind, sprite, floor/layer, ticks, transform, velocity, parent identity and IDs, skills, floating skills, flags, and a digest of the captured text. Runtime UIDs remain visible because they are part of the current identity/order contract when persistent IDs are absent and are also used for parent/tie-break data. For `INVENTORY`, it exposes container provenance plus stable/runtime identity, type/status/beatitude/count/appearance/UID/coordinates/identified state. The current hash flattens inventory and equipment together, so container provenance is diagnostic metadata, not a new hash input. `PLAYABLE_Z` includes player floor/layer, sorted feature strings, and ordered entity identity/floor/layer associations. `RNG` includes stream name, seeded/seed-size/index/bytes-read metadata and the exact seed/buffer bytes with digests. No canonical field was removed, normalized differently, or filtered to force hash equality.

The historical simplified state projections cannot be retroactively enriched. Their 515/515 divergence remains a proven hash-level result, while field-level causes for those old samples remain unavailable. The new evidence can attribute future mismatches only when both independent source and candidate projections are complete and schema-compatible. A `checkpoint_restore` sample is not equivalent to source `checkpoint_boundary`; exact tick and phase identity remain mandatory. The first intended comparable sample after restore is the matching `post_simulation` boundary at the same logical tick, after map activation/entity registration and the first `gameLogic()` update. This phase rule does not imply equality; hashes and fields still decide.

Focused Windows Release evidence CTest passes 1/1 with assertions enabled, including field mutations for entity, inventory, Playable-Z and RNG hashes/projections, ordering stability, schema/phase identity, truncation and bounds, persisted diagnostics, and the restore-versus-post-simulation phase distinction. The first-post-step phase regression exercises the production evidence controller and snapshot serialization, but uses a controlled snapshot model rather than invoking the full engine map-activation routine. Performance impact has not been live-measured; diagnostics are attached to persisted evidence snapshots, are collection-bounded, and do not run an additional per-frame hash loop. Source and replay should record them at matched configured sample points.

The current rebuilt Release executable is `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac` (Steamworks/15-player ON, EOS/PlayFab OFF). This is not the historical reference-pinned executable and must not be used with that reference. No Barony process was launched; MCP configs remain byte-identical and disabled. A new independent source recording is ready to be proposed as a separate supervised acquisition, with full projections and a phase-aware coverage manifest. That authorization would cover only source acquisition, never the later replay.

Last verified against `HEAD` `17d226ce` on 2026-10-13.

## Evidence layout

An enabled run writes a result directory containing versioned metadata,
timeline events, process logs, assertions, optional screenshots, snapshots,
and state/hash records. The runner requires the artifacts requested by the
definition and rejects an incomplete result.

Evidence is opt-in through `--automatia-results` and related options. Ordinary
gameplay does not create evidence directories.

## Hashes

Hash format version is 1. Current categories are `PLAYER`, `WORLD`, `ENTITIES`,
`INVENTORY`, `PLAYABLE_Z`, `RNG`, `MAP`, and `GAMEPLAY_TIMERS`. Exact hashes use
raw canonical numeric representation with signed zero normalized and NaNs
canonicalized. Diagnostic hashes round finite floating values to four decimals.

Canonical collection order is independent of pointer address, allocator order,
unordered-container iteration, OS/graphics/Steam handles, thread IDs, and
wall-clock values. Entity, inventory, and RNG order keys include all hashed
fields needed to break duplicate identity ties; this is important for malformed
or synthetic duplicate records.

## Divergence

At hash intervals the controller writes root/category hashes, compares reference
state when requested, records the first-known divergence, and evaluates explicit
assertions. A final hash is required for definitions that request hashing.

## Current verification

Evidence format/hash tests and the current-binary evidence suite pass. The
canonical-ordering regression covers duplicate entity, inventory, and RNG
identities. Evidence does not by itself prove graphical output, headset state,
Steam state, or external network timing.
