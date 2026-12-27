# Supervised recording retry, 2026-11-05 UTC

## Outcome and scope

**Native fixture loading, bounded atomic recording, early capsule capture and static replay readiness PASS.** This is a recording/capture milestone, not an end-to-end replay PASS. One actual launch was used under the new one-session recording retry, with no automatic retry and no replay launch. Native restoration, cross-run checkpoint equivalence, replay dispatch/consumption and phase-aligned comparison remain NOT TESTED for this capsule. Historical failed sessions remain unchanged. Phase3F and S6 remain NOT TESTED.

The owner requested another session at23:36 UTC and confirmed desktop supervision at23:50:50 UTC after offline correction/testing. This was treated as one recording retry, not a new multi-launch/replay grant. Startup ceiling180s, active ceiling600s. The actual MCP launch request completed in35.7s with temporarily configured timeout_secs240, avoiding the previous30s transport failure. Both configs and their original30s default behavior were restored after cleanup.

## Exact source and evidence

- Session `32cb7d26-50f8-4ce6-80f7-33354213e826`, owned PID10512.
- Approved corrected Release executable `build-codex-master-steam-p3b/Release/barony.exe`, SHA256 `ff02bc219f3253c1f591a17cf2edc0dc279cb51e1b2ff8a925d99ce47d90b971`.
- Steamworks ON, BARONY_SUPER_MULTIPLAYER ON (15 slots/14 remote clients), EOS OFF, PlayFab OFF. No multiplayer/VR was entered and no suite was run through MCP.
- Approved licensed data directory `C:\Program Files (x86)\Steam\steamapps\common\Barony`.
- Fixture `automatia_recording_room_v1.lmp`,12382 bytes, SHA256 `254dde351be64918fb612b02d3b76210ef1c8de6e2542f511c13f13bd9fba608`.
- Exact capsule ID: `root0/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/bug-capsules/recording_retry_20261105_2352/manifest.json`.
- [Capsule manifest](../automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/bug-capsules/recording_retry_20261105_2352/manifest.json).
- [Consumed action stream](../automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/bug-capsules/recording_retry_20261105_2352/mcp_actions.json).
- [Native stdout and UI protocol](../automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/stdout.log).
- [Automation events](../automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/evidence/run-1793922719-1/logs/automation.jsonl).
- [Phase-labelled timeline](../automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/evidence/run-1793922719-1/timeline.jsonl).
- [Actual room screenshot, tick347](../automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/evidence/run-1793922719-1/screenshots/tick_000000000347_computer_use.png).
- [Machine-readable observation and capsule hashes](../automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/supervised_recording_observation.json). This is an observation record, not a fabricated runner result or replacement capsule manifest.

## Offline corrections before this launch

`src/files.cpp` now uses `BaronyResourcePaths::absoluteMapSource` in new `src/automatia_resource_path.hpp` to freeze the PhysFS-selected map source against the process CWD before `openDataFile` can incorrectly prefix the licensed datadir. Search precedence is unchanged. No generated file was placed in the licensed installation. `tests/automatia_ui_tests.cpp` exercises the exact production resolver with real distinct session/licensed files in an exclusively named system temporary directory, including absolute roots and invalid empty roots. The original existing dirty work in files.cpp was preserved.

`tools/automatia_mcp.py` now uses its process-aware readiness wait for isolated startup and distinguishes native exit BLOCKED from actual TIMEOUT. Already-set readiness is handled without a false timeout. `tests/automatia_mcp_execution_tests.py` adds a regression where the process has exited with180s remaining and verifies prompt cleanup with no relaunch. Optional absent timeout arguments were omitted rather than submitted as null.

Corrected native Release build succeeded. Focused native CTest4/4 passed. Python game control63, execution21, and inspection31 passed, with one Windows symlink-privilege skip:115 passed/1 skipped. These offline tests alone did not prove native loading; this live run supplies that missing observation.

## Native room and player verification

Native stdout records an **absolute isolated-session map path** and successful load as format version1. Genuine `AUTOMATIA_UI ... stage:UI_READY` was emitted. The fixed-profile tool returned READY with fresh matching-session living single-player telemetry at tick8:

- local slot0, HP40/MP20, authored layer0/playable floor0;
- expected center position `[264,264,-1]`, rotation `[0,0,0]`, zero velocity;
- map identity `automatia_recording_room_v1.lmp`, level0, network disabled;
- fresh focus age0ms, SDL keyboard/input focus and Windows foreground match all positive;
- no held keys or mouse buttons.

The actual screenshot shows a stable tiled floor/ceiling and no visible nearby hazard or hostile. Reinspection of the exact loaded file confirms32x32 dimensions, tile4 floor everywhere, tile2 collision walls on all boundaries, empty obstacle interior, and exactly one authored player-start entity at256,256, which native placement centers at264,264. The player remained alive at fixed render_z-1 before and after the short movement, HP40/MP20 unchanged. No map transition occurred.

**Limit:** This demonstrates authored enclosure, native loading/spawn and local floor support, not a physical wall-contact collision test. No extra movement toward a wall was authorized/performed. Distant walls are dark in the screenshot. No comprehensive threat AI survey is inferred from the screenshot or runtime entity count, which includes generated player/UI entities. No authored hostile entity exists in this fixture.

Startup logs also contain relative-path language/UI/compendium lookup errors and a custom-map catalogue hash warning (`8504 should be -1`). Native `verifyMapHash` returns false for maps absent from its shipped catalogue, even if loading succeeds. This is not the previously fixed missing-map failure, nor a byte mismatch against this run's pinned fixture SHA256. Broader asset-warning cleanup is not claimed or folded into this acceptance run.

## Exact recording timeline

| Tick | Observation |
|---|---|
| 8 | First tool readiness telemetry: living/focused owned room at264,264,-1. |
| 347 | Requested actual room screenshot. |
| 1123 | Fresh capsule preflight: same living/focused state, zero velocity/held input. |
| 1124 | Checkpoint `recording_retry_20261105_2352` armed, action stream recording enabled, request4. |
| 1395 | Pre-tap fresh focus/player verification, player still264,264. |
| 1396 | Request6 atomic `key_tap W` queued with consumed=false; separate SDL_PollEvent down consumption effective_down=true. |
| 1397 | Runtime safety boundary released W, separately recorded consumed=true/effective_down=false, request6. |
| 1398 | Verification query: held keys empty, HP40, x264.49027920046876/y264. |
| 1637 | Early MCP capture succeeded; complete replay capsule and replay_ready=true. |
| 1891 | Post-capture state: HP40/MP20, x265.12063817250015/y264/z-1, held keys empty. |
| 2151/2152 | Explicit keyboard/mouse release-all accepted, both released_count0. |

The actual consumed W-down/up gap is **one simulation tick**, within the two-tick bound. Down frame1580, up frame1582. Up is deliberately labelled `runtime_input_safety_boundary`, not falsely described as SDL_PollEvent delivery. One atomic tool call produced both edges without another AI reasoning turn. Queue acceptance was not used as consumption proof. The action stream contains precisely consumed key_down sequence1 at1396 and key_up sequence2 at1397.

Checkpoint arming followed screenshot verification approximately22s after initial readiness; it was not literally in the first readiness tick. Player position/health/velocity remained unchanged through the pre-tap query, so no recording movement was occurring during this inspection delay. Capture happened about33s after readiness, far below600s active timeout. The manifest field `failure_tick` is the capture endpoint1637, not evidence that the player died or the capture failed.

## Capsule and checkpoint-phase acceptance

The actual MCP capture response reported captured=true, complete_replay_capsule=true, static_restore_preflight=true, action_stream_event_count2, checkpoint1124/failure1637, replay_ready=true. All six required nonempty files exist: manifest, checkpoint, character, replay, diagnostics and mcp_actions. Disabled-mode inspect_capsule independently revalidated these same files after stopping the process.

Canonical S.A.M. fingerprint is the **present empty string**, the documented canonical stock/no-mods representation, sam_mod_count0. It is not a missing field. Timing fields ticks/completion_time1124, level0, secret_level=false, map_seed0 are valid. Logical replay contains513 frames covering checkpoint1124 to capture1637. No VR/network replay component exists. Native restore will still have to compare this fingerprint against its active catalog; static validity does not prove actual native restoration or mod compatibility.

At tick1124 the timeline retains two distinct state samples:

1. `sample_phase:checkpoint_boundary`, ordinal1, root_hash4159772196199520893, PLAYER hash7966493181369419277.
2. `sample_phase:post_simulation`, ordinal2, root_hash3437236571359526644.

[Boundary state](../automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/evidence/run-1793922719-1/state/tick_000000001124.json) and [post-simulation state](../automatia-tests/results/mcp-game/32cb7d26-50f8-4ce6-80f7-33354213e826/evidence/run-1793922719-1/state/tick_000000001124_sample_02.json) both exist, so the boundary was not overwritten by a same-tick sample. Their timer/entity hashes differ, demonstrating why phase must be aligned. The boundary player's position/rotation/velocity agrees with the exported checkpoint. There is no restored counterpart yet, so no cross-run equivalence or earliest replay divergence is claimed.

## Exact future replay gate

Do not rebuild or change the pinned executable, capsule files, fixture bytes, data selection or zero-mod configuration before a separately authorized replay. Expected down/up absolute source ticks are **1396/1397**, checkpoint-relative offsets **+272/+273 from1124**. The capture endpoint is1637. Do not normalize the first event to replay activation or compare merely by final position/input count. Native restore, real UI_READY/focus, checkpoint_boundary-versus-checkpoint_boundary equality, exact dispatch and consumption ticks, and post_simulation phase-aligned state comparison remain mandatory.

No replay was launched in this retry. No Phase3F demonstration was attempted. S6 focus-loss rejection remains NOT TESTED because no live input was attempted while unfocused. Historical Phase3E end-to-end FAIL is not promoted to PASS by this recording milestone.

## Cleanup and preservation

Explicit release-all accepted with no held input. Owned stop returned STOPPED/process_alive=false, PID10512 exit1, which is intentional Windows Job Object cleanup, not an independently demonstrated crash. OS tasklist confirmed no barony.exe. Both MCP configs were restored to their exact original disabled contents, including removal of temporary timeout_secs240, and the actual active MCP connection was reloaded. Status at23:53:15 UTC confirmed read_only=true, gameplay enabled/authorized=false, test execution enabled/authorized=false, no active game/jobs.

Original saves, shipped maps, old capsules and all prior failed-run evidence remain preserved. No reset, clean, stash, checkout, commit or push was used. New capsule component hashes and the pinned executable/fixture are recorded separately for the next same-build check.
