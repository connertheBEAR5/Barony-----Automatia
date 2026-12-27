"""End-to-end Phase 3E fail-closed acceptance evaluator regressions."""
import copy
import hashlib
import json
import pathlib
import sys
import tempfile
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import automatia_phase3e_acceptance as acceptance  # noqa: E402


def sample(tick, phase, root, hash_version=1):
    category_names = acceptance.CANONICAL_CATEGORIES[hash_version]
    categories = {name: root + index + 1
                  for index, name in enumerate(sorted(category_names))}
    return {"record_type": "state", "tick": tick, "sample_phase": phase,
            "hash_version": hash_version, "root_hash": root,
            "categories": categories}


def event(name, **fields):
    return {"record_type": "event", "event": name, **fields}


def fixture(hash_version=1):
    capsule = {"session_id": "capsule-session", "build_identity": "build-v1",
               "checkpoint_tick": 10, "failure_tick": 13,
               "events": [
                   {"sequence": 1, "tick": 12, "frame": 30, "type": "key_down", "key": "W", "consumed": True},
                   {"sequence": 2, "tick": 13, "frame": 32, "type": "key_up", "key": "W", "consumed": True},
               ]}
    manifest = {"format": acceptance.FORMAT,
                "version": acceptance.REFERENCE_COVERAGE_VERSION,
                "capsule_session_id": "capsule-session", "capsule_created_by_build": "build-v1",
                "reference_executable_sha256": "a" * 64,
                "approved_executable_sha256": "a" * 64,
                "reference_run_id": "source-run", "reference_timeline_sha256": "source-hash",
                "reference_metadata_build": "build-v1", "hash_version": hash_version,
                "comparison": "root_and_categories_exact",
                "mandatory_samples": [{"tick": 10, "phase": "checkpoint_boundary"}],
                "mandatory_ranges": [{"start_tick": 11, "end_tick": 13, "phase": "post_simulation"}],
                "event_contract": {"dispatch_tick": "exact_recorded_simulation_tick",
                                    "consumption_order": "same_event_after_dispatch_before_next_required_event",
                                    "consumption_tick_delta_min": 0, "consumption_tick_delta_max": 0,
                                    "source_frame_is_not_simulation_tick": True}}
    reference = [sample(10, "checkpoint_boundary", 100, hash_version),
                 sample(11, "post_simulation", 110, hash_version),
                 sample(12, "post_simulation", 120, hash_version),
                 sample(13, "post_simulation", 130, hash_version),
                 event("keyboard_event_consumed", session_id="capsule-session", key="W", phase="down", tick=12, frame=30, consumed=True),
                 event("keyboard_event_consumed", session_id="capsule-session", key="W", phase="up", tick=13, frame=32, consumed=True)]
    replay = [sample(10, "checkpoint_boundary", 100, hash_version),
              sample(11, "post_simulation", 110, hash_version),
              sample(12, "post_simulation", 120, hash_version),
              sample(13, "post_simulation", 130, hash_version),
              event("checkpoint_restored", tick=10),
                event("mcp_action_stream_replay_queued", owned_session_id="owned-session",
                    recorded_session_id="capsule-session", event_count=2),
              event("mcp_action_stream_replay_started", owned_session_id="owned-session",
                    recorded_session_id="capsule-session", event_count=2,
                    ui_ready=True, game_window_focused=True, focus_state_fresh=True,
                    sdl_keyboard_focus_matches_game_window=True, sdl_window_input_focus=True,
                    native_foreground_check_required=True, native_foreground_check_available=True,
                    native_foreground_matches_game_window=True),]
    for seq, tick, typ, phase in ((1, 12, "key_down", "down"), (2, 13, "key_up", "up")):
        replay.append(event("mcp_action_stream_event_queued", sequence=seq, type=typ, key="W",
                            expected_source_tick=tick, checkpoint_tick=10,
                            checkpoint_relative_offset=tick - 10,
                            expected_source_frame=30 if seq == 1 else 32,
                            tick=tick, timing_aligned=True))
        replay.append(event("mcp_action_stream_event_dispatched", sequence=seq, type=typ, key="W",
                            expected_source_tick=tick, checkpoint_tick=10,
                            checkpoint_relative_offset=tick - 10,
                            expected_source_frame=30 if seq == 1 else 32,
                            tick=tick, timing_aligned=True))
        replay.append(event("mcp_action_stream_event_consumed", sequence=seq, type=typ, key="W",
                            expected_source_tick=tick, checkpoint_tick=10,
                            checkpoint_relative_offset=tick - 10,
                            expected_source_frame=30 if seq == 1 else 32,
                            tick=tick, timing_aligned=True,
                            consumption_tick_delta=0, source="automatia_action_stream_replay"))
        replay.append(event("keyboard_input", source="automatia_action_stream_replay", key="W",
                            phase=phase, tick=tick))
    replay.extend([
        event("mcp_action_stream_playback_terminal", status="COMPLETE", expected_event_count=2,
              dispatched_event_count=2, consumed_event_count=2, held_key_count=0,
              held_button_count=0, pending_release_count=0, tick=13),
        event("logical_replay_completed", tick=13, failure_tick=13),
    ])
    native = {"status": "PASS", "result_version": 1, "assertion_failures": [], "failure_categories": []}
    terminal = {"format": "automatia-bridge-terminal", "version": 1,
                "session_id": "owned-session", "session_status": "STOPPED", "exit_code": 1,
                "process_alive": False, "cleanup_complete": True, "cleanup_reason": "explicit_stop",
                "ui_ready_observed": True, "readiness_events": [{"stage": "UI_READY"}],
                "held_bridge_keys_before_cleanup": [], "held_bridge_buttons_before_cleanup": [],
                "release_commands_accepted": True,
                "last_state": {"playback_terminal_status": "COMPLETE", "playback_queue_activated": False,
                                "playback_held_key_count": 0, "playback_held_button_count": 0,
                                "playback_pending_consumption_count": 0}}
    stdout = [{"control_protocol_version": 1, "type": "readiness", "stage": "UI_READY"},
              {"control_protocol_version": 1, "type": "action_stream_playback", "status": "COMPLETE"}]
    return capsule, manifest, reference, replay, native, terminal, stdout


def mixed_input_fixture():
    data = list(fixture())
    capsule, _, reference, replay, _, _, _ = data
    actions = [
        {"sequence": 1, "tick": 12, "frame": 30, "type": "key_down", "key": "W", "consumed": True},
        {"sequence": 2, "tick": 12, "frame": 30, "type": "mouse_move", "x": 18, "y": 24,
         "window_width": 1280, "window_height": 720, "consumed": True},
        {"sequence": 3, "tick": 13, "frame": 32, "type": "mouse_button_down", "button": "left",
         "x": 24, "y": 30, "window_width": 1280, "window_height": 720, "consumed": True},
        {"sequence": 4, "tick": 13, "frame": 32, "type": "key_up", "key": "W", "consumed": True},
    ]
    capsule["events"] = actions
    reference.extend([
        event("mouse_input", session_id="capsule-session", tick=12, frame=30,
              stage="EVENT_CONSUMED_BY_GAME_INPUT", event_type="motion_consumed",
              button="none", x_window_logical=18, y_window_logical=24, accepted=True,
              source="automatia_game_window_sdl"),
        event("mouse_input", session_id="capsule-session", tick=13, frame=32,
              stage="EVENT_CONSUMED_BY_GAME_INPUT", event_type="button_down_consumed",
              button="left", x_window_logical=24, y_window_logical=30, accepted=True,
              source="automatia_game_window_sdl"),
    ])

    replaceable = {
        "mcp_action_stream_event_queued", "mcp_action_stream_event_dispatched",
        "mcp_action_stream_event_consumed", "mcp_action_stream_playback_terminal",
        "keyboard_input", "logical_replay_completed",
    }
    replay[:] = [row for row in replay if row.get("event") not in replaceable]
    for row in replay:
        if row.get("event") in {"mcp_action_stream_replay_queued", "mcp_action_stream_replay_started"}:
            row["event_count"] = len(actions)

    for action in actions:
        identity = {"sequence": action["sequence"], "type": action["type"]}
        if "key" in action:
            identity["key"] = action["key"]
        if "button" in action:
            identity["button"] = action["button"]
        if action["type"].startswith("mouse_"):
            identity.update(x=action["x"], y=action["y"])
        common = {
            **identity,
            "expected_source_tick": action["tick"],
            "checkpoint_tick": 10,
            "checkpoint_relative_offset": action["tick"] - 10,
            "expected_source_frame": action["frame"],
            "tick": action["tick"],
            "timing_aligned": True,
        }
        replay.append(event("mcp_action_stream_event_queued", **common))
        replay.append(event("mcp_action_stream_event_dispatched", **common))
        replay.append(event("mcp_action_stream_event_consumed", **common,
                            frame=action["frame"], consumption_tick_delta=0,
                            source="automatia_action_stream_replay"))
        if action["type"] in {"key_down", "key_up"}:
            replay.append(event("keyboard_input", source="automatia_action_stream_replay",
                                key=action["key"],
                                phase="down" if action["type"] == "key_down" else "up",
                                tick=action["tick"]))
    replay.extend([
        event("mcp_action_stream_playback_terminal", status="COMPLETE",
              expected_event_count=len(actions), dispatched_event_count=len(actions),
              consumed_event_count=len(actions), held_key_count=0, held_button_count=0,
              pending_release_count=0, tick=13),
        event("logical_replay_completed", tick=13, failure_tick=13),
    ])
    return data


def evaluate(data):
    capsule, manifest, reference, replay, native, terminal, stdout = data
    return acceptance.evaluate_documents(capsule=capsule, manifest=manifest,
                                         reference_rows=reference, replay_rows=replay,
                                         native_result=native, bridge_terminal=terminal,
                                         stdout_rows=stdout,
                                         reference_hash_matches=True,
                                         capsule_hash_matches=True)


class EndToEndAcceptance(unittest.TestCase):
    def test_complete_consistent_evidence_passes(self):
        self.assertEqual(evaluate(fixture())["status"], "PASS")

    def test_mixed_keyboard_mouse_stream_requires_correlated_consumption(self):
        data = mixed_input_fixture()
        result = evaluate(data)
        self.assertEqual(result["status"], "PASS", result["reasons"])

        missing_mouse_consumption = list(mixed_input_fixture())
        missing_mouse_consumption[3] = [
            row for row in missing_mouse_consumption[3]
            if not (row.get("event") == "mcp_action_stream_event_consumed"
                    and row.get("type") == "mouse_move")
        ]
        result = evaluate(missing_mouse_consumption)
        self.assertNotEqual(result["status"], "PASS")
        self.assertIn("EVENT_ACCOUNTING_MISMATCH",
                      {reason["code"] for reason in result["reasons"]})

        missing_source_mouse_record = list(mixed_input_fixture())
        missing_source_mouse_record[2] = [
            row for row in missing_source_mouse_record[2]
            if not (row.get("event") == "mouse_input"
                    and row.get("event_type") == "motion_consumed")
        ]
        result = evaluate(missing_source_mouse_record)
        self.assertNotEqual(result["status"], "PASS")
        self.assertIn("REFERENCE_INCOMPATIBLE",
                      {reason["code"] for reason in result["reasons"]})

        altered_mouse_identity = list(mixed_input_fixture())
        consumed = next(row for row in altered_mouse_identity[3]
                        if row.get("event") == "mcp_action_stream_event_consumed"
                        and row.get("type") == "mouse_button_down")
        consumed["x"] += 1
        result = evaluate(altered_mouse_identity)
        self.assertNotEqual(result["status"], "PASS")
        self.assertIn("EVENT_IDENTITY_MISMATCH",
                      {reason["code"] for reason in result["reasons"]})

    def test_hash_v2_requires_and_compares_player_runtime_category(self):
        data = fixture(hash_version=2)
        self.assertEqual(evaluate(data)["status"], "PASS")

        data = list(fixture(hash_version=2))
        data[2][0]["categories"].pop("PLAYER_RUNTIME")
        data[3][0]["categories"].pop("PLAYER_RUNTIME")
        result = evaluate(data)
        self.assertNotEqual(result["status"], "PASS")
        self.assertIn("INVALID_STATE_SAMPLE", {reason["code"] for reason in result["reasons"]})

    def test_hash_v3_and_v4_require_and_compare_player_runtime_category(self):
        for hash_version in (3, 4):
            data = fixture(hash_version=hash_version)
            self.assertEqual(evaluate(data)["status"], "PASS")

            data = list(fixture(hash_version=hash_version))
            data[2][0]["categories"].pop("PLAYER_RUNTIME")
            data[3][0]["categories"].pop("PLAYER_RUNTIME")
            result = evaluate(data)
            self.assertNotEqual(result["status"], "PASS")
            self.assertIn("INVALID_STATE_SAMPLE",
                          {reason["code"] for reason in result["reasons"]})

    def test_hash_v2_rejects_rows_from_a_different_hash_contract(self):
        data = list(fixture(hash_version=2))
        data[3][0] = sample(10, "checkpoint_boundary", 100, hash_version=1)
        result = evaluate(data)
        self.assertNotEqual(result["status"], "PASS")
        self.assertIn("INVALID_STATE_SAMPLE", {reason["code"] for reason in result["reasons"]})

    def test_hash_v4_rejects_rows_from_a_different_hash_contract(self):
        data = list(fixture(hash_version=4))
        data[3][0] = sample(10, "checkpoint_boundary", 100, hash_version=3)
        result = evaluate(data)
        self.assertNotEqual(result["status"], "PASS")
        self.assertIn("INVALID_STATE_SAMPLE", {reason["code"] for reason in result["reasons"]})

    def test_unverified_capsule_or_reference_hash_never_passes(self):
        data = fixture()
        result = acceptance.evaluate_documents(
            capsule=data[0], manifest=data[1], reference_rows=data[2], replay_rows=data[3],
            native_result=data[4], bridge_terminal=data[5], stdout_rows=data[6])
        self.assertNotEqual(result["status"], "PASS")
        self.assertIn("REFERENCE_INCOMPATIBLE", {r["code"] for r in result["reasons"]})
        self.assertIn("CAPSULE_INTEGRITY_FAILURE", {r["code"] for r in result["reasons"]})
        data = fixture()
        result = acceptance.evaluate_documents(
            capsule=data[0], manifest=data[1], reference_rows=data[2], replay_rows=data[3],
            native_result=data[4], bridge_terminal=data[5], stdout_rows=data[6],
            reference_hash_matches="yes", capsule_hash_matches="yes")
        self.assertNotEqual(result["status"], "PASS")

    def test_missing_reference_timeline_is_incomplete(self):
        data = list(fixture())
        data[2] = None
        result = evaluate(data)
        self.assertEqual(result["status"], "INCOMPLETE")
        self.assertIn("REFERENCE_EVIDENCE_MISSING", {r["code"] for r in result["reasons"]})

    def test_reference_and_replay_coverage_gaps_never_vacuously_pass(self):
        for index, key, reason_code in ((2, (12, "post_simulation"), "REFERENCE_EVIDENCE_MISSING"),
                                        (3, (12, "post_simulation"), "REPLAY_SAMPLE_MISSING")):
            data = list(fixture())
            data[index] = [r for r in data[index] if acceptance._sample_key(r) != key]
            result = evaluate(data)
            self.assertNotEqual(result["status"], "PASS")
            self.assertIn(reason_code, {r["code"] for r in result["reasons"]})

    def test_duplicate_and_unexpected_reference_or_replay_samples_fail(self):
        for index, sample_row, expected_code in (
                (2, sample(12, "post_simulation", 120), "DUPLICATE_REFERENCE_SAMPLE"),
                (3, sample(12, "post_simulation", 120), "DUPLICATE_REPLAY_SAMPLE"),
                (2, sample(12, "extra_phase", 120), "UNEXPECTED_REFERENCE_SAMPLE"),
                (3, sample(12, "extra_phase", 120), "UNEXPECTED_REPLAY_SAMPLE")):
            data = list(fixture())
            data[index].append(sample_row)
            result = evaluate(data)
            self.assertEqual(result["status"], "FAIL")
            self.assertIn(expected_code, {r["code"] for r in result["reasons"]})

    def test_empty_coverage_and_phase_tick_incompatibility_reject(self):
        for mutate in (
            lambda d: d[1].update(mandatory_samples=[], mandatory_ranges=[]),
            lambda d: d[3].__setitem__(0, sample(10, "wrong_phase", 100)),
            lambda d: d[3].__setitem__(0, sample(9, "checkpoint_boundary", 100)),
        ):
            data = fixture(); mutate(data)
            self.assertNotEqual(evaluate(data)["status"], "PASS")

    def test_restore_capture_is_not_comparable_to_source_checkpoint_boundary(self):
        data = fixture()
        data[3][0] = sample(10, "checkpoint_restore", 100)
        result = evaluate(data)
        self.assertEqual(result["status"], "FAIL")
        codes = {reason["code"] for reason in result["reasons"]}
        self.assertIn("REPLAY_SAMPLE_MISSING", codes)
        self.assertIn("UNEXPECTED_REPLAY_SAMPLE", codes)

    def test_state_hash_divergence_is_fail(self):
        data = fixture(); data[3][2]["root_hash"] = 999
        result = evaluate(data)
        self.assertEqual(result["status"], "FAIL")
        self.assertTrue(any(r["code"] == "STATE_DIVERGENCE" and "tick=12" in r["detail"]
                            for r in result["reasons"]))

    def test_all_515_reference_points_diverge_from_checkpoint_boundary(self):
        data = list(fixture())
        points = [(1124, "checkpoint_boundary")] + [
            (tick, "post_simulation") for tick in range(1124, 1638)]
        data[0]["checkpoint_tick"] = 1124
        data[0]["failure_tick"] = 1637
        data[1]["mandatory_samples"] = [{"tick": 1124, "phase": "checkpoint_boundary"}]
        data[1]["mandatory_ranges"] = [{"start_tick": 1124, "end_tick": 1637,
                                         "phase": "post_simulation"}]
        data[0]["events"] = []
        data[2] = [sample(tick, phase, 1000 + index)
                   for index, (tick, phase) in enumerate(points)]
        data[3] = [sample(tick, phase, 2000 + index)
                   for index, (tick, phase) in enumerate(points)] + [
            event("checkpoint_restored", tick=1124),
            event("logical_replay_completed", tick=1637, failure_tick=1637),
            event("mcp_action_stream_playback_terminal", status="COMPLETE",
                  expected_event_count=0, dispatched_event_count=0,
                  consumed_event_count=0, held_key_count=0,
                  held_button_count=0, pending_release_count=0)]
        result = evaluate(data)
        self.assertEqual(result["status"], "FAIL")
        self.assertEqual(result["reference_coverage_count"], 515)
        self.assertEqual(len(result["phase_comparisons"]), 515)
        self.assertTrue(all(row["status"] == "DIVERGED" for row in result["phase_comparisons"]))
        first = result["phase_comparisons"][0]
        self.assertEqual((first["tick"], first["phase"]), (1124, "checkpoint_boundary"))
        self.assertIn("tick=1124 phase=checkpoint_boundary",
                      " ".join(reason["detail"] for reason in result["reasons"]
                               if reason["code"] == "STATE_DIVERGENCE"))

    def test_incompatible_reference_comparison_schema_fails_closed(self):
        data = fixture()
        data[1]["comparison"] = "unrecognized_canonicalization"
        result = evaluate(data)
        self.assertEqual(result["status"], "FAIL")
        self.assertIn("REFERENCE_INCOMPATIBLE", {reason["code"] for reason in result["reasons"]})

    def test_completed_playback_cannot_override_checkpoint_divergence(self):
        data = fixture()
        data[3][0]["root_hash"] = 999
        result = evaluate(data)
        self.assertEqual(result["status"], "FAIL")
        self.assertTrue(any(row.get("event") == "mcp_action_stream_playback_terminal"
                            and row.get("status") == "COMPLETE" for row in data[3]))
        self.assertIn("STATE_DIVERGENCE", {reason["code"] for reason in result["reasons"]})

    def test_wrong_duplicate_and_mistimed_events_reject(self):
        mutations = (
            lambda d: d[3].__setitem__(7, event("mcp_action_stream_event_dispatched", sequence=2,
                type="key_down", key="W", tick=12, timing_aligned=True)),
            lambda d: d[3].append(copy.deepcopy(d[3][8])),
            lambda d: d[3][8].update(tick=11),
            lambda d: d[3][8].update(tick=14),
        )
        for mutate in mutations:
            data = fixture(); mutate(data)
            self.assertNotEqual(evaluate(data)["status"], "PASS")

    def test_missing_consumption_cancel_and_logical_only_pass_reject(self):
        mutations = (
            lambda d: d[3].__delitem__(9),
            lambda d: d[3].append(event("mcp_action_stream_replay_cancelled", reason="focus lost")),
            lambda d: d[3].__setitem__(-1, event("logical_replay_completed", tick=13)),
        )
        for mutate in mutations:
            data = fixture(); mutate(data)
            self.assertNotEqual(evaluate(data)["status"], "PASS")
        data = fixture(); data[4]["status"] = "FAIL"
        self.assertNotEqual(evaluate(data)["status"], "PASS")
        data = list(fixture())
        data[3][-2]["status"] = "FAILED"
        self.assertEqual(evaluate(data)["status"], "FAIL")

    def test_playback_start_order_and_unknown_replay_records_reject(self):
        data = fixture()
        queue_index = next(i for i, r in enumerate(data[3])
                           if r.get("event") == "mcp_action_stream_replay_queued")
        start_index = next(i for i, r in enumerate(data[3])
                           if r.get("event") == "mcp_action_stream_replay_started")
        data[3][queue_index], data[3][start_index] = data[3][start_index], data[3][queue_index]
        self.assertEqual(evaluate(data)["status"], "FAIL")
        data = fixture()
        data[3].append(event("mcp_action_stream_unexpected_input", source="automatia_action_stream_replay"))
        self.assertEqual(evaluate(data)["status"], "FAIL")

    def test_reference_path_evaluator_pins_source_and_rejects_escape(self):
        data = fixture()
        with tempfile.TemporaryDirectory() as temp:
            root = pathlib.Path(temp)
            run_dir = root / "evidence" / "source-run"
            run_dir.mkdir(parents=True)
            actions_path = root / "actions.json"
            coverage_path = root / "coverage.json"
            reference_path = run_dir / "timeline.jsonl"
            replay_path = root / "replay.jsonl"
            native_path = root / "native.json"
            bridge_path = root / "bridge.json"
            stdout_path = root / "stdout.txt"
            actions_path.write_text(json.dumps(data[0]), encoding="utf-8")
            reference_bytes = b"".join((json.dumps(row, separators=(",", ":")) + "\n").encode()
                                        for row in data[2])
            reference_path.write_bytes(reference_bytes)
            data[1]["reference_timeline"] = "evidence/source-run/timeline.jsonl"
            data[1]["reference_timeline_sha256"] = hashlib.sha256(reference_bytes).hexdigest()
            data[1]["action_stream_sha256"] = hashlib.sha256(actions_path.read_bytes()).hexdigest()
            coverage_path.write_text(json.dumps(data[1]), encoding="utf-8")
            replay_path.write_bytes(b"".join((json.dumps(row, separators=(",", ":")) + "\n").encode()
                                             for row in data[3]))
            native_path.write_text(json.dumps(data[4]), encoding="utf-8")
            bridge_path.write_text(json.dumps(data[5]), encoding="utf-8")
            stdout_path.write_text("".join("AUTOMATIA_UI " + json.dumps(row) + "\n" for row in data[6]),
                                   encoding="utf-8")
            result = acceptance.evaluate_paths(root, actions_path, coverage_path, replay_path,
                                               native_path, bridge_path, stdout_path)
            self.assertEqual(result["status"], "INCOMPLETE", result)
            self.assertIn("SESSION_EVIDENCE_MANIFEST_MISSING",
                          {reason["code"] for reason in result["reasons"]})
            failed_terminal = copy.deepcopy(data[5])
            failed_terminal["last_state"]["playback_terminal_status"] = "FAILED"
            bridge_path.write_text(json.dumps(failed_terminal), encoding="utf-8")
            malformed = b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"UI_READY"}\n'
            malformed += b'AUTOMATIA_UI [["control_protocol_version",1],["type","action_stream_playback"],{"status":"FAILED"}]\n'
            stdout_path.write_bytes(malformed)
            missing_timeline = root / "missing-native" / "timeline.jsonl"
            result = acceptance.evaluate_paths(root, actions_path, coverage_path, missing_timeline,
                                               root / "missing-native" / "result.json",
                                               bridge_path, stdout_path)
            codes = {reason["code"] for reason in result["reasons"]}
            self.assertEqual(result["status"], "FAIL", result)
            self.assertIn("PLAYBACK_FAILED", codes)
            self.assertIn("EVIDENCE_INCOMPLETE", codes)
            self.assertEqual(len(result["native_stdout_protocol_errors"]), 1)
            self.assertTrue(result["native_stdout_protocol_errors"][0]["raw_record_base64"])
            data[1]["reference_timeline"] = "../outside.jsonl"
            coverage_path.write_text(json.dumps(data[1]), encoding="utf-8")
            result = acceptance.evaluate_paths(root, actions_path, coverage_path, replay_path,
                                               native_path, bridge_path, stdout_path)
            self.assertEqual(result["status"], "FAIL")
            self.assertIn("REFERENCE_EVIDENCE_MISSING",
                          {reason["code"] for reason in result["reasons"]})

    def test_preserved_capsule_coverage_is_complete_but_source_build_pin_conflicts(self):
        capsule_dir = ROOT / "automatia-tests" / "results" / "mcp-game" / \
            "32cb7d26-50f8-4ce6-80f7-33354213e826" / "bug-capsules" / "recording_retry_20261105_2352"
        capsule = json.loads((capsule_dir / "mcp_actions.json").read_text(encoding="utf-8"))
        manifest = json.loads((ROOT / "tests" / "fixtures" / "phase3e_reference_coverage.json")
                              .read_text(encoding="utf-8"))
        reference_path = ROOT / manifest["reference_timeline"]
        reference_bytes = reference_path.read_bytes()
        self.assertEqual(hashlib.sha256(reference_bytes).hexdigest(),
                         manifest["reference_timeline_sha256"])
        self.assertEqual(hashlib.sha256((capsule_dir / "mcp_actions.json").read_bytes()).hexdigest(),
                         manifest["action_stream_sha256"])
        observation_path = (ROOT / "automatia-tests" / "results" / "mcp-game"
                            / "32cb7d26-50f8-4ce6-80f7-33354213e826"
                            / "supervised_recording_observation.json")
        observation = json.loads(observation_path.read_text(encoding="utf-8"))
        self.assertEqual(observation["session_id"], manifest["capsule_session_id"])
        self.assertNotEqual(observation["executable_sha256"],
                            manifest["approved_executable_sha256"])
        reference_rows = acceptance._read_jsonl(reference_path)
        points = acceptance._coverage_points(manifest)
        reasons = []
        indexed = acceptance._index_samples(reference_rows, points, reasons, "reference",
                                            manifest.get("hash_version"))
        acceptance._verify_reference_provenance(capsule, reference_rows, manifest, reasons)
        self.assertEqual(len(points), 515)
        self.assertEqual(len(indexed), len(points))
        self.assertIn("REFERENCE_INCOMPATIBLE", {reason["code"] for reason in reasons})

    def test_reference_executable_observation_is_hash_and_build_bound(self):
        with tempfile.TemporaryDirectory() as temp:
            root = pathlib.Path(temp)
            session_id = "source-session"
            observation_path = (root / "automatia-tests" / "results" / "mcp-game"
                                / session_id / "supervised_recording_observation.json")
            observation_path.parent.mkdir(parents=True)
            source_hash = "b" * 64
            observation = {"format": "automatia-supervised-recording-observation",
                           "session_id": session_id, "executable_sha256": source_hash}
            observation_path.write_text(json.dumps(observation), encoding="utf-8")
            manifest = {"format": acceptance.FORMAT,
                        "version": acceptance.REFERENCE_COVERAGE_VERSION,
                        "capsule_session_id": session_id,
                        "reference_executable_sha256": source_hash,
                        "approved_executable_sha256": source_hash,
                        "source_executable_observation": observation_path.relative_to(root).as_posix(),
                        "source_executable_observation_sha256": hashlib.sha256(
                            observation_path.read_bytes()).hexdigest()}
            verified_path, verified_hash = acceptance._reference_executable_observation(root, manifest)
            self.assertEqual(verified_path, observation_path)
            self.assertEqual(verified_hash, source_hash)
            manifest["approved_executable_sha256"] = "c" * 64
            with self.assertRaisesRegex(ValueError, "do not match"):
                acceptance._reference_executable_observation(root, manifest)

    def test_unclean_input_and_unconfirmed_focus_reject(self):
        for mutate in (
            lambda d: d[3][-2].update(pending_release_count=1),
            lambda d: d[3][-2].update(held_key_count=1),
            lambda d: d[5]["last_state"].update(playback_held_key_count=1),
            lambda d: d[5].update(release_commands_accepted=False),
            lambda d: d[5]["last_state"].update(playback_queue_activated=True),
            lambda d: d[3][6].update(focus_state_fresh=False),
        ):
            data = fixture(); mutate(data)
            self.assertNotEqual(evaluate(data)["status"], "PASS")
        data = fixture(); data[6].clear()
        self.assertNotEqual(evaluate(data)["status"], "PASS")

    def test_focus_loss_during_playback_is_fail_not_incomplete(self):
        data = fixture()
        data[3].insert(8, event("window_focus_transition", focus={"overall_focus": False}, tick=12))
        result = evaluate(data)
        self.assertEqual(result["status"], "FAIL")
        self.assertIn("FOCUS_LOST_DURING_PLAYBACK", {r["code"] for r in result["reasons"]})

    def test_malformed_evidence_schema_never_raises_or_passes(self):
        data = list(fixture())
        data[2] = [None]
        self.assertEqual(evaluate(data)["status"], "INCOMPLETE")
        malformed_capsule = acceptance.evaluate_documents(
            capsule=None, manifest=data[1], reference_rows=data[2], replay_rows=data[3],
            native_result=data[4], bridge_terminal=data[5], stdout_rows=data[6])
        self.assertEqual(malformed_capsule["status"], "INCOMPLETE")

    def test_malformed_capsule_actions_and_nonfinite_json_are_rejected(self):
        data = fixture()
        data[0]["events"] = [None]
        result = evaluate(data)
        self.assertNotEqual(result["status"], "PASS")
        self.assertIn("CAPSULE_EVENT_STREAM_INVALID", {r["code"] for r in result["reasons"]})
        with self.assertRaises(ValueError):
            acceptance._parse_jsonl_bytes(b'{"tick":NaN}\n')
        with tempfile.TemporaryDirectory() as temp:
            path = pathlib.Path(temp) / "nonfinite.json"
            path.write_text('{"x":Infinity}', encoding="utf-8")
            with self.assertRaises(ValueError):
                acceptance._read_json(path)

    def test_coverage_bounds_reject_unbounded_and_invalid_ticks(self):
        data = fixture()
        data[1]["mandatory_samples"] = [{"tick": -1, "phase": "bad"}]
        with self.assertRaises(ValueError):
            acceptance._coverage_points(data[1])
        data[1]["mandatory_samples"] = []
        data[1]["mandatory_ranges"] = [{"start_tick": 0, "end_tick": 2 ** 64, "phase": "bad"}]
        with self.assertRaises(ValueError):
            acceptance._coverage_points(data[1])

    def test_result_writer_never_overwrites_existing_evidence(self):
        with tempfile.TemporaryDirectory() as temp:
            path = pathlib.Path(temp) / "result.json"
            path.write_text("preserve-me", encoding="utf-8")
            with self.assertRaises(FileExistsError):
                acceptance._write_result_exclusive(path, {"status": "PASS"})
            self.assertEqual(path.read_text(encoding="utf-8"), "preserve-me")

    def test_truncated_evidence_and_premature_exit_reject(self):
        data = fixture(); data[5]["process_alive"] = True
        self.assertNotEqual(evaluate(data)["status"], "PASS")
        with self.assertRaises(ValueError):
            acceptance._parse_jsonl_bytes(b'{"record_type":"state"}')

    def test_source_frame_is_not_confused_with_simulation_tick(self):
        data = fixture()
        data[3][7]["tick"] = data[0]["events"][0]["frame"]
        result = evaluate(data)
        self.assertNotEqual(result["status"], "PASS")
        data = list(fixture())
        data[3][7]["expected_source_frame"] = 1396
        self.assertEqual(evaluate(data)["status"], "FAIL")

    def test_protected_ctest_requires_an_explicit_session_manifest(self):
        result = acceptance.evaluate_protected_session(ROOT, None)
        self.assertEqual(result["status"], "BLOCKED")
        self.assertIn("SESSION_EVIDENCE_MANIFEST_MISSING",
                      {reason["code"] for reason in result["reasons"]})

    def test_protected_ctest_uses_only_paths_from_selected_session_manifest(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary) / "repo"
            root.mkdir()
            capsule_dir = root / "capsules" / "source-capsule"
            session_dir = root / "automatia-tests" / "results" / "mcp-game" / "replay-session"
            capsule_dir.mkdir(parents=True)
            (capsule_dir / "mcp_actions.json").write_text("{}", encoding="utf-8")
            (session_dir / "evidence").mkdir(parents=True)
            (session_dir / "reference").mkdir()
            role_paths = {
                "coverage_manifest": "reference/manifest.json",
                "candidate_timeline": "evidence/timeline.jsonl",
                "native_result": "evidence/native-result.json",
                "bridge_terminal": "evidence/bridge-terminal.json",
                "native_stdout": "evidence/stdout.log",
            }
            for relative in role_paths.values():
                path = session_dir / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text("{}", encoding="utf-8")
            (session_dir / role_paths["native_result"]).write_text(
                json.dumps({"status": "PASS"}), encoding="utf-8")
            (session_dir / role_paths["bridge_terminal"]).write_text(
                json.dumps({"session_status": "STOPPED"}), encoding="utf-8")
            manifest_path = session_dir / "phase3e_session_manifest.json"
            manifest_path.write_text(json.dumps({
                "capsule": {"source_path": "capsules/source-capsule"},
                "reference": {"coverage_manifest": {
                    "path": "automatia-tests/results/mcp-game/replay-session/"
                            + role_paths["coverage_manifest"]}},
                "evidence": {
                    name: {"path": "automatia-tests/results/mcp-game/replay-session/" + relative}
                    for name, relative in role_paths.items() if name != "coverage_manifest"
                },
            }), encoding="utf-8")
            expected = {name: (session_dir / relative).resolve()
                        for name, relative in role_paths.items()}
            with mock.patch.object(acceptance, "evaluate_paths",
                                   return_value={"status": "PASS", "reasons": []}) as evaluator:
                result = acceptance.evaluate_protected_session(root, manifest_path)

            self.assertEqual(result["status"], "PASS")
            self.assertEqual(result["protected_session_manifest"], manifest_path.relative_to(root).as_posix())
            self.assertEqual(evaluator.call_args.args[0], root.resolve())
            self.assertEqual(evaluator.call_args.args[1], capsule_dir / "mcp_actions.json")
            self.assertEqual(evaluator.call_args.args[2], expected["coverage_manifest"])
            self.assertEqual(evaluator.call_args.args[3], expected["candidate_timeline"])
            self.assertEqual(evaluator.call_args.args[4], expected["native_result"])
            self.assertEqual(evaluator.call_args.args[5], expected["bridge_terminal"])
            self.assertEqual(evaluator.call_args.args[6], expected["native_stdout"])
            self.assertEqual(evaluator.call_args.args[7], manifest_path.resolve())

    def test_protected_ctest_rejects_outside_manifest_and_preserves_timeout(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary) / "repo"
            root.mkdir()
            outside_manifest = pathlib.Path(temporary) / "phase3e_session_manifest.json"
            outside_manifest.write_text("{}", encoding="utf-8")
            rejected = acceptance.evaluate_protected_session(root, outside_manifest)
            self.assertEqual(rejected["status"], "BLOCKED")

            session_dir = root / "automatia-tests" / "results" / "mcp-game" / "timeout-session"
            capsule_dir = root / "capsules" / "timeout-capsule"
            capsule_dir.mkdir(parents=True)
            (capsule_dir / "mcp_actions.json").write_text("{}", encoding="utf-8")
            (session_dir / "evidence").mkdir(parents=True)
            (session_dir / "reference").mkdir()
            descriptors = {
                "coverage_manifest": "reference/manifest.json",
                "candidate_timeline": "evidence/timeline.jsonl",
                "native_result": "evidence/native-result.json",
                "bridge_terminal": "evidence/bridge-terminal.json",
                "native_stdout": "evidence/stdout.log",
            }
            for relative in descriptors.values():
                target = session_dir / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text("{}", encoding="utf-8")
            (session_dir / descriptors["native_result"]).write_text(
                json.dumps({"status": "TIMEOUT"}), encoding="utf-8")
            (session_dir / descriptors["bridge_terminal"]).write_text(
                json.dumps({"session_status": "TIMEOUT"}), encoding="utf-8")
            manifest_path = session_dir / "phase3e_session_manifest.json"
            manifest_path.write_text(json.dumps({
                "capsule": {"source_path": "capsules/timeout-capsule"},
                "reference": {"coverage_manifest": {
                    "path": "automatia-tests/results/mcp-game/timeout-session/reference/manifest.json"}},
                "evidence": {
                    name: {"path": "automatia-tests/results/mcp-game/timeout-session/" + relative}
                    for name, relative in descriptors.items() if name != "coverage_manifest"
                },
            }), encoding="utf-8")
            with mock.patch.object(acceptance, "evaluate_paths",
                                   return_value={"status": "FAIL", "reasons": []}):
                timed_out = acceptance.evaluate_protected_session(root, manifest_path)
            self.assertEqual(timed_out["status"], "TIMEOUT")
            self.assertEqual(timed_out["acceptance_evaluator_status"], "FAIL")


if __name__ == "__main__":
    unittest.main(verbosity=2)
