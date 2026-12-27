# Fresh recording and replay acceptance, 2026-11-05

## Consolidated outcome

**Session 1 FAIL/BLOCKED at native fixture loading. Session 2 NOT STARTED because its prerequisite failed.** Exactly one actual new Barony launch occurred under the up-to-two-launch authorization. No automatic retry occurred. The unused second launch is conditional replay permission, not permission to retry recording.

No W input, mouse input, checkpoint, or capsule-capture request was sent to the game. There is no new capsule. Atomic-tap consumption, checkpoint equivalence, replay timing, phase-aligned determinism and replay acceptance are **NOT TESTED in this attempt**. Phase 3E fresh acceptance is BLOCKED; historical Phase 3E FAIL is unchanged. Phase 3F and S6 remain NOT TESTED.

## Authorization and configuration

The owner authorized at most two supervised local launches at13:39:28 UTC and confirmed Windows-desktop availability at23:05:54 UTC on November5,2026. The scope was fixed isolated-room recording first, exact same-build replay only after a passing recording, no retry, no multiplayer or VR. Startup ceiling180s and active-session ceiling600s were selected.

Approved executable: `build-codex-master-steam-p3b/Release/barony.exe`.

Executable SHA256 before launch: `b3ca0c10cb7b2de2ab25dce610470df079afb4f1e9973da185df0bd6f75846c4`.

Cached Steamworks ON, BARONY_SUPER_MULTIPLAYER ON (15 slots/14 remote clients), EOS OFF and PlayFab OFF were verified. Approved licensed data directory: `C:\Program Files (x86)\Steam\steamapps\common\Barony`. No build, native runtime, mod, gameplay, map-loader or save correction was made during this acceptance attempt. No reset, clean, stash, checkout, commit or push was used.

Both MCP configs were temporarily given only `--enable-game-control` and `--developer-authorized-game-control`. Test-execution gates stayed disabled. Actual MCP status verified this selection before launch. Neither original licensed maps nor existing saves were changed; all generated session files remain in the new isolated session directory.

## Evidence locations

Session: `b45441da-f025-4369-b346-443f48947381`.

Local session directory: `automatia-tests/results/mcp-game/b45441da-f025-4369-b346-443f48947381/`.

Opaque evidence root: `root0/mcp-game/b45441da-f025-4369-b346-443f48947381/evidence/run-1793920082-1/`.

- [Native stdout](../automatia-tests/results/mcp-game/b45441da-f025-4369-b346-443f48947381/stdout.log): attempted room load, exact missing-file path and native shutdown.
- [Native application log](../automatia-tests/results/mcp-game/b45441da-f025-4369-b346-443f48947381/log.txt): same file-resolution failure and normal engine resource teardown.
- [Run result](../automatia-tests/results/mcp-game/b45441da-f025-4369-b346-443f48947381/evidence/run-1793920082-1/result.json): ABORTED, end_tick281, application exited before completion.
- [Automation events](../automatia-tests/results/mcp-game/b45441da-f025-4369-b346-443f48947381/evidence/run-1793920082-1/logs/automation.jsonl): start, screenshot, ABORTED completion, no input events.
- [Timeline](../automatia-tests/results/mcp-game/b45441da-f025-4369-b346-443f48947381/evidence/run-1793920082-1/timeline.jsonl): preserved startup samples, not checkpoint/replay evidence.
- [Metadata](../automatia-tests/results/mcp-game/b45441da-f025-4369-b346-443f48947381/evidence/run-1793920082-1/metadata.json): run identity and sample settings.
- Generated room: `maps/automatia_recording_room_v1.lmp` beneath the session directory,12382 bytes, SHA256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`.

Metadata's generic `vr_provider: LIVE` label is not evidence that VR was entered. No VR tool or VR session was invoked.

## Exact attempt timeline, UTC

| Time | Observation |
|---|---|
| 23:06:51 | Actual bridge status: gameplay enabled/authorized, no active session; test execution disabled/unauthorized. |
| 23:07:02 | First tool submission rejected before launch: optional `timeout_seconds:null` was treated as an invalid integer. This did not create a game session or consume an actual launch. |
| 23:07:07 | Submitted fixed-profile tool once with absent optional timeout, explicit180s startup/600s active limits. This was the sole actual launch request that started a game. |
| 23:07:37 | MCP client returned30s transport timeout. No second launch submission was made. |
| 23:08:02 | Native evidence began: run-1793920082-1, tick0. |
| 23:08:02 | Startup screenshot recorded at tick5, no gameplay map. |
| 23:08:08 | Native loader attempted enclosed-room map, failed file open, then aborted run at tick281. |
| By 23:08:09 | Application log records SDL/PhysFS/resource shutdown and log archival. |
| 23:08:16 | OS tasklist confirmed no barony.exe process. |
| 23:08:34 | Attempted owned-session stop as cleanup, not retry. It also hit the30s MCP transport timeout; no successful stop response is claimed. |
| 23:09:11 | Restored original disabled root/Jcode MCP configuration contents. |
| 23:09:15 | Reloaded actual active MCP connection. |
| 23:09:23 | Confirmed configs byte-identical, no capsule directory, no barony.exe, exact generated fixture hash/size. |
| 23:09:26 | Actual reloaded MCP status: read_only=true, gameplay enabled=false/authorized=false, no active session; tests enabled=false/authorized=false, no active jobs. |

The reloaded server reports no processes launched by that new server instance. It does not erase or negate the one actual launch documented above. No process exit code was successfully retrieved through MCP, so no specific code or crash diagnosis is asserted.

## Confirmed failure: file-resolution boundary, not room geometry

Native stdout records:

```text
LoadMap ./\maps/automatia_recording_room_v1.lmp
Could not open 'C:\Program Files (x86)\Steam\steamapps\common\Barony\/./\maps/automatia_recording_room_v1.lmp': No such file or directory
warning: failed to open file './\maps/automatia_recording_room_v1.lmp' for map loading!
error: main map failed to load, aborting.
```

The generated file exists under the isolated session's maps directory, not under the licensed data root. The bridge fixes `-map=automatia_recording_room_v1.lmp` and creates that file in the session working directory. Native `openDataFile()` in `src/files.cpp` calls `completePath()` using the data-root default for a relative name. The real loader therefore searched the licensed directory instead of the generated session directory. This is a confirmed bridge-to-native resource-resolution integration defect.

This attempt never reached parsing of the generated map bytes. Floor, wall collision, player spawn, living health, no-nearby-hazard checks and actual map identity are all NOT VERIFIED, not failed geometry assertions. The native process logged INITIALIZING twice but no genuine UI_READY. No positive-focus/gameplay acceptance is claimed.

## Acceptance matrix for this grant

| Requirement | Result and evidence |
|---|---|
| Approved build and cached compatibility flags | PASS preflight, hash and actual MCP status. Not a15-character live acceptance claim. |
| Fixed fixture generated in isolated directory | PASS file existence/size/hash, but native access failed. |
| Native room loading | FAIL, confirmed missing file at resolved data-root path. |
| Genuine UI_READY / positive focus | NOT REACHED / NOT VERIFIED. |
| Owned single-player living player, spawn, floor, collision, nearby hazards | NOT VERIFIED because room did not load. |
| Immediate Bug Capsule checkpoint | NOT TESTED, readiness prerequisite failed. |
| Atomic W down/up consumed within two ticks / no stuck key | NOT TESTED. No input sent and none appears in the automation event log. |
| Early MCP capture, complete actions, canonical S.A.M., strict restore preflight, replay_ready=true | NOT TESTED. No capsule directory or successful capture response exists. |
| Session2 exact same-build replay | NOT STARTED, forbidden by failed Session1 prerequisite. |
| Correct checkpoint-relative replay event ticks | NOT TESTED. No new source events or replay dispatch/consumption. |
| Checkpoint-boundary / phase-aligned comparison | NOT TESTED, no matching new recording/replay pair. |
| Earliest deterministic divergence | Not applicable to this attempt. Earliest observed integration failure is map open, not a deterministic replay divergence. |
| Phase3E | Fresh workflow FAIL/BLOCKED at Session1. Historical replay FAIL unchanged. |
| Phase3F / S6 | NOT TESTED. No demonstration attempted. |
| No retry and launch budget | PASS: one actual launch, no retry, no Session2. |
| Cleanup / disabled authorizations | OS process absent, both configs restored and active MCP status disabled. No input-release or successful stop acknowledgement claimed. |

## Cleanup qualifications

No key or mouse injection was submitted, and no consumed input appears in the run log. Consequently there was no bridge-owned pressed input to release. Because genuine readiness was never reached and the process had already exited, no release command was sent to an unavailable command processor. The native log records resource/SDL shutdown. OS process absence, rather than a timed-out MCP stop response, is the concrete final-process evidence.

The30s MCP client transport limit is shorter than the authorized180s startup ceiling and does not imply a game startup timeout. `enter_test_level` waits directly for readiness and can remain blocked until its deadline after the game has exited. This explains why a synchronous status/stop request could not be used reliably during startup. It is a separate operational gap from the native missing-map failure. Do not interpret transport timeout as permission to resubmit launch.

## Remaining work and safe handoff

1. Correct isolated resource resolution using existing trusted native loading/mod mechanisms, without placing generated files in the licensed installation or touching player saves. Verify the selected mechanism with the real native path, not just Python byte decoding. The same mechanism must work during exact-capsule replay.
2. Add a focused regression for the working-directory/data-root distinction. Existing fixture bytes and mocked launch tests did not cover this boundary and must not be cited as native loader acceptance.
3. Make supervised startup observation compatible with the MCP transport deadline and terminate readiness waiting promptly on process exit. Optional-null argument handling also needs an explicit contract. No timing/focus/ownership check should be weakened.
4. Do not retry under this grant. A later fresh recording requires new explicit authorization after offline correction, followed by conditional exact replay if recording passes.

No runtime correction or new build was folded into this failed acceptance attempt. Historical capsules/evidence and intentionally dirty master worktree were preserved. This report records the live failure honestly rather than substituting the earlier offline test passes for end-user acceptance.
