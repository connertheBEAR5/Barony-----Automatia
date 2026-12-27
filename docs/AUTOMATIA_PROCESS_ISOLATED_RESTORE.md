# Process-Isolated Phase 3E Restore Feasibility

Date: 2026-11-09

## Conclusion

A disposable, newly spawned process is a viable failure-containment boundary for Phase 3E. The production MCP `Games.start()` path refuses a second live owned game session, creates a unique per-session `mcp-game/<uuid>` directory, launches the configured executable as a child of a `ProcessTree`, and on Windows owns it in a Job Object configured with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`. It sets the session directory as the working directory. Barony initializes Windows `outputdir` to `./`, so save/config-style relative outputs are rooted in that session directory for this launch path. MCP passes the licensed data directory explicitly as read-only input in this workflow. Capsule restore rejects network replay and sets single-player mode before initialization. These facts establish strong process and working-directory isolation for this MCP Windows path, not universal proof that every engine subsystem avoids external writes.

This means Phase 3E does not fundamentally need rollback to the prior world if restoration is performed only in a newly owned disposable process, external writes are constrained, and any failure prevents readiness and ends that process. It does not make `WorldState::activate()` atomic, nor does process isolation make an incomplete or corrupt restore correct.

## Lifecycle and failure boundary

MCP validates the executable/reference/capsule before `ProcessTree.spawn()`, creates unique session evidence and fixture paths, re-hashes pinned inputs immediately before process creation, then reads framed stdout readiness records. The native capsule preparation happens in Barony startup before `doNewGame(false)` and before the main loop. `automatiaFinishBugCapsuleRestore()` runs after native initialization but before the loop that advances gameplay and before UI_READY is emitted. MCP sends no gameplay command until UI_READY. The full-state v2 path currently fails closed during preflight with “whole-world native reconstruction is unsupported”; the bridge also keeps deterministic capability at zero, so this unsupported mode cannot spawn through the normal replay route.

Native restore failures now explicitly disable keyboard/mouse automation, cancel queued action playback, publish a detailed diagnostic restore failure, set `mainloop = 0`, and emit lifecycle `FAILED` only after failure evidence is completed and the loop is stopped. The MCP output reader records FAILED, does not signal its UI_READY event, marks startup failed, and terminates the owned process tree. A failed restore therefore cannot fall through into the normal main loop or activate replay inputs. This is a startup fatal-error/reporting improvement, not successful full-state restoration.

## Remaining constraints

- Current native restore code does not implement complete full-state world/player/floor/RNG restoration. Capability stays 0 and normal Phase 3E preflight stays blocked.
- Failures after `doNewGame(false)` may have mutated in-memory state, but the process is disposable. This is acceptable only once all writes are proven session-local or otherwise non-destructive.
- The MCP Windows path's per-session CWD and Job Object are verified in source and tests. Other launch paths/platforms need separate proof.
- On successful restoration, full lighting/lightmaps, visibility/chunks, pathfinding, player binding, audio/ambience, and Playable-Z initialization must still complete and validate before readiness. A startup process boundary does not permit skipping these systems.
- Ordinary `WorldState::activate()` remains non-transactional for in-process map transitions and must retain its existing behavior and guards.

## Offline verification

Added native source-contract checks that require fatal startup restore failure handling to disable input and action queues, emit FAILED before UI_READY, retain detailed evidence, and stop the startup loop. Added MCP game-control regression `test_native_restore_failed_readiness_is_not_ui_ready_and_terminates_owned_process`, exercising FAILED framing, no readiness signal, and owned-process cleanup.

Windows Release build succeeded with Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15 total slots), EOS/PlayFab OFF. Focused CTest: 4/4 (`automatia_restore_lifecycle`, `automatia_entity_deletion_lifecycle`, `automatia_ui`, `playable_z_characterization`). Python: Phase 3E evaluator 24/24; MCP bridge 31 passed, 1 skipped because Windows symlink privilege was unavailable; execution lifecycle 21/21; game-control 89/89. `git diff --check` passed with only line-ending normalization warnings. Release executable SHA-256: `573acc6c8c67ed70dc6b32117b5da76f3043b5a84429e0134cf41728f5f3d457`.

No Barony process was launched. MCP configs remain byte-identical and permissions unchanged. Native deterministic restore capability remains 0; Phase 3E FAIL; Phase 3F/S6 NOT TESTED.

## Bounded geometry progress, 2026-11-09

Core `map_t` geometry is now captured as an explicitly scoped bounded subprojection and can be reconstructed into an independently owned `CandidateMap`. This does not change the startup failure boundary or establish complete startup restoration. Keep native capability 0 and do not authorize replay on the basis of schema validation or bounded fixture success. External write containment and complete Player/entity/RNG/derived-state restoration remain blockers.
