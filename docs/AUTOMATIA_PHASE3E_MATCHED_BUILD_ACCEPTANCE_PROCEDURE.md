# Phase 3E matching-build replay acceptance procedure

**Status: BLOCKED, preparation only.** This procedure defines the evidence and bounded sequence required for a later authoritative source-capture/replay attempt. It does not grant permission to launch Barony, capture a capsule, or replay one. The protected CTest is now evidence-driven but remains BLOCKED without an explicitly selected, complete matching-build session manifest. No live game or MCP game-control operation was performed for this preparation.

> **Registry/provenance supersession note, November 27, 2026:** Historical CTest numbers and executable hashes below describe the procedure’s original verification and must not be reused as current identifiers. Resolve current tests by exact registered name. In the current `build-codex-master-steam` Release registry, `automatia_real_first_tick_equivalence` is protected CTest #51; `automatia_production_generated_lightball_restore` (#53) and `automatia_production_generated_progressed_restore` (#55) remain excluded pending their eligibility gates; `automatia_production_generated_multislot_restore` is #54. The latest pre-continuation verified `barony.exe` fingerprint was `0D76655DB14200119E5EFE6FFCFB83C305453AC54D3E74C1E622FE18D194B561`, recorded in the current top section of `docs/AI_CHECKPOINT.md`. Any subsequent build requires a fresh fingerprint. This note does not authorize protected tests or live gameplay.

## Verified blockers and compatibility findings

1. **The protected test `automatia_real_first_tick_equivalence` is evidence-driven and fail-closed.** When Python is available, `CMakeLists.txt` registers the exact test name to invoke `tools/automatia_phase3e_acceptance.py --protected-ctest`. It requires `AUTOMATIA_PHASE3E_SESSION_MANIFEST` to identify the exact absolute project-local `phase3e_session_manifest.json` and `AUTOMATIA_PHASE3E_RESULT_OUTPUT` to identify a new absolute result path. It reads only evidence selected by that manifest, then delegates all acceptance predicates to the authoritative evaluator. It never searches historical artifacts. With no selected evidence manifest, it returns `BLOCKED` and CTest fails closed. The no-evidence run of the then-registered CTest #49 was verified separately on 2026-11-23. Do not treat a fixture PASS as its result.
2. **The bridge cannot launch deterministic replay for the current capture schema.** Native capture emits full runtime schema 22 and canonical hash contract v5, but the captured field `runtime_restore_supported` is `false`; the bridge requires it to be `true` and keeps `NATIVE_FULL_STATE_RESTORE_SCHEMA_VERSION = 0`. The native implementation does not provide complete full-state runtime restoration. Bounded production restore tests do not establish that capability.
3. **The November 5, 2026 recording capsule is not current-schema replay input.** Its manifest is capsule/replay version 1 and its checkpoint is `checkpoint_version: 1` with legacy state schema 4 and one Player slot. It has no schema-22 `runtime_state` or multi-slot `player_slots` projection. Its report proves recording, input observation, capture, and static readiness only, not native restore or replay. The preserved observation identifies W-down at tick 1396 in `SDL_PollEvent`, but W-up at tick 1397 was released at a runtime safety boundary, not verified SDL dispatch/consumption. Do not count that release as a consumed replay input.
4. **That capsule also has a source executable provenance conflict.** `supervised_recording_observation.json` records source SHA-256 `ff02bc219f3253c1f591a17cf2edc0dc279cb51e1b2ff8a925d99ce47d90b971`; the preserved coverage manifest's `approved_executable_sha256` is `de49706b9173c156c967214de8f3e7cfdc9eddb9c1367d5ab3ec9fce66a9e161`. The observation and coverage timeline/action/component hashes are otherwise present, but the two executable fingerprints disagree. It cannot establish a matching-build acceptance pair.
5. **The November 8, 2026 exact replay is historical failure evidence, not current-build acceptance.** Its source and replay were both pinned to `b88ab87c7f98c9e04320ea987ad2d06b180e9880e6ba27433579dd46c9b763ac`. The report confirms native restore, UI readiness/focus, and 2/2 input dispatch/consumption, but canonical state diverged at all 525 required post-simulation points, earliest tick 579. It must remain FAIL and must not be combined with another build's source data.
6. **The current Release executable is a different artifact.** Its freshly verified Windows Release SHA-256 is `54FFB4E8583AFECED98883EFD265089DE6DFBCEE77AF245B27E14350DD2230F8`. No authentic matching-build independent source capsule/timeline and successful replay session manifest exists for this executable.
7. **The generated paired CTest is narrower than authoritative replay.** It runs production source and restored paths for fixed-seed authored Player-Start and generated Start Map fixtures, executes a genuine production tick, and compares supported canonical fields, RNG, generated Torch/resource state, and teardown. It is not an authentic saved capsule replay, does not replay the captured action stream through the MCP-owned live process, and does not compare a replay timeline against an independent source recording. It remains valuable fixture evidence only.

## Provenance repair in this preparation

Coverage format version 2 now requires an independently recorded source executable SHA-256, the approved replay executable SHA-256, and the canonical source-session observation path plus its SHA-256. The bridge prelaunch validator and authoritative evaluator require the source observation, its session identity, its recorded executable hash, and the coverage pin to agree. The historical version-1 coverage file and capsule were not edited. A regression now confirms that the preserved source/coverage hash conflict is rejected. The bridge's expected emitted runtime schema is aligned to 22 and hash contract v5, while native restore capability remains 0 and replay remains blocked.

This strengthens provenance validation. It does not manufacture a source recording, change canonical comparison, or enable replay. The protected CTest now delegates to the existing evaluator for the explicitly selected canonical session manifest. Without matching complete evidence it returns BLOCKED, not PASS.

## Preconditions before requesting any live run

All of these are required before source capture or replay can produce meaningful Phase 3E evidence:

- Implement and independently validate native full-state schema-22 restoration so a real captured checkpoint can safely advertise `runtime_restore_supported: true`. Keep the bridge capability at 0 until that evidence exists. Do not merely flip either flag.
- The protected CTest integration is implemented. Retain its evaluator-backed checks and verify it with authentic future source/replay evidence. It must continue failing closed for missing, stale, synthetic, mismatched-build, incomplete, or non-PASS evidence. Do not weaken its acceptance criteria.
- Produce a new schema-22 capsule and a version-2 coverage manifest only after the above is in place. The November 5 and November 8 historical evidence cannot be relabeled or reused as current-build evidence.
- Verify the selected Release cache still has Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 slots), EOS OFF, and PlayFab OFF. Do not build or replace the executable between source capture and replay.

## Bounded matching-build run sequence after those preconditions

The following is a plan, not an executed run. It requires a fresh explicit authorization for **two separate owned single-player sessions**: one source capture and one capsule replay. If MCP is used, each launch also requires the already-defined game-control startup gates and exact per-operation confirmation. Current MCP configuration must remain disabled unless and until the operator explicitly authorizes and enables it.

### 1. Freeze and fingerprint the Release executable

From the repository root, verify the Release cache settings and compute the hash of `build-codex-master-steam/Release/barony.exe` with `Get-FileHash -Algorithm SHA256`. Preserve that binary unchanged for the complete attempt. Record the same lowercase SHA-256 in the source recording observation, version-2 coverage manifest (`reference_executable_sha256` and `approved_executable_sha256`), and replay session manifest. The evaluator must reject any difference, including a rebuild between the two sessions.

Also pin the recording-room fixture, capsule components, source timeline, and the source observation itself. Version-2 coverage must include the canonical source observation path `automatia-tests/results/mcp-game/<source-session-id>/supervised_recording_observation.json` and its SHA-256. Keep all outputs in newly created unique session directories. Never overwrite existing evidence.

### 2. Capture an independent source run

Launch one owned, bounded, single-player source session with the exact frozen Release executable and approved licensed data directory. Keep multiplayer/network, Steam lobby, VR, and unrelated gameplay out of scope. Require `UI_READY`, fresh positive SDL/native focus, and a live local Player before recording.

Record the source timeline and state projection at the declared checkpoint boundary and at every required `post_simulation` tick/phase. Arm and capture the Bug Capsule through the supported checkpoint/capture operations. Record the complete capsule component hashes, checkpoint tick, map/seed, active Player/Stat roster, inventories/equipment/hotbar bindings, entity/item identities and UID allocators, timers/ages, and all required RNG streams. Confirm the capture reports schema 22, hash version 5, and complete state. Do not claim deterministic restore support until the native implementation has passed the full restore contract.

Record real input events with their simulation tick, sequence, frame, and event phase. Preserve distinct evidence for queue acceptance, actual SDL dispatch/consumption, and safety-boundary releases. A queued action is not consumed input; a safety-boundary key release must not be described as SDL event-loop consumption. Preserve source focus and UI readiness evidence.

Generate or validate the version-2 coverage manifest only from that independent source session. It must bind the capsule action stream and components, fixture, timeline and source executable observation hashes, define exact required `(tick, phase)` points and event timing, and state exact root-plus-category comparison. Pin the manifest SHA-256 before replay.

### 3. Replay the authentic capsule with the exact same binary

Start a second owned, bounded single-player session using the unchanged frozen executable, the exact capsule manifest ID, and the exact version-2 coverage-manifest ID and SHA-256. Require successful native schema-22/hash-v5 restore before `UI_READY`; verify the restored map identity/seed, every required Player/Stat slot, inventories/equipment/hotbars, entity/item UIDs and allocators, RNG streams, and required timers/ages against source capture.

Replay the recorded action stream. Require each event to be scheduled, dispatched, and consumed in the specified order and at the exact recorded simulation tick; collect the native SDL/input-consumption evidence and focus/UI readiness. Compare canonical root and every required category only at matching absolute ticks and identical phases. Checkpoint-boundary state must only compare with checkpoint-boundary state; source `post_simulation` points must compare with replay `post_simulation` points. Missing points, extra points, phase shifts, category omissions, or any hash difference are FAIL, never PASS.

Bound startup at 180 seconds and the active session at 600 seconds. Stop the owned session, release owned inputs, and require a terminal cleanup record with no surviving process, no held input, and all evidence retained. Preserve TIMEOUT, CRASH, FAIL, BLOCKED, and missing-evidence outcomes distinctly.

### 4. Evaluate and revalidate without replacing evidence

Use the bridge's existing `tools/automatia_phase3e_acceptance.py` integration to generate its per-session manifest and result, then independently rerun the evaluator only with evidence paths from that exact session. The CLI contract is:

```powershell
python -B tools/automatia_phase3e_acceptance.py `
  --repo-root . `
  --capsule-actions <capsule-directory>\mcp_actions.json `
  --coverage <source-session-directory>\reference\manifest.json `
  --candidate-timeline <replay-session-directory>\evidence\<run-id>\timeline.jsonl `
  --native-result <replay-session-directory>\phase3e_native_result.json `
  --bridge-terminal <replay-session-directory>\bridge_terminal.json `
  --stdout <replay-session-directory>\stdout.log `
  --session-manifest <replay-session-directory>\phase3e_session_manifest.json `
  --output <new-unique-path>\phase3e_acceptance_recheck.json
```

After the exact replay session is fully finalized, create the canonical `phase3e_session_manifest.json` and choose an unused absolute result path. From PowerShell, set the exact evidence path and new output path, verify the output is absent, run CTest #49, and always clear both environment variables:

```powershell
$manifest = (Resolve-Path '<absolute path to this session phase3e_session_manifest.json>').Path
$result = '<new absolute path to phase3e_acceptance_result.json>'
if (Test-Path $result) { throw 'Acceptance result path already exists' }
$env:AUTOMATIA_PHASE3E_SESSION_MANIFEST = $manifest
$env:AUTOMATIA_PHASE3E_RESULT_OUTPUT = $result
try {
    ctest --test-dir build-codex-master-steam -C Release --output-on-failure -R "^automatia_real_first_tick_equivalence$"
    if ($LASTEXITCODE -ne 0) { throw "Protected acceptance CTest failed with exit code $LASTEXITCODE" }
}
finally {
    Remove-Item Env:AUTOMATIA_PHASE3E_SESSION_MANIFEST -ErrorAction SilentlyContinue
    Remove-Item Env:AUTOMATIA_PHASE3E_RESULT_OUTPUT -ErrorAction SilentlyContinue
}
```

The evaluator reopens and hashes the evidence rather than trusting the prior result. It emits auditable `PASS`, `FAIL`, `BLOCKED`, `TIMEOUT`, or `CRASH`. Only `PASS` returns CTest success. If the manifest or output path is absent, invalid, stale, synthetic, or mismatched, CTest must fail closed. The current verified build has no authentic matching-build session manifest, so its protected CTest remains BLOCKED. The current CTest is no longer an unconditional placeholder.

## Authorization required

No live session was started in this preparation. To execute the later sequence, the operator must explicitly authorize both a bounded independent source-capture session and a separate bounded matching-build replay session, including use of game-control MCP if that interface is selected. The existing bridge requires both `--enable-game-control` and `--developer-authorized-game-control`, plus exact `START GAME SESSION` for the source session and `START CAPSULE REPLAY` for replay. Do not enable those flags or call any mutating game tool until that authorization is given. Passing the protected CTest or setting `runtime_restore_supported` also requires the code-level preconditions above, not just live-run authorization.

## Current readiness decision

**Phase 3E cannot proceed to final acceptance yet.** The provenance validator and evaluator-backed protected CTest are regression-tested, but native deterministic restoration remains unproven. Captured `runtime_restore_supported` remains false and MCP native schema support remains 0. Protected CTest #49 correctly returns **BLOCKED** unless explicitly supplied with complete, matching, authentic source/replay evidence. No such evidence exists for the current Release executable. The historical capsules are diagnostic evidence only. No change in this document authorizes a live launch.
