# Phase 3E recording failure investigation, 2026-11-05 UTC

## Scope and historical status

Offline reinspection and corrections only. No Barony launch, multiplayer session, input injection into a live game, or new capsule was performed. Session 1 remains FAIL/BLOCKED, Session 2 remains NOT STARTED, the earlier Phase 3E replay remains FAIL, and Phase 3F/S6 remain NOT TESTED. Earlier reports below the new checkpoint entries are historical records, not current evidence conclusions. No existing save, evidence directory, or historical result was replaced. No commit, reset, clean, stash, checkout, or push was performed.

## 1. Confirmed cause and evidence

Evidence root: `root0/mcp-game/1ebdeb9e-99f2-44ab-bf77-9ad2b111e0a1/evidence/run-1793839110-1/`. The corresponding local directory is under `automatia-tests/results/`.

`logs/automation.jsonl` contains separate consumed `keyboard_input` events, not just request acknowledgements. Per-tick `state/` files show sustained forward motion, HP40 through tick2002, then HP0 at tick2003. `screenshots/tick_000000002879_computer_use.png` explicitly shows "You have died" and "Killed by: Bottomless Pit". This confirms an actual game-over transition and pit death, rather than inferring death from game-over asset loads.

The last living position is x304.2831672924994, y136, z-1, yaw0, velocity x1.1206381724999996. The licensed `start.lmp` is a 24x30 V2.9 map. At tile row y8, floor tiles x19 through21 are zero and obstacle tiles are zero. The last living position is in tile19,8. `src/actplayer.cpp` has the matching unsupported-floor/bottomless-pit death path. Sustained W moved the player toward and onto this pit. Immediate cause is confirmed as pit death. The exact full physics history and all contributing simulation events cannot be reconstructed from these files, so this does not claim an exhaustive causal trace or prove a counterfactual about a shorter input.

No damage was observed before the HP40-to-0 boundary, no other injected keyboard/mouse action explains it, and no level transition occurred during the movement/death interval. The map remained `start.lmp`, level0. The zero position after entity removal is a missing-entity snapshot default, not evidence of a teleport. Active environmental threats were present: unguarded bottomless pits. Hostile actor presence/count was not established by decoding entity placements, and loading enemy assets does not prove hostile encounters. There is no evidence that combat caused this death.

## 2. Exact input and player timeline

| Simulation tick | Evidence |
|---|---|
| 10 | Initial UI_READY sample. |
| 1098 | Request2: living focused single-player, HP40, x88/y136/z-1, zero velocity. |
| 1328 | Request3: living player. |
| 1329 | Request4: checkpoint `session1_20261105_0039` armed. |
| 1732 | Request5: living, HP40, x88/y136/z-1, zero velocity, no owned held key. |
| 1733 | Request6 W-down queued; separate `keyboard_input` down event consumed at1733, effective_down=true. Same-tick state x88.280159543125, velocity x0.280159543125. |
| 2002 | Last living per-tick state: HP40, x304.2831672924994/y136/z-1. |
| 2003 | First HP0 per-tick state; player entity no longer available. |
| 2012 | Request7: local_player=null; W automatia_down/owned/input_down/keystatus_down=true, physical_down=false. |
| 2361 | Request8 W-up queued; separate consumed up event at2361, effective_down=false. |
| 2687 | Request9: player absent, held keys empty. |
| 2879 | Request10 screenshot: actual bottomless-pit game-over dialog. |
| 3293 | Request11: player absent. |
| 6437/6438 | Keyboard/mouse release-all requests12/13, zero held inputs. |

Down-to-up consumption and request gap: **628 simulation ticks**. Up was consumed 358 ticks after the first HP0 state. Thus both W events were consumed, W genuinely remained held after death, and the former queue-only/unknown-cause interpretation is superseded by this offline audit. Process exit1 was intentional owned Job Object cleanup, not proof of a separate crash.

## 3. Corrections and files

Runtime: `src/automatia_ui.hpp`, `src/automatia_ui.cpp`, `src/game.cpp`.
Bridge: `tools/automatia_mcp.py`.
Tests: `tests/automatia_ui_tests.cpp`, `tests/automatia_game_control_tests.py`, `tests/automatia_mcp_tests.py`, `tests/automatia_mcp_execution_tests.py`.
Documentation: this report, `Barony_Automatia_JCode_Master_Plan.md`, `AUTOMATIA_JCODE_ACCEPTANCE_MATRIX.md`, `AUTOMATIA_JCODE_PROGRESS.md`, `AUTOMATIA_JCODE_ISSUES.md`, `AUTOMATIA_JCODE_OPERATOR_GUIDE.md`, `AUTOMATIA_MCP.md`.

These are this investigation's touched paths, not a claim that other existing modifications belong to this change.

## 4. Atomic-tap safety contract

Reuse the existing `key_tap` command. Armed recording rejects split key-down and wall-clock hold actions. Queue acceptance explicitly reports consumed=false. Runtime tracks ownership and request/session correlation, consumes down through the actual SDL input handler, and records release only after updating the same source-aware input state used by that handler. Release evidence distinguishes synchronous `runtime_input_safety_boundary` consumption from `SDL_PollEvent` consumption.

The deadline expires at two simulation ticks, two render frames, or100ms, whichever boundary is observed first. Safety boundaries run before and after every simulation step, including catch-up steps, as well as the frame loop. Release does not wait for another AI turn or Python sleep. Lost focus, unavailable/dead player, map transition, recorder failure, release-all, and shutdown release owned keyboard state. An expired/cancelled down still in the SDL queue is rejected at consumption by ownership/focus checks. Physical keyboard ownership is preserved, not falsely released as Automatia input.

The bridge verifies matching request/session/key consumed down and up events with a gap of0..2 ticks and effective_down true then false. It rejects acceptance-only responses and overlong spans. Timeout, focus loss, player loss, command failure, and cancellation execute release-all cleanup. Runtime deadlines remain independent if that cleanup command cannot be delivered. Focus/session checks are retained at both request and consumption boundaries. A totally hung game thread cannot execute a release callback, but it also cannot advance simulation; existing owned-process lifetime cleanup remains the outer bound. These are implementation/offline-test guarantees, not new live acceptance evidence.

## 5. Environment assessment

`start.lmp` is inappropriate for short movement acceptance: the observed spawn faces an accessible lethal pit. Do not globally disable combat or change ordinary map physics.

The existing isolated test-level capability now generates `automatia_recording_room_v1.lmp` in a newly created session working directory. Legacy supported map bytes define a32x32 room with nonzero solid floor/ceiling, closed boundary collision walls, no pit, and exactly one player-start entity, no authored hostile actors. The start entity is256,256; the native loader/player placement is expected to produce center264,264. Map bytes and entity/floor initialization are deterministic and tested. No arbitrary map/class/path input is accepted. No multiplayer dependency, original map replacement, or existing player-save modification is involved. Replay sessions receive the same fixed fixture bytes in their own new working directory.

Native fixture loading, actual spawn telemetry, texture/collision behavior, and full initial-state/RNG equivalence remain NOT TESTED without a newly authorized launch. The room's authored geometry is deterministic, not proof that every subsystem's random state is deterministic. The future recording must verify fresh matching-session map, living player, focus, spawn/floor and no unexpected threats before input. Do not accept READY alone as proof of all those properties.

## 6. Failure evidence retained

At player loss, map transition, or focus loss during recorded input, runtime emits `recording_failure_diagnostics`: failure tick/reason, replay_ready=false, checkpoint tick/name, last valid gameplay/player telemetry, current state, partial action stream where serializable, recorder error and input state. Consumed events retain request/session/tick/path. Death telemetry includes the native killer and a bottomless_pit indicator even when the player entity is unavailable.

Capture rejection preserves a new unique `capture-rejection-<uuid>/diagnostics.json` under the owned evidence root, including checkpoint metadata, last preflight-valid player state, current state, consumption records and runtime-log reference. It creates neither a completed capsule manifest nor replay_ready=true. Bridge failure tick is the last sampled tick when available; the runtime event supplies the actual failure boundary. Existing evidence is not overwritten. Metadata reads remain allowlisted/bounded; the full diagnostic JSON and runtime events are the authoritative detail.

## 7. Offline verification

- `python -B tests/automatia_game_control_tests.py`:63 passed. Covers atomic consumption,628-tick rejection, queue-only rejection, guaranteed cleanup on timeout/cancellation/focus/player loss, capture rejection retention and deterministic fixture bytes/exclusive creation.
- `python -B tests/automatia_mcp_tests.py`:32 run,31 passed,1 skipped because Windows symlink creation requires unavailable privilege (WinError1314).
- `python -B tests/automatia_mcp_execution_tests.py`:20 passed. Mocked lifecycle only, not a real suite acceptance run.
- Windows Release build: `cmake --build build-codex-master-steam-p3b --config Release --target barony automatia_ui_tests automatia_replay_tests automatia_bug_capsule_tests --parallel 4` succeeded. Existing compiler warning classes remain.
- Native CTest: `ctest --test-dir build-codex-master-steam-p3b -C Release -R "^automatia_(ui|replay|bug_capsule|evidence)$" --output-on-failure`:4/4 passed. Deadline policy tests include two-tick bound, focus/player loss, frame/time fallback and a628-tick delayed observation. Existing source-aware release tests preserve physically held keys.
- Build cache preserves Steamworks ON, BARONY_SUPER_MULTIPLAYER ON, EOS OFF and PlayFab OFF. No15-player/listen-server acceptance is inferred from offline tests.

## 8. Next live gate and minimum sessions

### Resumed verification, 2026-11-05 13:14 UTC

An actual Jcode tool invocation of the installed `automatia_list_artifacts` MCP interface with limit1/offset0 succeeded, returning one opaque root0 artifact, total_discovered3352, next_offset1 and scan_limited=true. This verifies the real Jcode-to-MCP read-only request/response boundary, not merely initialization or listing tool schemas. A preceding generic prefixed dispatch attempt returned -32602; refreshed discovery followed by the directly exposed tool succeeded. No launch or input tool was called.

Concrete improvement observed offline: the historical628-tick input span is now rejected by the bridge regression, queue-only acknowledgements cannot satisfy the tap regression, and timeout/focus/player-loss/cancellation cases assert release cleanup. The fixed room decoder test verifies every floor/ceiling cell, enclosing walls and the single spawn entity. Capture-rejection tests observe retained unique diagnostic files and absence of a completed manifest. These are synthetic/mock or policy-level observations, not evidence that SDL consumption, native map loading or a corrected capsule replay succeeded in a real game.

The end-user acceptance feedback loop remains deliberately **blocked by the explicit no-launch instruction**. It was not attempted through a game process, and a read-only artifact call cannot replace it. Offline safety behavior is validated; actual bounded movement and native fixture initialization are NOT VERIFIED live. There is no new gameplay PASS and no basis to upgrade the historical failures. Further non-launch checks cannot close that particular boundary.

Offline corrections are complete, subject to the explicitly unverified native fixture/load and real SDL-consumption workflow. Another recording is prepared for conditional supervised verification, not proven accepted or automatically authorized. No live launch is requested or performed by this investigation. Keep both MCP execution/launch permissions disabled by default.

Minimum newly authorized sessions: **two**. First, one fresh isolated fixture recording with verified bounded tap, complete capsule and strict validation. Only if it passes, second, one exact resulting-capsule replay with same-build timing/state/consumption checks. No automatic retry or substitute capsule. Phase3F integrated demonstration remains NOT TESTED and needs its own acceptance evidence; it is not silently credited by these offline fixes or by a hypothetical replay.
