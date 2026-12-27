# Phase 3E Live Replay Verification Report - 2026-11-04

## Offline pre-input divergence audit addendum (2026-11-04, no game launch)

No Barony process was launched. The preserved Session 1 capsule and historical timelines were read-only. The capsule's serialized tick-1211 player state is position [88,136,-1], zero velocity, yaw/pitch/roll [0,0,0]. The live replay log records the forced restore sample at tick1211 immediately before `checkpoint_restored`, followed by another state sample at tick1211; the tick-only JSON file for the latter sample shows player yaw 0.25999999418854713 and pitch 0.032499998807907104, with position and velocity unchanged. First W replay dispatch/consumption is tick1221, so the rotation difference is visible before replay W input, but logs cannot establish whether startup mouse/input state or the first simulation update caused it.

The replay restore-phase PLAYER category hash matches the source checkpoint evidence. The raw source tick1211 vs replay forced-restore category hashes differ in ENTITIES, GAMEPLAY_TIMERS, PLAYABLE_Z, and RNG; PLAYER, INVENTORY, MAP, WORLD match. However, the legacy source timeline has no `sample_phase`, so its sample cannot be proven equivalent in simulation phase to replay's forced restore snapshot. These raw differences do not identify the first actual cross-run divergence or prove a native checkpoint restoration defect. The source checkpoint has no matching full-state category snapshot at an explicit phase, while replay's duplicate-tick JSON snapshot was overwritten. Exact first divergent entity/RNG field, and the initial divergence time, remain unlocated.

Code-order review confirms simulation may advance before readiness/focus gates: the replay start hook (`processFrameBeforeGui`) runs after `gameLogic()` advances the game tick. The preserved run does not record a tick-by-tick focus/UI_READY wait trace, so the amount of pre-activation simulation advancement cannot be reconstructed. The offline scheduler remains absolute-tick based and fails explicitly when due ticks are missed; it does not shift events to UI_READY or focus recovery.

The bridge now writes a forced `checkpoint_boundary` snapshot immediately after capsule checkpoint serialization and again after native restoration, using the same phase label so future source/restore comparison can be exact. Regression coverage includes separate same-tick phase samples, legacy restore-marker inference, shared checkpoint-boundary comparison, duplicate-key conflict behavior, and enriched diagnostics. Windows Release `barony` and evidence targets rebuilt successfully; focused CTest (`automatia_evidence`, `automatia_replay`, `automatia_bug_capsule`, `automatia_ui`) PASS 4/4; `python -B tests/automatia_game_control_tests.py` PASS 56/56. No graphical/headless game test ran. Historical live Phase 3E remains FAIL; Phase 3F and S6 remain NOT TESTED. A future live test needs tick-by-tick readiness/focus evidence, the new shared boundary samples, and capture of any initial mouse/input so the first divergence can be isolated. No live launch is authorized by this task.

The owner authorized exactly one supervised replay launch. It was used once. No retry or further launch is authorized.

| Requirement | Status | Evidence |
| --- | --- | --- |
| Preflight: build/data/features/capsule | PASS | Release executable SHA-256 `8200aa84bbee6709054046b1754feeab78982a6b7211d3c8f0f9649e8fa76c3a`; licensed data root selected; Steamworks ON; BARONY_SUPER_MULTIPLAYER ON (15 slots/14 remote clients); EOS/PlayFab OFF; unchanged capsule strict readiness and native offline load/cursor check passed. |
| Native capsule restore and timing | PASS | Owned session `647ce490-fc3a-4881-b288-aee0b23bf57f`; `checkpoint_restored` at tick1211, `start.lmp`; corrected timing and S.A.M. compatibility accepted. |
| UI_READY and local gameplay/focus | PASS | Fresh state confirms UI_READY, living slot0, HP40/MP20, `start.lmp`, single-player, network disabled and fresh positive focus. |
| Deferred dispatcher activation | PASS | `mcp_action_stream_replay_queued` then `..._started` after readiness. |
| Recorded events | PASS | Exact capsule has 2 consumed events: W down source tick2778/frame557; W up source tick2788/frame559; checkpoint tick1211. |
| Event dispatch and game consumption | PASS, limited to delivery | Automation log has both events queued, dispatched and consumed; effective W state true then false. 2/2 dispatched, 2/2 consumed, 0 rejected/skipped. Actual dispatch ticks: 1221 and 1231. |
| Required replay tick alignment | FAIL | Source tick offsets from checkpoint are +1567 and +1577. Runtime dispatched at +10 and +20. Source inspection confirms `ActionStreamPlayback::next()` computes frame delta from `firstRecordedFrame`; it does not preserve `event.tick - checkpoint_tick`. |
| Recorded/replayed state comparison | FAIL | At tick1211 both observed player positions begin x=88. Source remains x=88 at ticks1221/1231; replay is x=88.074942 at1221 and x=90.361195 at1231. The latter replay observations follow actual W down/up consumption at those ticks, so they do not establish independent pre-input movement divergence. At tick3303 source x=99.206382,y=136; replay x=93.995389,y=157.596. Full-world initial-state equivalence was not established. |
| Phase 3E end-to-end | FAIL | Dispatch/consumption succeeded, but not at the correct source-relative simulation ticks and the aligned state comparison diverged. |
| Phase 3F | NOT TESTED | Not attempted because Phase 3E did not pass. |
| Focus-loss rejection S6 | NOT TESTED | Focus loss and regain were observed, but no action was attempted during loss. |
| Logical result/process exit | PASS (orchestration only) / exit code 1 (stop) | Logical evidence reached bounded tail tick3303. Explicit Windows Job Object termination produced code1. No separate crash evidence; neither result negates the replay failure. |
| Cleanup and permission restoration | PASS | `automatia_release_input` returned released=true with zero held inputs; stop returned STOPPED/process_alive=false; PID25340 absent in tasklist. Both MCP configs restored to `--repo-root .`, MCP reloaded, status confirmed game control and test execution disabled, no active session/jobs/process. |

Evidence root: `root0/mcp-game/647ce490-fc3a-4881-b288-aee0b23bf57f/evidence/run-1793755872-1/`; local session root `automatia-tests/results/mcp-game/647ce490-fc3a-4881-b288-aee0b23bf57f/`. The original capsule remains unchanged at `root0/mcp-game/bc6abf94-88ca-4469-97ae-3f0855182bcd/bug-capsules/session1_20261103_1620/manifest.json`.

**Disposition:** the only authorized launch is exhausted. Offline correction and regression coverage are documented below. Any further game launch requires fresh explicit owner authorization. Preserve the live result as FAIL, not as a successful replay.

## Offline checkpoint-relative scheduling correction (2026-11-04, no game launch)

### Clock and ordering audit

- `doGameLogic()` advances the simulation inside its `numframes` loop and increments global `ticks` after `gameLogic()`. `GameUI::doFrames()` runs afterward; it calls `AutomatiaUI::processFrameBeforeGui()`, which publishes UI_READY and tries to activate pending replay. Thus startup can advance the restored simulation clock before UI_READY, and waiting for fresh focus does not pause simulation.
- The former cursor stored `firstRecordedFrame` and `playbackFrame`; `next()` computed `candidate.frame - firstRecordedFrame` and added that to playback activation. This normalized the first event to startup and ignored `event.tick - checkpointTick`, explaining delivery at 1221/1231 instead of 2778/2788.
- The replay clock contract is now the restored absolute simulation clock: `due_tick = event.tick`, equivalently `checkpointTick + (event.tick - checkpointTick)`. The cursor waits while `currentTick < due_tick`, returns the event only at equality, and cancels with `action-stream playback missed a scheduled simulation tick` when `currentTick > due_tick`. It does not shift, skip, bunch, or use wall-clock delay. No simulation pause was introduced.
- Pending activation still requires genuine UI_READY and fresh positive SDL/native focus. If readiness/focus is late but the due tick is still ahead, playback waits at the current clock. If the game clock passes a due tick before activation, playback starts only to fail explicitly on the overdue cursor check. Focus loss after activation retains the existing cancel-and-release behavior.

### Offline verification

- Native regression fixture matches the unchanged Session 1 capsule: checkpoint 1211, W-down tick 2778 (+1567), W-up tick 2788 (+1577), event interval 10 ticks. Neither event is available at 1211, 1221, 1231, or 2777; events are returned exactly at 2778 and 2788. Same-tick events remain ordered by sequence; a checkpoint-boundary event is handled at the checkpoint tick; out-of-order tick streams are rejected; stationary ticks leave the cursor paused; overdue events and focus loss cancel rather than rebase.
- The preserved capsule was loaded by `automatia_bug_capsule_tests.exe` from its existing local artifact directory. Native strict loader and tick-relative cursor checks passed. Original capsule files were not modified.
- Release build: `barony`, `automatia_replay_tests`, and `automatia_bug_capsule_tests` succeeded. Focused CTest (`automatia_replay`, `automatia_bug_capsule`, `automatia_ui`) passed 3/3. `python -B tests/automatia_game_control_tests.py` passed 56/56. These tests do not run the live SDL event loop, prove actual input consumption at replay ticks, or establish world-state determinism.
- Evidence code now labels `checkpoint_tick`, `expected_source_tick`, `checkpoint_relative_offset`, actual `tick`, `timing_aligned`, and consumed-event `consumption_tick_delta`; replay-start evidence also identifies the recorded session/build, clock contract, activation tick, and checkpoint tick. This is observability, not a pass without aligned dispatch, consumption, and state comparison.

### State divergence and remaining acceptance

- The earlier report statement that player position diverged before the first replay input was inaccurate: although the source W-down is recorded for tick2778, the old runtime actually consumed it at tick1221. Replay position movement at ticks1221/1231 therefore follows premature actual input. The recorded/replayed endpoint comparison still FAILS, but the observations do not isolate a separate no-input movement divergence.
- The original live result remains: native restore PASS; UI_READY/single-player telemetry PASS; deferred activation PASS; two input events dispatched/consumed PASS only as a count/delivery subrequirement; correct live tick alignment FAIL; recorded/replayed state comparison FAIL; Phase 3E FAIL; Phase 3F NOT TESTED; S6 NOT TESTED; cleanup and permission restoration PASS.
- The MCP configs remain default-disabled and no game process remains. No new game was launched for this correction. Minimum next live need is one freshly authorized supervised replay launch to verify exact checkpoint-relative SDL dispatch/consumption and aligned state; Phase 3F only after replay acceptance and within explicit permission. S6 requires a separate directly evidenced safe test.

## Offline pre-input evidence investigation and phase-aware diagnostics (2026-11-04, no game launch)

### Evidence review and limits

- Original capsule remains byte-for-byte unchanged. Its manifest SHA-256 is `5dc921f309d145b3a36f5a5098dbd6ae731f9b35c499c6e877a585e35077ba84`. Capsule checkpoint player state and the recorded source snapshot both place the player at (88,136,-1) with zero velocity and zero rotation at checkpoint tick1211.
- The source run captured one tick1211 state sample at the ordinary end-of-simulation capture point. The replay run emitted two state records at tick1211: the forced restore-associated sample and a subsequent normal sample. Neither historical timeline tags sample phase. The single `state/tick_000000001211.json` was opened with truncation and therefore preserves only the later sample.
- A read-only comparison of the first restore-associated sample's category hashes reports PLAYER, MAP and WORLD equal to the source tick1211 sample; ENTITIES, GAMEPLAY_TIMERS, INVENTORY, PLAYABLE_Z and RNG differ. Because restore-time and end-of-simulation are different phases, these are raw observations, not a valid deterministic equivalence comparison. They do not establish incomplete restoration or identify an underlying gameplay field as the cause.
- Historical position data at ticks1221/1231 cannot locate a pre-input player-motion divergence: the old replay actually dispatched and consumed W down/up at those same ticks, despite source-recorded due ticks 2778/2788. Tick1211 is the earliest raw hash sample, but matching phase details are absent. Therefore the first *valid same-phase* divergence cannot be located from preserved historical evidence.
- The simulation is not paused while UI_READY or fresh focus is pending: the game loop advances `ticks` in `gameLogic()` before `GameUI::doFrames()` calls `processFrameBeforeGui()`. The tick scheduler now fails on missed due ticks rather than shifting actions. This known clock behavior does not itself prove a world-state mismatch.
- Existing capsule capture includes player, timing, RNG streams, and persistent map/world data, but is not a full process-memory snapshot. No confirmed defect was found in player checkpoint serialization, deterministic seed restoration, or world restoration from these phase-ambiguous observations. No gameplay restoration behavior was changed.

### Confirmed evidence defect and correction

- `AutomatiaEvidence::Controller::writeState()` used only the simulation tick in its filename and opened the path with `std::ios::trunc`. Multiple samples at the same tick silently overwrote. `loadReferenceTimeline()` and `compareReference()` keyed only by tick, so the later same-tick reference sample silently replaced the earlier one and comparison did not distinguish restore phase from post-simulation phase.
- Snapshots now carry `sample_phase` and a per-tick `sample_ordinal`. The capsule restore hook labels its forced sample `checkpoint_restore`; the existing end-of-game-logic sample uses `post_simulation`. Same-tick files after the first are preserved as `tick_<tick>_sample_NN.json`.
- Reference comparison now uses `(tick, sample_phase)`. Phase-less historical source snapshots are interpreted as `post_simulation`, matching the source of the legacy normal snapshot hook. Conflicting duplicate hashes for a same-tick/same-phase key reject instead of silently overwriting. A restore-phase snapshot will not be compared against a post-simulation reference sample.
- `first_divergence` evidence now includes tick, phase, ordinal, expected/actual root hashes, expected/actual category hashes, dispatched and consumed replay-event counts, last replay input tick, and an explicit `divergence_before_replay_input` flag. `result.json` includes first divergence phase and sample ordinal. This can localize a future mismatch to a category hash and replay-input stage, not to a specific entity/inventory/RNG field omitted from the hash-only reference timeline.

### Offline validation and live status

- Added native regression coverage proving duplicate tick samples persist in separate files; checkpoint-restore samples are not compared against post-simulation references; matching-phase differences fail and report exact mismatched category hashes and replay dispatch/consumption context.
- Release builds succeeded for `barony`, `automatia_evidence_tests`, `automatia_replay_tests`, `automatia_bug_capsule_tests`, and `automatia_ui_tests`. The first build attempt was interrupted and yielded no result; the subsequent build exited 0. Focused CTest passed 4/4: `automatia_evidence`, `automatia_replay`, `automatia_bug_capsule`, `automatia_ui`. `python -B tests/automatia_game_control_tests.py` passed 56/56.
- No live Barony process was started. The preserved Session 1 capsule hash still matches its recorded manifest; both MCP configs contain only default `--repo-root .` arguments. Tasklist reports no `barony.exe`. Prior reloaded read-only MCP status confirmed game-control and test execution disabled and no active session/jobs/process.
- Full initial-state restoration equivalence and no-input simulation equivalence remain NOT VERIFIED. A future live acceptance must capture and compare `checkpoint_restore` and `post_simulation` separately, then compare same-phase source/replay snapshots at checkpoint tick and subsequent pre-input ticks before any action becomes due. Actual SDL input delivery/consumption must still be confirmed at the exact checkpoint-relative source ticks.
- Historical live result remains unchanged: native restore PASS; recorded event dispatch/consumption PASS as a count-only subrequirement but wrong-tick replay FAIL; state comparison FAIL; Phase 3E FAIL; Phase 3F NOT TESTED; S6 NOT TESTED. Any further game launch requires fresh owner authorization.

---

## Historical prior live attempt (superseded by the final run above)

## Authorization and session

The owner authorized exactly one supervised Barony launch for native restore, same-build replay, and Phase 3F only if replay passed. This was the sole launch under that grant. No retry or additional launch is authorized by that message.

- Owned session: `9bcc6c44-4842-4e44-b30b-42ff61e57556`
- PID: `14828`
- Build: `build-codex-master-steam-p3b`, Windows Release `barony.exe`; licensed data root configured as `C:\Program Files (x86)\Steam\steamapps\common\Barony`.
- Source capsule: `root0/mcp-game/bc6abf94-88ca-4469-97ae-3f0855182bcd/bug-capsules/session1_20261103_1620/manifest.json`
- Run/evidence root: `root0/mcp-game/9bcc6c44-4842-4e44-b30b-42ff61e57556/evidence/run-1793753023-1/`
- MCP runtime confirmed matching owned session, build v5.0.2, 15-slot/14-remote-client build cache; Steamworks ON, EOS/PlayFab OFF. The game log says Steam unavailable and continued offline; no multiplayer session was enabled.

## Results

| Requirement | Status | Evidence |
| --- | --- | --- |
| Exact capsule selected and native timing restore | PASS | Startup log reports restore requested; automation timeline records `checkpoint_restored` at tick 1211 on `start.lmp`, layer/floor 0. |
| Genuine UI_READY and living local single-player player | PASS | Fresh MCP telemetry at tick 1251: UI_READY, session ID matches, player slot 0 alive, `start.lmp`, level 0, single-player, network disabled, HP 40/MP 20, x=88/y=136. |
| Corrected boolean timing-state acceptance | PASS live | The prior `secret_level` JSON boolean failure did not recur; checkpoint restoration reached the game loop and UI_READY. |
| Replay cursor / state progress | PARTIAL | At tick 1251 player x=88. Later telemetry at tick 2816 showed x=99.20537449239227; subsequent sample at tick 7671 showed x=99.206381725, y=136. This equals the recorded endpoint x=99.206381725. The restored checkpoint screenshot and final screenshot are present. This is strong state correspondence, but not proof of MCP SDL action-stream dispatch. |
| MCP action-stream playback | BLOCKED | `automation.jsonl` explicitly records `mcp_action_stream_replay_blocked` at tick 1211, reason `owned single-player automation game session is unavailable`. No successful MCP W key-down/up replay dispatch-and-consumption records exist. Do not claim actual replay-event delivery/consumption. |
| Logical replay evidence outcome | PASS, limited scope | The bounded logical replay reached its configured failure tick 3303 and completed evidence orchestration. This says nothing about MCP SDL action-stream acceptance. |
| Owned process exit | STOP REQUESTED, exit code 1 | On Windows the bridge's process-tree cleanup calls `TerminateJobObject(handle, 1)`. The exit code is the explicit stop code, not evidence of an independently observed crash. |
| Recorded/replayed state comparison | PARTIAL, not acceptance pass | Initial position and final x correspond, but there is no complete, aligned observation/hash comparison proving MCP action replay; the action stream was blocked. The exit code is explained as explicit cleanup, not a state comparison result. |
| Phase 3F integrated demonstration | NOT TESTED | Not attempted because the actual action-stream replay prerequisite did not pass. |
| Focus-loss input rejection S6 | NOT TESTED | No input was submitted during a false-focus interval. |
| Cleanup and permission restoration | PASS | Release-all returned `released=true`, keyboard/mouse released counts 0. Stop returned STOPPED, `process_alive=false`, PID 14828, exit code 1. Windows `tasklist /FI "PID eq 14828"` confirmed no process. Both MCP configs restored to `--repo-root .` only, server reloaded, and read-only status confirmed game control/test execution disabled and no active session/jobs/process. |

## Evidence

- `root0/mcp-game/9bcc6c44-4842-4e44-b30b-42ff61e57556/stdout.log`
- `root0/mcp-game/9bcc6c44-4842-4e44-b30b-42ff61e57556/stderr.log`
- `root0/mcp-game/9bcc6c44-4842-4e44-b30b-42ff61e57556/evidence/run-1793753023-1/logs/automation.jsonl`
- `root0/mcp-game/9bcc6c44-4842-4e44-b30b-42ff61e57556/evidence/run-1793753023-1/result.json`
- Screenshots: `tick_000000001211_checkpoint_restored.png`, `tick_000000001596_computer_use.png`, and `tick_000000003303_final.png` beneath the run's `screenshots/` directory.

## Final disposition

Native restore and live gameplay readiness pass. Actual MCP replay-event delivery/consumption is blocked; the result and exit-code observations are distinct, not contradictory. Therefore same-build replay acceptance is **not passed** and Phase 3F is **NOT TESTED**. No additional game launch is authorized. Keep the original capsule unchanged, all evidence preserved, and MCP permissions default-disabled. S6 remains NOT TESTED.

## Offline ownership investigation and correction (2026-11-04, no game launched)

### Confirmed cause

`automatiaFinishBugCapsuleRestore()` called `AutomatiaUI::startActionStreamPlayback()` while completing capsule restore, before the game had entered its frame/UI lifecycle. `startActionStreamPlayback()` correctly calls `actionStreamPlaybackSessionAllowed()` with `gUiReadyEmitted`; the strict predicate requires automation enabled, a nonempty bridge-provided session ID, an SDL window, UI_READY, `SINGLE`, no split screen, and fresh positive focus. The first UI_READY publication occurs later in `processFrameBeforeGui()`. Thus the false “owned session unavailable” diagnostic was caused by ordering: the session ID was present, but UI_READY was not. There is no evidence that the Python process registry or PID identity was missing.

### Offline correction

Restore now queues through `queueActionStreamPlayback()`. That path validates stream/build/window parameters before queuing and requires enabled automation, owned session ID, window, single-player, and no splitscreen. `processFrameBeforeGui()` publishes UI_READY and records a fresh focus sample, then deferred activation waits until UI_READY and fresh positive focus are both true before calling the unchanged strict start gate. No interactive focus guard or multiplayer restriction was weakened. The owned bridge continues to supply `--automatia-session-id` to the exact child process; the mocked capsule-launch test now explicitly asserts that argument matches the new owned-session UUID.

Runtime evidence now separates replay queueing, actual SDL dispatch, consumed keyboard event, rejection, blocked activation, and cancellation. Replay keyboard events carry a source-specific marker; consumed key-down/up entries correlate with their stream sequence. Cancellation continues to release playback-owned keys/buttons. Cursor advancement or a queued event alone is not acceptance.

### Logical result and process-exit explanation

The logical replay consumer marks `automatiaEvidenceReplayFinished` when it reaches the configured bounded failure tick (3303), and the evidence controller completes that logical test result as PASS. Separately, `ProcessTree.terminate()` on Windows invokes `TerminateJobObject(handle, 1)` during explicit session stop. Therefore the automation PASS and exit code 1 report different layers: bounded logical evidence orchestration completed, and the owner-requested process tree was terminated with stop code 1. Neither establishes MCP event dispatch/consumption, deterministic comparison, or overall Phase 3E acceptance. Preserve the original live classifications above.

### Offline validation and limitations

- Release build PASS: `barony`, `automatia_ui_tests`, `automatia_replay_tests`, and `automatia_bug_capsule_tests` in `build-codex-master-steam-p3b`.
- Focused CTest PASS 3/3: `automatia_replay`, `automatia_bug_capsule`, `automatia_ui`.
- Mocked MCP game-control suite PASS 56/56. Added an assertion that capsule replay launches retain the bridge-owned session ID. Native UI policy tests cover deferred queue ownership/single-player/window requirements, UI_READY, positive fresh focus and the existing strict start gate. Native replay tests cover stream validation/frame-relative scheduling; neither injects into a running SDL game loop.
- No live SDL event delivery/consumption, actual W-down/W-up handling, replay state comparison, or Phase 3F behavior was tested. These require a newly authorized supervised local replay session. S6 remains NOT TESTED.
- Cleanup verified after offline work: both `.mcp.json` and `.jcode/mcp.json` contain only default `--repo-root .`; actual read-only `automatia_status` reports game control disabled/unauthorized, test execution disabled/unauthorized, no active session/jobs and `game_processes_launched=false`; Windows tasklist found no `barony.exe`.
- Build configuration retains Steamworks ON and BARONY_SUPER_MULTIPLAYER ON (15 slots/14 remote clients), EOS and PlayFab OFF. The preserved capsule/evidence was not modified. No reset/clean/stash/checkout/commit/push or game launch occurred.

### Remaining acceptance

Minimum required live work is one fresh owner-authorized supervised launch of the preserved capsule: verify native restore and UI_READY; require replay started; observe every recorded W down/up as dispatched and consumed with key-up cleanup; collect tick-aligned recorded/replayed state observations; classify divergence. Phase 3F may be attempted only after replay passes and only if included in that authorization/time budget. No such launch is currently authorized.
