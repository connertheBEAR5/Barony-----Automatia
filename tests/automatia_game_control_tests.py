#!/usr/bin/env python3
"""Mocked Phase 3A gameplay bridge tests. These never start Barony or inject desktop input."""
from __future__ import annotations

import importlib.util
import base64
import hashlib
import io
import json
import shutil
import tempfile
import struct
import uuid
import zlib
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("automatia_mcp_game_tests", ROOT / "tools/automatia_mcp.py")
mcp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mcp)


class InspectableBytesIO(io.BytesIO):
    """Retain test-observable bytes after process cleanup closes the pipe."""
    def close(self):
        self.closed_value = super().getvalue()
        super().close()

    def getvalue(self):
        if hasattr(self, "closed_value"):
            return self.closed_value
        return super().getvalue()


class FakeProcess:
    pid = 23145
    returncode = None

    def __init__(self, **kwargs):
        self.stdin = InspectableBytesIO()
        self.stdout = io.BytesIO(FakeTree.output)

    def poll(self):
        return self.returncode


class FakeTree:
    last_command = None
    last_kwargs = None
    last = None
    output = (b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"INITIALIZING"}\n'
              b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"UI_READY"}\n')
    initial_exit = None

    def __init__(self):
        self.process = None
        self.terminated = False
        self.terminate_calls = 0
        type(self).last = self

    def spawn(self, command, **kwargs):
        type(self).last_command = list(command)
        type(self).last_kwargs = dict(kwargs)
        self.process = FakeProcess(**kwargs)
        if self.initial_exit is not None:
            self.process.returncode = self.initial_exit
        return self.process

    def terminate(self, process):
        self.terminate_calls += 1
        self.terminated = True
        process.returncode = 0

    def close(self):
        pass


class GameControlTests(unittest.TestCase):
    @staticmethod
    def focused_sample(**overrides):
        sample = {
            "accepted": True,
            "ui_ready": True,
            "game_window_id": 2,
            "game_window_focused": True,
            "sdl_keyboard_focus_matches_game_window": True,
            "sdl_window_input_focus": True,
            "native_foreground_check_required": True,
            "native_foreground_check_available": True,
            "native_foreground_matches_game_window": True,
            "focus_state_fresh": True,
            "focus_sample_age_ms": 0,
            "focus_sample_monotonic_ms": 1000,
            "focus_sample_frame": 10,
            "focus_history": [{"sdl_window_id": 2, "overall_focus": True,
                               "reason": "frame_sample"}],
            "mouse": {"enabled": True, "held_buttons": [],
                      "coordinate_space": "SDL_WINDOW_LOGICAL", "x": 0, "y": 0},
            "window_logical_size": [1280, 720],
            "window_drawable_size": [2560, 1440],
        }
        sample.update(overrides)
        return sample

    @staticmethod
    def make_test_png():
        def chunk(kind, payload):
            data = kind + payload
            return struct.pack(">I", len(payload)) + data + struct.pack(">I", zlib.crc32(data) & 0xffffffff)
        width = height = 256
        pixels = b"".join(
            b"\0" + bytes(channel for x in range(width)
                            for channel in (x & 255, y & 255, (x + y) & 255))
            for y in range(height)
        )
        return (b"\x89PNG\r\n\x1a\n"
                + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(pixels, level=0))
                + chunk(b"IEND", b""))

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="automatia-game-control-")
        self.addCleanup(self.tmp.cleanup)
        self.repo = Path(self.tmp.name) / "repo"
        (self.repo / "tools").mkdir(parents=True)
        (self.repo / "tools/automatia_test.py").touch()
        self.build = self.repo / "build-codex-master" / "Release"
        self.build.mkdir(parents=True)
        (self.build / "barony.exe").touch()
        self.data_dir = self.repo / "licensed-data"
        (self.data_dir / "lang").mkdir(parents=True)
        (self.data_dir / "lang/en.txt").write_text("test language asset", encoding="utf-8")
        self.bridge = mcp.Bridge(self.repo, game_control_enabled=True,
                                 developer_authorized_game_control=True,
                                 data_dir=self.data_dir)
        FakeTree.last = FakeTree.last_command = FakeTree.last_kwargs = None
        FakeTree.output = (b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"INITIALIZING"}\n'
                           b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"UI_READY"}\n')
        FakeTree.initial_exit = None

    def wait_for_status(self, expected, timeout=1.0):
        deadline = mcp.time.monotonic() + timeout
        while mcp.time.monotonic() < deadline:
            if self.bridge.games.session and self.bridge.games.session["status"] == expected:
                return self.bridge.games.session
            mcp.time.sleep(0.005)
        self.fail(f"game session did not reach {expected}; got {self.bridge.games._snapshot()}")

    def tearDown(self):
        session = self.bridge.games.session
        if session and "cleanup_lock" in session:
            self.bridge.games.shutdown()

    def test_phase2_tools_remain_and_mouse_control_is_a_distinct_game_scoped_tool(self):
        names = {name for name, _, _ in mcp.TOOLS}
        self.assertTrue({"automatia_status", "automatia_list_tests", "automatia_list_capsules",
                         "automatia_inspect_capsule", "automatia_get_evidence", "automatia_list_artifacts",
                         "automatia_run_test", "automatia_test_result", "automatia_cancel_test"}.issubset(names))
        self.assertTrue({"automatia_start_game_session", "automatia_get_game_state", "automatia_capture_screen",
                         "automatia_send_keyboard_input", "automatia_release_input", "automatia_stop_game_session"}.issubset(names))
        self.assertIn("automatia_send_mouse_input", names)
        self.assertTrue({"automatia_create_bug_capsule_checkpoint", "automatia_capture_bug_capsule",
                         "automatia_find_session_capsule"}.issubset(names))
        self.assertEqual(len(names), 21)
        start_properties = mcp.TOOL_MAP["automatia_start_game_session"]["properties"]
        self.assertTrue({"timeout_seconds", "startup_timeout_seconds",
                         "active_session_timeout_seconds", "capsule_path", "capsule_mode"}.issubset(start_properties))
        self.assertEqual(start_properties["startup_timeout_seconds"]["default"], 180)
        self.assertEqual(start_properties["active_session_timeout_seconds"]["default"], 600)

    def test_both_game_control_authorization_gates_are_required(self):
        disabled = mcp.Bridge(self.repo)
        with self.assertRaises(mcp.ExecutionError) as denied:
            disabled.games.start({"confirmation": "START GAME SESSION"})
        self.assertEqual(denied.exception.status, "BLOCKED")
        partially_enabled = mcp.Bridge(self.repo, game_control_enabled=True)
        with self.assertRaises(mcp.ExecutionError):
            partially_enabled.games.start({"confirmation": "START GAME SESSION"})

    def test_game_session_start_uses_fixed_project_executable_and_isolated_cwd(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION", "timeout_seconds": 60})
            self.assertEqual(started["status"], "INITIALIZING")
            self.assertEqual(started["startup_stage"], "PROCESS_STARTED")
            self.wait_for_status("RUNNING")
            command = FakeTree.last_command
            self.assertEqual(Path(command[0]), self.build / "barony.exe")
            self.assertEqual(command[1:], ["-datadir=" + str(self.data_dir) + mcp.os.sep,
                                           "--automatia-debug-keyboard", "--automatia-debug-mouse",
                                           "--automatia-session-id", started["session_id"], "--automatia-results",
                                           str(self.repo / "automatia-tests/results/mcp-game" / started["session_id"] / "evidence"),
                                           "--automatia-screenshots"])
            self.assertEqual(Path(FakeTree.last_kwargs["cwd"]), self.repo / "automatia-tests/results/mcp-game" / started["session_id"])
            self.assertNotIn("shell", FakeTree.last_kwargs)
            self.assertEqual(started["mouse_control"], "OWNED_WINDOW_SDL_EVENTS")
            self.bridge.games.shutdown()
        self.assertTrue(FakeTree.last.terminated)

    def test_start_timeout_null_alias_is_omitted_and_active_timeout_is_applied(self):
        raw_arguments = {
            "confirmation": "START GAME SESSION",
            "startup_timeout_seconds": 180,
            "active_session_timeout_seconds": 600,
            "timeout_seconds": None,
        }
        arguments = mcp.validate_arguments("automatia_start_game_session", raw_arguments)
        self.assertNotIn("timeout_seconds", arguments)
        self.assertEqual(arguments["active_session_timeout_seconds"], 600)

        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start(arguments)
            self.assertEqual(started["startup_timeout_seconds"], 180)
            self.assertEqual(started["active_session_timeout_seconds"], 600)
            self.assertEqual(self.bridge.games.session["startup_timeout_seconds"], 180)
            self.assertEqual(self.bridge.games.session["active_session_timeout_seconds"], 600)
            self.bridge.games.shutdown()

    def test_start_legacy_timeout_alias_accepts_null_new_alias(self):
        arguments = mcp.validate_arguments("automatia_start_game_session", {
            "confirmation": "START GAME SESSION",
            "timeout_seconds": 600,
            "active_session_timeout_seconds": None,
        })
        self.assertEqual(arguments["timeout_seconds"], 600)
        self.assertNotIn("active_session_timeout_seconds", arguments)

    def test_nullable_timeout_alias_succeeds_through_json_rpc_without_real_process(self):
        server = mcp.Server(self.bridge)
        server.dispatch({"jsonrpc": "2.0", "id": "init", "method": "initialize",
                         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "timeout-regression", "version": "1"}}})
        server.dispatch({"jsonrpc": "2.0", "method": "notifications/initialized"})
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            response = server.dispatch({
                "jsonrpc": "2.0", "id": 1, "method": "tools/call",
                "params": {"name": "automatia_start_game_session", "arguments": {
                    "confirmation": "START GAME SESSION",
                    "startup_timeout_seconds": 180,
                    "active_session_timeout_seconds": 600,
                    "timeout_seconds": None,
                }},
            })["result"]
            self.assertFalse(response["isError"], response)
            started = response["structuredContent"]
            self.assertEqual(started["startup_timeout_seconds"], 180)
            self.assertEqual(started["active_session_timeout_seconds"], 600)
            self.bridge.games.shutdown()

    def test_start_rejects_two_non_null_timeout_aliases_before_process_creation(self):
        FakeTree.last = None
        with self.assertRaisesRegex(mcp.ToolError, "use either legacy timeout_seconds"):
            mcp.validate_arguments("automatia_start_game_session", {
                "confirmation": "START GAME SESSION",
                "active_session_timeout_seconds": 600,
                "timeout_seconds": 600,
            })
        self.assertIsNone(FakeTree.last)

    def test_start_rejects_null_for_non_nullable_startup_timeout(self):
        with self.assertRaisesRegex(mcp.ToolError, "invalid integer argument: startup_timeout_seconds"):
            mcp.validate_arguments("automatia_start_game_session", {
                "confirmation": "START GAME SESSION",
                "startup_timeout_seconds": None,
            })

    def start_fake_running_session(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION"})
        self.wait_for_status("RUNNING")
        return started

    def make_action_capsule(self, name="test-case", with_actions=True, vr=False, network=False):
        session_id = "11111111-1111-4111-8111-111111111111"
        root = self.repo / "automatia-tests/results"
        capsule = (root / "mcp-game" / session_id / "evidence" / "bug-capsules" / name)
        capsule.mkdir(parents=True)
        manifest = {
            "automatia_bug_capsule_version": 1, "replay_version": 1,
            "created_by_build": "test-build", "created_at": "2026-11-03T00:00:00Z",
            "map": "start.lmp", "map_instance": "test-world", "level": 0,
            "checkpoint_tick": 10, "failure_tick": 11,
        }
        (capsule / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
        checkpoint = {"format": "barony-automatia-checkpoint", "checkpoint_version": 1,
                     "session_id": "123", "character_file": "character.json",
                     "map": "start.lmp", "map_instance": "test-world",
                     "player": {"position": [0, 0, 0], "rotation": [0, 0, 0],
                                "velocity": [0, 0, 0], "playable_floor": 0,
                                "authored_map_layer": 0, "entity_uid": 1},
                     "rng": {key: {} for key in ("local", "net", "map", "map_server", "map_sequence")},
                     "timing": {"ticks": 10, "completion_time": 10, "current_level": 0,
                                "secret_level": False, "map_seed": 7}, "world": {
                         "format": "barony-automatia-world", "session_id": "123",
                         "sam_fingerprint": ""}}
        replay = {"format": "barony-automatia-logical-replay", "replay_version": 1,
                  "checkpoint_tick": 10, "failure_tick": 11,
                  "frames": [{"tick": 10, "actions": []}]}
        (capsule / "checkpoint.json").write_text(json.dumps(checkpoint), encoding="utf-8")
        character = {"magic_cookie": "BARONYJSONSAVE", "gamekey": 123,
                     "players": [{}], "players_connected": [1]}
        (capsule / "character.json").write_text(json.dumps(character), encoding="utf-8")
        (capsule / "replay.json").write_text(json.dumps(replay), encoding="utf-8")
        diagnostics = {"format": "barony-automatia-diagnostics",
                       "checkpoint_tick": 10, "failure_tick": 11}
        (capsule / "diagnostics.json").write_text(json.dumps(diagnostics), encoding="utf-8")
        if with_actions:
            action_stream = {
                "format": "barony-automatia-mcp-action-stream", "action_stream_version": 1,
                "source": "mcp", "checkpoint_tick": 10, "failure_tick": 11,
                "session_id": session_id, "build_identity": "test-build",
                "events": [{"sequence": 1, "tick": 10, "frame": 1, "type": "key_down",
                            "consumed": True, "key": "W"}],
            }
            (capsule / "mcp_actions.json").write_text(json.dumps(action_stream), encoding="utf-8")
        if vr:
            (capsule / "vr_replay.json").write_text("{}", encoding="utf-8")
        if network:
            (capsule / "network_replay.json").write_text("{}", encoding="utf-8")
        artifact_root = self.bridge.roots.index(root)
        artifact_id = (f"root{artifact_root}/mcp-game/" + session_id
                       + "/evidence/bug-capsules/" + name + "/manifest.json")
        return capsule, artifact_id

    def make_phase3e_identity_capsule(self, approved_executable_hash=None):
        capsule, artifact_id = self.make_action_capsule(name="phase3e_identity")
        self._upgrade_test_capsule_to_v2(capsule)
        actions_path = capsule / "mcp_actions.json"
        actions = json.loads(actions_path.read_text(encoding="utf-8"))
        actions["session_id"] = mcp.PHASE3E_REFERENCE_SESSION_ID
        actions_path.write_text(json.dumps(actions), encoding="utf-8")

        reference = self.repo / "automatia-tests" / "results" / "source-run" / "timeline.jsonl"
        reference.parent.mkdir(parents=True, exist_ok=True)
        reference.write_bytes(b'{"record_type":"state","tick":10,"sample_phase":"checkpoint_boundary"}\n')
        reference_hash = hashlib.sha256(reference.read_bytes()).hexdigest()
        fixture_hash = hashlib.sha256(mcp.GameSessions._recording_fixture_bytes()).hexdigest()
        capsule_hashes = {
            name: hashlib.sha256((capsule / name).read_bytes()).hexdigest()
            for name in ("manifest.json", "checkpoint.json", "character.json", "replay.json",
                         "diagnostics.json", "mcp_actions.json")
        }
        executable_hash = hashlib.sha256((self.build / "barony.exe").read_bytes()).hexdigest()
        approved_hash = (approved_executable_hash or mcp.PHASE3E_APPROVED_EXECUTABLE_SHA256)
        source_observation_path = (self.repo / "automatia-tests" / "results" / "mcp-game"
                                   / mcp.PHASE3E_REFERENCE_SESSION_ID
                                   / "supervised_recording_observation.json")
        source_observation_path.parent.mkdir(parents=True, exist_ok=True)
        source_observation_path.write_text(json.dumps({
            "format": "automatia-supervised-recording-observation",
            "session_id": mcp.PHASE3E_REFERENCE_SESSION_ID,
            "executable_sha256": approved_hash,
        }), encoding="utf-8")
        coverage = {
            "format": "barony-phase3e-reference-coverage", "version": 2,
            "capsule_session_id": mcp.PHASE3E_REFERENCE_SESSION_ID,
            "capsule_created_by_build": json.loads((capsule / "manifest.json").read_text(encoding="utf-8")).get("created_by_build"),
            "approved_executable_sha256": approved_hash,
            "reference_executable_sha256": approved_hash,
            "source_executable_observation": source_observation_path.relative_to(self.repo).as_posix(),
            "source_executable_observation_sha256": hashlib.sha256(
                source_observation_path.read_bytes()).hexdigest(),
            "reference_timeline": "automatia-tests/results/source-run/timeline.jsonl",
            "reference_timeline_sha256": reference_hash,
            "capsule_component_sha256": capsule_hashes,
            "recording_room_fixture_sha256": fixture_hash,
        }
        coverage_path = self.repo / mcp.PHASE3E_COVERAGE_MANIFEST
        coverage_path.parent.mkdir(parents=True, exist_ok=True)
        coverage_path.write_text(json.dumps(coverage, sort_keys=True), encoding="utf-8")
        return capsule, artifact_id, executable_hash, reference_hash, coverage_path

    def make_new_reference_capsule(self, executable_hash=None, provenance=True, full_state=False):
        capsule, capsule_id = self.make_action_capsule(name="new_reference")
        if full_state:
            self._upgrade_test_capsule_to_v2(capsule)
        actions = json.loads((capsule / "mcp_actions.json").read_text(encoding="utf-8"))
        session_id = actions["session_id"]
        result_root = self.repo / "automatia-tests" / "results"
        reference = (result_root / "mcp-game" / session_id / "evidence" / "run-new" / "timeline.jsonl")
        reference.parent.mkdir(parents=True, exist_ok=True)
        reference.write_text(json.dumps(self._phase3e_state(10, "post_simulation", 5)) + "\n",
                             encoding="utf-8")
        state_dir = reference.parent / "state"
        state_dir.mkdir()
        projection = {
            "schema_version": 2, "hash_version": 2, "tick": 10, "phase": "post_simulation",
            "complete": True, "truncated": {}, "hashes_remain_authoritative": True,
            "counts": {
                key: {"included": 0, "omitted": 0, "total": 0}
                for key in ("entities", "inventory_entries", "playable_z_entities",
                            "playable_z_features", "rng_streams")
            },
            "entities": [], "inventory": [],
            "playable_z": {"entities": [], "map_features": [],
                           "player_authored_map_layer": 0, "player_floor": 0},
            "rng": [],
        }
        sidecar = {"format": "barony-automatia-state-snapshot", "entity_count": 0,
                   "hash_version": 2, "tick": 10, "sample_phase": "post_simulation",
                   "gameplay_timers": [["simulation_tick", 10]],
                   "canonical_diagnostics": projection}
        (state_dir / "tick_000000000010.json").write_text(json.dumps(sidecar), encoding="utf-8")
        component_hashes = {name: hashlib.sha256((capsule / name).read_bytes()).hexdigest()
                            for name in ("manifest.json", "checkpoint.json", "character.json",
                                         "replay.json", "diagnostics.json", "mcp_actions.json")}
        exe_hash = executable_hash or hashlib.sha256((self.build / "barony.exe").read_bytes()).hexdigest()
        source_observation_path = (result_root / "mcp-game" / session_id
                                   / "supervised_recording_observation.json")
        source_observation_path.parent.mkdir(parents=True, exist_ok=True)
        source_observation_path.write_text(json.dumps({
            "format": "automatia-supervised-recording-observation",
            "session_id": session_id,
            "executable_sha256": exe_hash,
        }), encoding="utf-8")
        fixture_hash = hashlib.sha256(mcp.GameSessions._recording_fixture_bytes()).hexdigest()
        coverage = {
            "format": "barony-phase3e-reference-coverage", "version": 2,
            "capsule_session_id": session_id, "capsule_created_by_build": "test-build",
            "reference_run_id": "run-new",
            "reference_timeline": reference.relative_to(self.repo).as_posix(),
            "reference_timeline_sha256": hashlib.sha256(reference.read_bytes()).hexdigest(),
            "reference_metadata_build": "test-build",
            "approved_executable_sha256": exe_hash,
            "reference_executable_sha256": exe_hash,
            "source_executable_observation": source_observation_path.relative_to(self.repo).as_posix(),
            "source_executable_observation_sha256": hashlib.sha256(
                source_observation_path.read_bytes()).hexdigest(),
            "recording_room_fixture_sha256": fixture_hash,
            "capsule_component_sha256": component_hashes,
            "action_stream_sha256": component_hashes["mcp_actions.json"],
            "hash_version": 2,
            "comparison": "root_and_categories_exact",
            "source_checkpoint": {"tick": 10, "phase": "checkpoint_boundary"},
            "mandatory_samples": [{"tick": 10, "phase": "post_simulation"}],
            "mandatory_ranges": [],
            "first_comparable_source_point": {"tick": 10, "phase": "post_simulation"},
            "event_contract": {"dispatch_tick": "exact_recorded_simulation_tick",
                                "source_frame_is_not_simulation_tick": True,
                                "consumption_order": "same_event_after_dispatch_before_next_required_event",
                                "consumption_tick_delta_min": 0, "consumption_tick_delta_max": 0},
            "source_capture_provenance": ({
                "session_id": session_id, "session_mode": "single_player",
                "network_session_enabled": False, "independent_source_recording": True,
                "derived_from_candidate_replay": False, "required_post_simulation_points": 1,
                "fixture_identity": mcp.RECORDING_FIXTURE_MAP,
                "canonical_projection_schema_version": 2,
                "canonical_projection_groups": ["ENTITIES", "INVENTORY", "PLAYABLE_Z", "RNG"],
                "canonical_projections_complete": True, "canonical_projections_truncated": False,
                "canonical_hash_contract_changed": False,
            } if provenance else {}),
        }
        coverage_path = result_root / "mcp-game" / session_id / "reference" / "manifest.json"
        coverage_path.parent.mkdir(parents=True, exist_ok=True)
        coverage_path.write_text(json.dumps(coverage, sort_keys=True), encoding="utf-8")
        root_index = self.bridge.roots.index(result_root)
        reference_id = f"root{root_index}/mcp-game/{session_id}/reference/manifest.json"
        return capsule_id, reference_id, hashlib.sha256(coverage_path.read_bytes()).hexdigest(), exe_hash

    def test_new_reference_matching_identity_is_blocked_until_full_state_restore_exists(self):
        capsule_id, reference_id, reference_hash, exe_hash = self.make_new_reference_capsule()
        capsule_path, _ = self.bridge.path(capsule_id)
        coverage_path, _ = self.bridge.games._validate_phase3e_reference_identity(
            exe_hash, capsule_path.parent, reference_id, reference_hash)
        self.assertEqual(coverage_path.name, "manifest.json")
        self.assertEqual(hashlib.sha256((self.build / "barony.exe").read_bytes()).hexdigest(), exe_hash)
        FakeTree.last = FakeTree.last_command = None
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError) as blocked:
                self.bridge.games.start({
                    "confirmation": "START CAPSULE REPLAY", "capsule_path": capsule_id,
                    "reference_manifest_path": reference_id,
                    "reference_manifest_sha256": reference_hash,
                })
        self.assertEqual(blocked.exception.status, "BLOCKED")
        self.assertIn("diagnostic-restore-only", str(blocked.exception))
        self.assertIsNone(FakeTree.last)
        self.assertIsNone(FakeTree.last_command)

    def test_full_state_v2_is_blocked_until_native_restore_support_is_implemented(self):
        capsule_directory, capsule_id = self.make_action_capsule(name="full_state_gate")
        checkpoint_path = capsule_directory / "checkpoint.json"
        checkpoint = json.loads(checkpoint_path.read_text(encoding="utf-8"))
        checkpoint["checkpoint_version"] = 2
        checkpoint["runtime_state"] = {
            "format": "barony-automatia-full-runtime-state", "schema_version": 22,
            "complete": True, "capture_scope": "canonical_hash_contract_v5",
            "runtime_restore_supported": True,
            "identity_strategy": "exact_runtime_uid_preservation",
            "map_instance": checkpoint["map_instance"], "map": checkpoint["map"],
            "level": checkpoint["timing"]["current_level"],
            "tick": checkpoint["timing"]["ticks"], "hash_version": 5,
            "player": {"entity_uid": checkpoint["player"]["entity_uid"]},
            "entities": [{"uid": 1}], "inventories": [],
            "allocators": {"entity_uids_next": 2, "item_uids_next": 1},
            "rng_streams": [{"name": name} for name in
                             ("local", "net", "map", "map_server", "map_sequence")],
            "canonical_hashes": {
                name: "0x0000000000000000" for name in
                ("PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
                 "RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME")
            },
        }
        checkpoint_path.write_text(json.dumps(checkpoint), encoding="utf-8")
        capsule_summary = self.bridge.capsule(capsule_id)
        self.assertTrue(capsule_summary["static_restore_preflight"])
        self.assertTrue(capsule_summary["complete_replay_capsule"])
        self.assertFalse(capsule_summary["native_deterministic_restore_supported"])
        self.assertFalse(capsule_summary["deterministic_replay_ready"])
        with self.assertRaises(mcp.ToolError) as blocked:
            self.bridge.games._validate_deterministic_restore_contract(capsule_directory)
        self.assertIn("native runtime does not implement", str(blocked.exception))

        checkpoint["runtime_state"]["capture_scope"] = "canonical_hash_contract_v2"
        checkpoint["runtime_state"]["hash_version"] = 2
        checkpoint_path.write_text(json.dumps(checkpoint), encoding="utf-8")
        with self.assertRaises(mcp.ToolError) as stale_hash_contract:
            self.bridge.games._validate_deterministic_restore_contract(capsule_directory)
        self.assertIn("full-state checkpoint is missing required identity",
                      str(stale_hash_contract.exception))

    def test_full_state_v2_malformed_envelope_fails_static_preflight(self):
        capsule_directory, capsule_id = self.make_action_capsule(name="malformed_full_state_gate")
        checkpoint_path = capsule_directory / "checkpoint.json"
        checkpoint = json.loads(checkpoint_path.read_text(encoding="utf-8"))
        checkpoint["checkpoint_version"] = 2
        checkpoint["runtime_state"] = {
            "format": "barony-automatia-full-runtime-state", "schema_version": 2,
            "complete": True, "identity_strategy": "exact_runtime_uid_preservation",
            "map_instance": "wrong-map", "entities": [], "inventories": [],
            "allocators": {}, "rng_streams": {},
        }
        checkpoint_path.write_text(json.dumps(checkpoint), encoding="utf-8")
        summary = self.bridge.capsule(capsule_id)
        self.assertFalse(summary["static_restore_preflight"])
        with self.assertRaisesRegex(mcp.ToolError, "static native restore preflight"):
            self.bridge.capsule_for_replay(capsule_id)

    def test_new_reference_capture_only_v2_cannot_claim_capability_from_bridge_flag(self):
        capsule_id, reference_id, _, _ = self.make_new_reference_capsule(full_state=True)
        capsule_path, _ = self.bridge.path(capsule_id)
        capsule_directory = capsule_path.parent
        checkpoint_path = capsule_directory / "checkpoint.json"
        checkpoint = json.loads(checkpoint_path.read_text(encoding="utf-8"))
        checkpoint["runtime_state"]["runtime_restore_supported"] = False
        checkpoint_path.write_text(json.dumps(checkpoint), encoding="utf-8")

        reference_path, _ = self.bridge.path(reference_id)
        reference = json.loads(reference_path.read_text(encoding="utf-8"))
        reference["capsule_component_sha256"]["checkpoint.json"] = hashlib.sha256(
            checkpoint_path.read_bytes()).hexdigest()
        reference_path.write_text(json.dumps(reference, sort_keys=True), encoding="utf-8")
        reference_hash = hashlib.sha256(reference_path.read_bytes()).hexdigest()

        FakeTree.last = FakeTree.last_command = None
        with mock.patch.object(mcp, "NATIVE_FULL_STATE_RESTORE_SCHEMA_VERSION", 22):
            with mock.patch.object(mcp, "ProcessTree", FakeTree):
                with self.assertRaises(mcp.ExecutionError) as rejected:
                    self.bridge.games.start({
                        "confirmation": "START CAPSULE REPLAY", "capsule_path": capsule_id,
                        "reference_manifest_path": reference_id,
                        "reference_manifest_sha256": reference_hash,
                    })
        self.assertEqual(rejected.exception.status, "BLOCKED")
        self.assertIn("does not establish native full-state restore capability",
                      str(rejected.exception))
        self.assertIsNone(FakeTree.last)
        self.assertIsNone(FakeTree.last_command)

    def test_new_reference_matching_v2_is_blocked_before_process_creation_without_native_support(self):
        capsule_id, reference_id, reference_hash, _ = self.make_new_reference_capsule(full_state=True)
        FakeTree.last = FakeTree.last_command = None
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError) as rejected:
                self.bridge.games.start({
                    "confirmation": "START CAPSULE REPLAY", "capsule_path": capsule_id,
                    "reference_manifest_path": reference_id,
                    "reference_manifest_sha256": reference_hash,
                })
        self.assertEqual(rejected.exception.status, "BLOCKED")
        self.assertIn("native runtime does not implement", str(rejected.exception))
        self.assertIsNone(FakeTree.last)
        self.assertIsNone(FakeTree.last_command)

    def test_new_reference_mismatched_executable_blocks_before_process_creation(self):
        capsule_id, reference_id, reference_hash, _ = self.make_new_reference_capsule(
            executable_hash="0" * 64)
        FakeTree.last = FakeTree.last_command = None
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError) as rejected:
                self.bridge.games.start({
                    "confirmation": "START CAPSULE REPLAY", "capsule_path": capsule_id,
                    "reference_manifest_path": reference_id,
                    "reference_manifest_sha256": reference_hash,
                })
        self.assertEqual(rejected.exception.status, "BLOCKED")
        self.assertIsNone(FakeTree.last)
        self.assertIsNone(FakeTree.last_command)

    def test_new_reference_missing_manifest_or_hash_blocks_before_process_creation(self):
        capsule_id, reference_id, reference_hash, _ = self.make_new_reference_capsule()
        FakeTree.last = FakeTree.last_command = None
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError):
                self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                         "capsule_path": capsule_id})
            with self.assertRaises(mcp.ExecutionError):
                self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                         "capsule_path": capsule_id,
                                         "reference_manifest_path": reference_id,
                                         "reference_manifest_sha256": "0" * 64})
        self.assertIsNone(FakeTree.last)

    def test_new_reference_incomplete_source_provenance_blocks_before_spawn(self):
        capsule_id, reference_id, _, _ = self.make_new_reference_capsule(provenance=False)
        coverage_path = self.repo / "automatia-tests" / "results" / "mcp-game" / "11111111-1111-4111-8111-111111111111" / "reference" / "manifest.json"
        coverage = json.loads(coverage_path.read_text(encoding="utf-8"))
        coverage["source_capture_provenance"]["canonical_projections_complete"] = False
        coverage_path.write_text(json.dumps(coverage), encoding="utf-8")
        reference_hash = hashlib.sha256(coverage_path.read_bytes()).hexdigest()
        FakeTree.last = None
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError):
                self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                         "capsule_path": capsule_id,
                                         "reference_manifest_path": reference_id,
                                         "reference_manifest_sha256": reference_hash})
        self.assertIsNone(FakeTree.last)

    def test_new_reference_incomplete_or_misaligned_projection_blocks_before_spawn(self):
        capsule_id, reference_id, _, _ = self.make_new_reference_capsule()
        session_id = "11111111-1111-4111-8111-111111111111"
        sidecar_path = (self.repo / "automatia-tests" / "results" / "mcp-game" / session_id
                        / "evidence" / "run-new" / "state" / "tick_000000000010.json")
        original = json.loads(sidecar_path.read_text(encoding="utf-8"))
        for mutate in (
                lambda snapshot: snapshot["canonical_diagnostics"].update(schema_version=2),
                lambda snapshot: snapshot["canonical_diagnostics"].update(truncated={"entities": True}),
                lambda snapshot: snapshot["canonical_diagnostics"].pop("rng"),
                lambda snapshot: snapshot.update(sample_phase="checkpoint_boundary"),
                lambda snapshot: snapshot["canonical_diagnostics"]["counts"]["entities"].update(
                    included=1, total=1)):
            with self.subTest(mutate=mutate):
                candidate = json.loads(json.dumps(original))
                mutate(candidate)
                sidecar_path.write_text(json.dumps(candidate), encoding="utf-8")
                FakeTree.last = FakeTree.last_command = None
                with mock.patch.object(mcp, "ProcessTree", FakeTree):
                    with self.assertRaises(mcp.ExecutionError):
                        self.bridge.games.start({
                            "confirmation": "START CAPSULE REPLAY", "capsule_path": capsule_id,
                            "reference_manifest_path": reference_id,
                            "reference_manifest_sha256": hashlib.sha256(
                                (self.repo / "automatia-tests" / "results" / "mcp-game" / session_id
                                 / "reference" / "manifest.json").read_bytes()).hexdigest(),
                        })
                self.assertIsNone(FakeTree.last)
                self.assertIsNone(FakeTree.last_command)
        sidecar_path.write_text(json.dumps(original), encoding="utf-8")

    def test_new_reference_invalid_event_timing_contract_blocks_before_spawn(self):
        capsule_id, reference_id, _, _ = self.make_new_reference_capsule()
        session_id = "11111111-1111-4111-8111-111111111111"
        manifest_path = (self.repo / "automatia-tests" / "results" / "mcp-game" / session_id
                         / "reference" / "manifest.json")
        original = json.loads(manifest_path.read_text(encoding="utf-8"))
        for field, value in (("consumption_order", "reschedule_late_events"),
                             ("consumption_tick_delta_min", 1),
                             ("consumption_tick_delta_max", True)):
            with self.subTest(field=field):
                candidate = json.loads(json.dumps(original))
                candidate["event_contract"][field] = value
                manifest_path.write_text(json.dumps(candidate), encoding="utf-8")
                reference_hash = hashlib.sha256(manifest_path.read_bytes()).hexdigest()
                FakeTree.last = FakeTree.last_command = None
                with mock.patch.object(mcp, "ProcessTree", FakeTree):
                    with self.assertRaises(mcp.ExecutionError):
                        self.bridge.games.start({
                            "confirmation": "START CAPSULE REPLAY", "capsule_path": capsule_id,
                            "reference_manifest_path": reference_id,
                            "reference_manifest_sha256": reference_hash,
                        })
                self.assertIsNone(FakeTree.last)
                self.assertIsNone(FakeTree.last_command)
        manifest_path.write_text(json.dumps(original), encoding="utf-8")

    def test_phase3e_identity_mismatch_blocks_production_spawn(self):
        _, artifact_id, _, reference_hash, coverage_path = self.make_phase3e_identity_capsule()
        coverage_hash = hashlib.sha256(coverage_path.read_bytes()).hexdigest()
        FakeTree.last = None
        with mock.patch.object(mcp, "PHASE3E_COVERAGE_MANIFEST_SHA256", coverage_hash), \
                mock.patch.object(mcp, "PHASE3E_REFERENCE_TIMELINE_SHA256", reference_hash), \
                mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError) as rejected:
                self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                         "capsule_path": artifact_id})
        self.assertEqual(rejected.exception.status, "BLOCKED")
        self.assertIn("does not match the approved reference build", str(rejected.exception))
        self.assertIsNone(FakeTree.last_command)
        self.assertIsNone(self.bridge.games.session)

    def test_phase3e_matching_identity_passes_prelaunch_gate_before_production_spawn(self):
        _, artifact_id, executable_hash, reference_hash, coverage_path = self.make_phase3e_identity_capsule(
            approved_executable_hash=hashlib.sha256((self.build / "barony.exe").read_bytes()).hexdigest())
        coverage_hash = hashlib.sha256(coverage_path.read_bytes()).hexdigest()
        with mock.patch.object(mcp, "PHASE3E_COVERAGE_MANIFEST_SHA256", coverage_hash), \
                mock.patch.object(mcp, "PHASE3E_REFERENCE_TIMELINE_SHA256", reference_hash), \
                mock.patch.object(mcp, "PHASE3E_APPROVED_EXECUTABLE_SHA256", executable_hash), \
                mock.patch.object(mcp, "NATIVE_FULL_STATE_RESTORE_SCHEMA_VERSION", 22), \
                mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                               "capsule_path": artifact_id})
            self.wait_for_status("RUNNING")
            self.assertEqual(started["capsule_mode"], "replay")
            self.assertIsNotNone(FakeTree.last)
            self.bridge.games.stop({"session_id": started["session_id"]})

    def test_phase3e_missing_reference_identity_blocks_production_spawn(self):
        _, artifact_id, _, _, coverage_path = self.make_phase3e_identity_capsule()
        coverage_path.unlink()
        FakeTree.last = None
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError) as rejected:
                self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                         "capsule_path": artifact_id})
        self.assertEqual(rejected.exception.status, "BLOCKED")
        self.assertIsNone(FakeTree.last)

    def test_phase3e_missing_approved_executable_provenance_blocks_before_spawn(self):
        _, artifact_id, _, reference_hash, coverage_path = self.make_phase3e_identity_capsule()
        coverage = json.loads(coverage_path.read_text(encoding="utf-8"))
        coverage.pop("approved_executable_sha256")
        coverage_path.write_text(json.dumps(coverage), encoding="utf-8")
        coverage_hash = hashlib.sha256(coverage_path.read_bytes()).hexdigest()
        FakeTree.last = None
        with mock.patch.object(mcp, "PHASE3E_COVERAGE_MANIFEST_SHA256", coverage_hash), \
                mock.patch.object(mcp, "PHASE3E_REFERENCE_TIMELINE_SHA256", reference_hash), \
                mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError) as rejected:
                self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                         "capsule_path": artifact_id})
        self.assertEqual(rejected.exception.status, "BLOCKED")
        self.assertIn("missing or conflicting", str(rejected.exception))
        self.assertIsNone(FakeTree.last)
        self.assertIsNone(self.bridge.games.session)

    def test_phase3e_conflicting_approved_executable_provenance_blocks_before_spawn(self):
        _, artifact_id, executable_hash, reference_hash, coverage_path = \
            self.make_phase3e_identity_capsule()
        coverage = json.loads(coverage_path.read_text(encoding="utf-8"))
        coverage["approved_executable_sha256"] = executable_hash
        coverage_path.write_text(json.dumps(coverage), encoding="utf-8")
        coverage_hash = hashlib.sha256(coverage_path.read_bytes()).hexdigest()
        FakeTree.last = None
        with mock.patch.object(mcp, "PHASE3E_COVERAGE_MANIFEST_SHA256", coverage_hash), \
                mock.patch.object(mcp, "PHASE3E_REFERENCE_TIMELINE_SHA256", reference_hash), \
                mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError) as rejected:
                self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                         "capsule_path": artifact_id})
        self.assertEqual(rejected.exception.status, "BLOCKED")
        self.assertIn("missing or conflicting", str(rejected.exception))
        self.assertIsNone(FakeTree.last)
        self.assertIsNone(self.bridge.games.session)

    def test_phase3e_source_executable_mismatch_blocks_before_spawn(self):
        _, artifact_id, _, reference_hash, coverage_path = self.make_phase3e_identity_capsule()
        coverage = json.loads(coverage_path.read_text(encoding="utf-8"))
        coverage["reference_executable_sha256"] = "0" * 64
        coverage_path.write_text(json.dumps(coverage), encoding="utf-8")
        coverage_hash = hashlib.sha256(coverage_path.read_bytes()).hexdigest()
        FakeTree.last = None
        with mock.patch.object(mcp, "PHASE3E_COVERAGE_MANIFEST_SHA256", coverage_hash), \
                mock.patch.object(mcp, "PHASE3E_REFERENCE_TIMELINE_SHA256", reference_hash), \
                mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError) as rejected:
                self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                         "capsule_path": artifact_id})
        self.assertEqual(rejected.exception.status, "BLOCKED")
        self.assertIn("source executable fingerprint", str(rejected.exception))
        self.assertIsNone(FakeTree.last)
        self.assertIsNone(self.bridge.games.session)

    def test_phase3e_executable_replaced_after_preflight_blocks_before_spawn(self):
        candidate_hash = hashlib.sha256((self.build / "barony.exe").read_bytes()).hexdigest()
        _, artifact_id, executable_hash, reference_hash, coverage_path = \
            self.make_phase3e_identity_capsule(approved_executable_hash=candidate_hash)
        coverage_hash = hashlib.sha256(coverage_path.read_bytes()).hexdigest()
        original_stage_fixture = self.bridge.games._prepare_recording_fixture

        def replace_executable_after_preflight(session_root):
            original_stage_fixture(session_root)
            (self.build / "barony.exe").write_bytes(b"replacement executable")

        FakeTree.last = None
        with mock.patch.object(mcp, "PHASE3E_COVERAGE_MANIFEST_SHA256", coverage_hash), \
                mock.patch.object(mcp, "PHASE3E_REFERENCE_TIMELINE_SHA256", reference_hash), \
                mock.patch.object(mcp, "PHASE3E_APPROVED_EXECUTABLE_SHA256", executable_hash), \
                mock.patch.object(self.bridge.games, "_prepare_recording_fixture",
                                  side_effect=replace_executable_after_preflight), \
                mock.patch.object(mcp, "NATIVE_FULL_STATE_RESTORE_SCHEMA_VERSION", 22), \
                mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError) as rejected:
                self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                         "capsule_path": artifact_id})
        self.assertEqual(rejected.exception.status, "BLOCKED")
        self.assertIn("changed during prelaunch checks", str(rejected.exception))
        self.assertIsNone(FakeTree.last_command)
        self.assertIsNone(self.bridge.games.session)

    @staticmethod
    def _phase3e_state(tick, phase, value):
        categories = {name: value + index for index, name in enumerate(
            ("ENTITIES", "GAMEPLAY_TIMERS", "INVENTORY", "MAP",
             "PLAYABLE_Z", "PLAYER", "PLAYER_RUNTIME", "RNG", "WORLD"))}
        return {"record_type": "state", "tick": tick, "sample_phase": phase,
                "hash_version": 2, "root_hash": value, "categories": categories}

    @staticmethod
    def _phase3e_event(name, **fields):
        return {"record_type": "event", "event": name, **fields}

    def _upgrade_test_capsule_to_v2(self, capsule):
        """Create a synthetic full-state-shaped fixture for orchestration-only tests.

        This is not evidence that native schema 22 restoration is implemented.
        Callers must explicitly patch that capability only around fake-process tests.
        """
        checkpoint_path = capsule / "checkpoint.json"
        checkpoint = json.loads(checkpoint_path.read_text(encoding="utf-8"))
        checkpoint["checkpoint_version"] = 2
        checkpoint["runtime_state"] = {
            "format": "barony-automatia-full-runtime-state",
            "schema_version": 22,
            "complete": True,
            "capture_scope": "canonical_hash_contract_v5",
            "runtime_restore_supported": True,
            "identity_strategy": "exact_runtime_uid_preservation",
            "map_instance": checkpoint["map_instance"],
            "map": checkpoint["map"],
            "level": checkpoint["timing"]["current_level"],
            "tick": checkpoint["timing"]["ticks"],
            "hash_version": 5,
            "player": {"entity_uid": checkpoint["player"]["entity_uid"]},
            "entities": [],
            "inventories": [],
            "allocators": {"entity_uids_next": 2, "item_uids_next": 1},
            "rng_streams": [{"name": name} for name in
                             ("local", "net", "map", "map_server", "map_sequence")],
            "canonical_hashes": {
                name: "0x0000000000000000" for name in
                ("PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
                 "RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME")
            },
        }
        checkpoint_path.write_text(json.dumps(checkpoint), encoding="utf-8")

    def _prepare_phase3e_integration_evidence(self, capsule):
        """Create isolated synthetic inputs for exercising the real bridge handoff."""
        self._upgrade_test_capsule_to_v2(capsule)
        evaluator_source = ROOT / "tools" / "automatia_phase3e_acceptance.py"
        shutil.copyfile(evaluator_source, self.repo / "tools" / evaluator_source.name)
        actions_path = capsule / "mcp_actions.json"
        actions = json.loads(actions_path.read_text(encoding="utf-8"))
        capsule_hashes = {
            name: hashlib.sha256((capsule / name).read_bytes()).hexdigest()
            for name in ("manifest.json", "checkpoint.json", "character.json", "replay.json",
                         "diagnostics.json", "mcp_actions.json")
        }
        reference_rows = [self._phase3e_state(10, "post_simulation", 100),
                          self._phase3e_event("keyboard_event_consumed", session_id=actions["session_id"],
                                              key="W", phase="down", tick=10, frame=1, consumed=True)]
        source_run_id = "run-source-" + uuid.uuid4().hex
        source_dir = (self.repo / "automatia-tests" / "results" / "mcp-game"
                      / actions["session_id"] / "evidence" / source_run_id)
        source_dir.mkdir(parents=True, exist_ok=True)
        reference_path = source_dir / "timeline.jsonl"
        reference_bytes = b"".join((json.dumps(row, separators=(",", ":")) + "\n").encode()
                                    for row in reference_rows)
        reference_path.write_bytes(reference_bytes)
        fixture_bytes = mcp.GameSessions._recording_fixture_bytes()
        approved_exe_hash = hashlib.sha256((self.build / "barony.exe").read_bytes()).hexdigest()
        source_observation_path = (self.repo / "automatia-tests" / "results" / "mcp-game"
                                   / actions["session_id"]
                                   / "supervised_recording_observation.json")
        source_observation_path.parent.mkdir(parents=True, exist_ok=True)
        source_observation_path.write_text(json.dumps({
            "format": "automatia-supervised-recording-observation",
            "session_id": actions["session_id"],
            "executable_sha256": approved_exe_hash,
        }), encoding="utf-8")
        coverage_path = (self.repo / "automatia-tests" / "results" / "mcp-game"
                         / actions["session_id"] / "reference" / "manifest.json")
        coverage_path.parent.mkdir(parents=True, exist_ok=True)
        self._phase3e_reference_id = (
            f"root{self.bridge.roots.index(self.repo / 'automatia-tests' / 'results')}"
            f"/mcp-game/{actions['session_id']}/reference/manifest.json")
        self._phase3e_coverage_path = coverage_path
        self._phase3e_reference_arguments = {
            "reference_manifest_path": self._phase3e_reference_id,
            "reference_manifest_sha256": None,
        }
        coverage = {
            "format": "barony-phase3e-reference-coverage", "version": 2,
            "capsule_session_id": actions["session_id"],
            "capsule_created_by_build": actions["build_identity"],
            "reference_run_id": source_run_id,
            "reference_timeline": reference_path.relative_to(self.repo).as_posix(),
            "reference_timeline_sha256": hashlib.sha256(reference_bytes).hexdigest(),
            "reference_metadata_build": actions["build_identity"],
            "source_checkpoint": {"tick": actions["checkpoint_tick"],
                                  "phase": "checkpoint_boundary"},
            "hash_version": 2, "comparison": "root_and_categories_exact",
            "mandatory_samples": [{"tick": 10, "phase": "post_simulation"}],
            "mandatory_ranges": [],
            "first_comparable_source_point": {"tick": 10, "phase": "post_simulation"},
            "event_contract": {"dispatch_tick": "exact_recorded_simulation_tick",
                                "source_frame_is_not_simulation_tick": True,
                                "consumption_order": "same_event_after_dispatch_before_next_required_event",
                                "consumption_tick_delta_min": 0, "consumption_tick_delta_max": 0},
            "action_stream_sha256": hashlib.sha256(actions_path.read_bytes()).hexdigest(),
            "capsule_component_sha256": capsule_hashes,
            "recording_room_fixture_sha256": hashlib.sha256(fixture_bytes).hexdigest(),
            "approved_executable_sha256": approved_exe_hash,
            "reference_executable_sha256": approved_exe_hash,
            "source_executable_observation": source_observation_path.relative_to(self.repo).as_posix(),
            "source_executable_observation_sha256": hashlib.sha256(
                source_observation_path.read_bytes()).hexdigest(),
            "source_capture_provenance": {
                "session_id": actions["session_id"], "session_mode": "single_player",
                "network_session_enabled": False, "independent_source_recording": True,
                "derived_from_candidate_replay": False, "required_post_simulation_points": 1,
                "fixture_identity": mcp.RECORDING_FIXTURE_MAP,
                "canonical_projection_schema_version": 2,
                "canonical_projection_groups": ["ENTITIES", "INVENTORY", "PLAYABLE_Z", "RNG"],
                "canonical_projections_complete": True, "canonical_projections_truncated": False,
                "canonical_hash_contract_changed": False,
            },
        }
        coverage_path.write_text(json.dumps(coverage, sort_keys=True), encoding="utf-8")
        self._phase3e_reference_arguments["reference_manifest_sha256"] = hashlib.sha256(
            coverage_path.read_bytes()).hexdigest()
        state_dir = source_dir / "state"
        state_dir.mkdir()
        projection = {
            "schema_version": 2, "hash_version": 2, "tick": 10, "phase": "post_simulation",
            "complete": True, "truncated": {}, "hashes_remain_authoritative": True,
            "counts": {
                key: {"included": 0, "omitted": 0, "total": 0}
                for key in ("entities", "inventory_entries", "playable_z_entities",
                            "playable_z_features", "rng_streams")
            },
            "entities": [], "inventory": [],
            "playable_z": {"entities": [], "map_features": [],
                           "player_authored_map_layer": 0, "player_floor": 0},
            "rng": [],
        }
        (state_dir / "tick_000000000010.json").write_text(json.dumps({
            "format": "barony-automatia-state-snapshot", "entity_count": 0,
            "hash_version": 2, "tick": 10, "sample_phase": "post_simulation",
            "gameplay_timers": [["simulation_tick", 10]],
            "canonical_diagnostics": projection,
        }), encoding="utf-8")
        return actions

    def _write_complete_phase3e_evidence(self, session, actions):
        run_id = "run-phase3e-e2e"
        evidence = session["evidence_root"] / run_id
        evidence.mkdir(parents=True, exist_ok=False)
        action = actions["events"][0]
        sequence_fields = {"sequence": action["sequence"], "type": action["type"],
                           "key": action["key"], "expected_source_tick": action["tick"],
                           "expected_source_frame": action["frame"], "tick": action["tick"],
                           "checkpoint_tick": actions["checkpoint_tick"],
                           "checkpoint_relative_offset": action["tick"] - actions["checkpoint_tick"],
                           "timing_aligned": True}
        rows = [self._phase3e_state(10, "post_simulation", 100),
                self._phase3e_event("checkpoint_restored", tick=10),
                self._phase3e_event("mcp_action_stream_replay_queued", owned_session_id=session["session_id"],
                                    recorded_session_id=actions["session_id"], event_count=1),
                self._phase3e_event("mcp_action_stream_replay_started", owned_session_id=session["session_id"],
                                    recorded_session_id=actions["session_id"], event_count=1,
                                    ui_ready=True, game_window_focused=True, focus_state_fresh=True,
                                    sdl_keyboard_focus_matches_game_window=True, sdl_window_input_focus=True,
                                    native_foreground_check_required=True,
                                    native_foreground_check_available=True,
                                    native_foreground_matches_game_window=True),
                self._phase3e_event("mcp_action_stream_event_queued", **sequence_fields),
                self._phase3e_event("mcp_action_stream_event_dispatched", **sequence_fields),
                self._phase3e_event("mcp_action_stream_event_consumed", **sequence_fields,
                                    consumption_tick_delta=0, source="automatia_action_stream_replay"),
                self._phase3e_event("keyboard_input", source="automatia_action_stream_replay",
                                    key=action["key"], phase="down", tick=action["tick"]),
                self._phase3e_event("mcp_action_stream_playback_terminal", status="COMPLETE",
                                    expected_event_count=1, dispatched_event_count=1,
                                    consumed_event_count=1, held_key_count=0,
                                    held_button_count=0, pending_release_count=0, tick=10),
                self._phase3e_event("logical_replay_completed", tick=11, failure_tick=11)]
        (evidence / "timeline.jsonl").write_text(
            "".join(json.dumps(row, separators=(",", ":")) + "\n" for row in rows), encoding="utf-8")
        (evidence / "metadata.json").write_text(json.dumps({"run_id": run_id,
            "recording_type": "bug_capsule_restore"}), encoding="utf-8")
        (evidence / "result.json").write_text(json.dumps({"run_id": run_id, "status": "PASS", "result_version": 1,
            "assertion_failures": [], "failure_categories": []}), encoding="utf-8")

    def test_real_session_stop_invokes_evaluator_persists_and_returns_same_pass(self):
        capsule, artifact_id = self.make_action_capsule(name="phase3e_workflow")
        actions = self._prepare_phase3e_integration_evidence(capsule)
        server = mcp.Server(self.bridge)
        server.dispatch({"jsonrpc": "2.0", "id": "initialize", "method": "initialize",
                         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "phase3e-workflow-test", "version": "1"}}})
        server.dispatch({"jsonrpc": "2.0", "method": "notifications/initialized"})
        playback = {"control_protocol_version": 1, "type": "action_stream_playback", "status": "COMPLETE"}
        FakeTree.output = (b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"INITIALIZING"}\n'
                           b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"UI_READY"}\n'
                           + ("AUTOMATIA_UI " + json.dumps(playback) + "\n").encode())
        with mock.patch.object(mcp, "NATIVE_FULL_STATE_RESTORE_SCHEMA_VERSION", 22), \
                mock.patch.object(mcp, "ProcessTree", FakeTree):
            start_rpc = server.dispatch({"jsonrpc": "2.0", "id": "start", "method": "tools/call",
                "params": {"name": "automatia_start_game_session", "arguments": {
                    "confirmation": "START CAPSULE REPLAY", "capsule_path": artifact_id,
                    **self._phase3e_reference_arguments}}})
            if "structuredContent" not in start_rpc.get("result", {}):
                self.fail(f"reference-aware production start was rejected: {start_rpc}")
            launched = start_rpc["result"]["structuredContent"]
            if self.bridge.games.session is None:
                self.fail(f"reference-aware production session ended during startup: {start_rpc}")
            session = self.wait_for_status("RUNNING")
            self._write_complete_phase3e_evidence(session, actions)
            final_state = {"accepted": True, "playback_terminal_status": "COMPLETE",
                           "playback_queue_activated": False,
                           "playback_held_key_count": 0, "playback_held_button_count": 0,
                           "playback_pending_consumption_count": 0}
            with mock.patch.object(self.bridge.games, "_send_command", return_value=final_state):
                stop_rpc = server.dispatch({"jsonrpc": "2.0", "id": "stop", "method": "tools/call",
                    "params": {"name": "automatia_stop_game_session", "arguments": {
                        "session_id": launched["session_id"]}}})
                response = stop_rpc["result"]["structuredContent"]
        decision = response["phase3e_acceptance"]
        session_root = self.repo / "automatia-tests" / "results" / "mcp-game" / launched["session_id"]
        persisted = json.loads((session_root / "phase3e_acceptance.json").read_text(encoding="utf-8"))
        self.assertEqual(decision["status"], "PASS", decision)
        self.assertEqual(decision["status"], persisted["status"])
        self.assertEqual(decision["reason_codes"], sorted({r["code"] for r in persisted["reasons"]}))
        self.assertEqual(decision["evidence_id"], launched["evidence_id"])
        self.assertEqual(decision["result"], "phase3e_acceptance.json")
        self.assertEqual(decision["result_evidence_id"],
                         launched["evidence_id"] + "/phase3e_acceptance.json")
        self.assertEqual(decision["manifest_evidence_id"],
                         launched["evidence_id"] + "/phase3e_session_manifest.json")
        self.assertEqual(decision["result_sha256"], hashlib.sha256(
            (session_root / decision["result"]).read_bytes()).hexdigest())
        self.assertTrue((session_root / "phase3e_session_manifest.json").is_file())
        self.assertEqual(session["process"].poll(), 0)

    def test_real_session_stop_returns_incomplete_when_session_evidence_is_missing(self):
        capsule, artifact_id = self.make_action_capsule(name="phase3e_missing_evidence")
        self._prepare_phase3e_integration_evidence(capsule)
        FakeTree.output = (b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"UI_READY"}\n')
        with mock.patch.object(mcp, "NATIVE_FULL_STATE_RESTORE_SCHEMA_VERSION", 22), \
                mock.patch.object(mcp, "ProcessTree", FakeTree):
            launched = self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                                "capsule_path": artifact_id,
                                                **self._phase3e_reference_arguments})
            session = self.wait_for_status("RUNNING")
            (session["evidence_root"] / "timeline.jsonl").write_text(
                '{"record_type":"event","event":"checkpoint_restored","tick":10}\n', encoding="utf-8")
            final_state = {"accepted": True, "playback_terminal_status": "INCOMPLETE",
                           "playback_queue_activated": False, "playback_held_key_count": 0,
                           "playback_held_button_count": 0, "playback_pending_consumption_count": 0}
            with mock.patch.object(self.bridge.games, "_send_command", return_value=final_state):
                response = self.bridge.games.stop({"session_id": launched["session_id"]})
        decision = response["phase3e_acceptance"]
        persisted = json.loads((session["root"] / "phase3e_acceptance.json").read_text(encoding="utf-8"))
        self.assertEqual(decision["status"], "INCOMPLETE", decision)
        self.assertEqual(decision["status"], persisted["status"])
        self.assertTrue(decision["reason_codes"])
        self.assertNotIn("PASS", decision["reason_codes"])

    def test_real_session_finalizer_rejects_false_positive_evidence_and_persistence_failures(self):
        cases = (
            "missing_native", "corrupt_native_timeline", "foreign_native_session", "native_run_id_mismatch",
            "failed_playback_missing_native",
            "missing_ui_ready", "missing_focus", "missing_terminal",
            "cancelled_playback", "missing_dispatch", "duplicate_dispatch",
            "missing_consumption", "wrong_sequence", "wrong_tick", "missing_reference_phase",
            "state_divergence", "changed_executable", "held_input", "pending_release",
            "unclean_process", "missing_coverage", "evaluator_error", "manifest_collision",
            "result_collision", "terminal_receipt_failure",
        )
        original_executable = (self.build / "barony.exe").read_bytes()
        for case in cases:
            with self.subTest(case=case):
                capsule, artifact_id = self.make_action_capsule(name="phase3e_" + case)
                actions = self._prepare_phase3e_integration_evidence(capsule)
                playback = {"control_protocol_version": 1, "type": "action_stream_playback", "status": "COMPLETE"}
                FakeTree.output = (b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"INITIALIZING"}\n'
                                   b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"UI_READY"}\n'
                                   + ("AUTOMATIA_UI " + json.dumps(playback) + "\n").encode())
                with mock.patch.object(mcp, "NATIVE_FULL_STATE_RESTORE_SCHEMA_VERSION", 22), \
                        mock.patch.object(mcp, "ProcessTree", FakeTree):
                    launched = self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                                        "capsule_path": artifact_id,
                                                        **self._phase3e_reference_arguments})
                    session = self.wait_for_status("RUNNING")
                    self._write_complete_phase3e_evidence(session, actions)
                    native_run = session["evidence_root"] / "run-phase3e-e2e"
                    timeline_path = native_run / "timeline.jsonl"
                    native_path = native_run / "result.json"
                    stdout_path = session["stdout_path"]
                    coverage_path = self._phase3e_coverage_path
                    rows = [json.loads(line) for line in timeline_path.read_text(encoding="utf-8").splitlines()]
                    terminal_event = next(row for row in rows if row.get("event") == "mcp_action_stream_playback_terminal")
                    dispatches = [row for row in rows if row.get("event") == "mcp_action_stream_event_dispatched"]
                    final_state = {"accepted": True, "playback_terminal_status": "COMPLETE",
                                   "playback_queue_activated": False, "playback_held_key_count": 0,
                                   "playback_held_button_count": 0, "playback_pending_consumption_count": 0}
                    cleanup_patch = None
                    evaluator_patch = None
                    receipt_patch = None
                    result_path = session["root"] / "phase3e_acceptance.json"
                    manifest_path = session["root"] / "phase3e_session_manifest.json"
                    if case == "missing_native":
                        native_path.unlink()
                    elif case == "corrupt_native_timeline":
                        timeline_path.write_text("{malformed json}\\n", encoding="utf-8")
                    elif case == "foreign_native_session":
                        next(row for row in rows if row.get("event") == "mcp_action_stream_replay_queued")["owned_session_id"] = "other-session"
                    elif case == "native_run_id_mismatch":
                        native = json.loads(native_path.read_text(encoding="utf-8"))
                        native["run_id"] = "other-run"
                        native_path.write_text(json.dumps(native), encoding="utf-8")
                    elif case == "failed_playback_missing_native":
                        native_path.unlink()
                        terminal_event["status"] = "FAILED"
                        final_state["playback_terminal_status"] = "FAILED"
                        stdout_path.write_text('AUTOMATIA_UI {"control_protocol_version":1,"type":"action_stream_playback","status":"FAILED"}\n', encoding="utf-8")
                    elif case == "missing_ui_ready":
                        stdout_path.write_text("AUTOMATIA_UI {\"control_protocol_version\":1,\"type\":\"action_stream_playback\",\"status\":\"COMPLETE\"}\n", encoding="utf-8")
                    elif case == "missing_focus":
                        next(row for row in rows if row.get("event") == "mcp_action_stream_replay_started")["focus_state_fresh"] = False
                    elif case == "missing_terminal":
                        rows.remove(terminal_event)
                        stdout_path.write_text("AUTOMATIA_UI {\"control_protocol_version\":1,\"type\":\"readiness\",\"stage\":\"UI_READY\"}\n", encoding="utf-8")
                    elif case == "cancelled_playback":
                        terminal_event["status"] = "CANCELLED"
                        rows.append(self._phase3e_event("mcp_action_stream_replay_cancelled", reason="test cancellation"))
                    elif case == "missing_dispatch":
                        rows.remove(dispatches[0])
                    elif case == "duplicate_dispatch":
                        rows.append(dict(dispatches[0]))
                    elif case == "missing_consumption":
                        rows.remove(next(row for row in rows if row.get("event") == "mcp_action_stream_event_consumed"))
                    elif case == "wrong_sequence":
                        dispatches[0]["sequence"] = 2
                    elif case == "wrong_tick":
                        dispatches[0]["tick"] = 11
                    elif case == "missing_reference_phase":
                        coverage = json.loads(coverage_path.read_text(encoding="utf-8"))
                        coverage["mandatory_samples"] = [{"tick": 11, "phase": "post_simulation"}]
                        coverage_path.write_text(json.dumps(coverage), encoding="utf-8")
                    elif case == "state_divergence":
                        rows[0]["root_hash"] = 999
                    elif case == "changed_executable":
                        (self.build / "barony.exe").write_bytes(b"changed after process start")
                    elif case == "held_input":
                        terminal_event["held_key_count"] = 1
                        final_state["playback_held_key_count"] = 1
                    elif case == "pending_release":
                        terminal_event["pending_release_count"] = 1
                    elif case == "unclean_process":
                        cleanup_patch = mock.patch.object(FakeTree, "terminate", return_value=None)
                    elif case == "missing_coverage":
                        coverage_path.unlink()
                    elif case == "evaluator_error":
                        evaluator_patch = mock.patch.object(mcp.importlib.util, "spec_from_file_location",
                                                            side_effect=RuntimeError("injected evaluator import error"))
                    elif case == "manifest_collision":
                        manifest_path.write_text("preserve-this-manifest", encoding="utf-8")
                    elif case == "result_collision":
                        result_path.write_text("preserve-this-result", encoding="utf-8")
                    elif case == "terminal_receipt_failure":
                        receipt_patch = mock.patch.object(self.bridge.games, "_write_terminal_receipt",
                                                          return_value=False)
                    if case not in {"missing_native", "corrupt_native_timeline", "missing_ui_ready", "missing_terminal",
                                    "missing_coverage", "manifest_collision", "result_collision"}:
                        timeline_path.write_text("".join(json.dumps(row, separators=(",", ":")) + "\n"
                                                          for row in rows), encoding="utf-8")
                    if case == "unclean_process":
                        cleanup_patch.start()
                    if evaluator_patch:
                        evaluator_patch.start()
                    if receipt_patch:
                        receipt_patch.start()
                    try:
                        with mock.patch.object(self.bridge.games, "_send_command", return_value=final_state):
                            response = self.bridge.games.stop({"session_id": launched["session_id"]})
                    finally:
                        if evaluator_patch:
                            evaluator_patch.stop()
                        if receipt_patch:
                            receipt_patch.stop()
                        if cleanup_patch:
                            cleanup_patch.stop()
                        if case == "changed_executable":
                            (self.build / "barony.exe").write_bytes(original_executable)
                        if case == "unclean_process":
                            session["process"].returncode = 0
                decision = response["phase3e_acceptance"]
                self.assertNotEqual(decision["status"], "PASS", decision)
                self.assertTrue(decision.get("reasons") or decision.get("reason_codes"), case)
                if case == "failed_playback_missing_native":
                    self.assertEqual(decision["status"], "FAIL", decision)
                    self.assertIn("PLAYBACK_FAILED", decision["reason_codes"])
                if case == "result_collision":
                    self.assertEqual(result_path.read_text(encoding="utf-8"), "preserve-this-result")
                elif case == "manifest_collision":
                    self.assertEqual(manifest_path.read_text(encoding="utf-8"), "preserve-this-manifest")
                elif result_path.is_file():
                    persisted = json.loads(result_path.read_text(encoding="utf-8"))
                    self.assertEqual(decision["status"], persisted["status"], case)

    def test_capsule_replay_requires_its_confirmation_and_only_launches_discovered_safe_artifacts(self):
        capsule, artifact_id = self.make_action_capsule()
        self._prepare_phase3e_integration_evidence(capsule)
        with self.assertRaises(mcp.ExecutionError) as blocked:
            self.bridge.games.start({"confirmation": "START GAME SESSION",
                                     "capsule_path": artifact_id})
        self.assertEqual(blocked.exception.status, "BLOCKED")

        with mock.patch.object(mcp, "NATIVE_FULL_STATE_RESTORE_SCHEMA_VERSION", 22), \
                mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                                "capsule_path": artifact_id,
                                                **self._phase3e_reference_arguments})
            self.wait_for_status("RUNNING")
            self.assertTrue(started["capsule_replay_requested"])
            self.assertEqual(started["capsule_mode"], "replay")
            command = FakeTree.last_command
            self.assertEqual(command[-2:], ["--automatia-capsule", str(capsule.resolve())])
            session_flag = command.index("--automatia-session-id")
            self.assertEqual(command[session_flag + 1], started["session_id"])
            self.assertEqual(Path(FakeTree.last_kwargs["cwd"]),
                             self.repo / "automatia-tests/results/mcp-game" / started["session_id"])
            self.bridge.games.stop({"session_id": started["session_id"]})

    def test_capsule_diagnostic_restore_is_allowlisted_and_never_enables_replay_controls(self):
        capsule, artifact_id = self.make_action_capsule(name="diagnostic_restore")
        blocked_cases = (
            {"confirmation": "START CAPSULE REPLAY", "capsule_path": artifact_id,
             "capsule_mode": "diagnostic_restore"},
            {"confirmation": "START CAPSULE DIAGNOSTIC RESTORE", "capsule_path": artifact_id,
             "capsule_mode": "diagnostic_restorex"},
            {"confirmation": "START CAPSULE DIAGNOSTIC RESTORE",
             "capsule_mode": "diagnostic_restore"},
        )
        with mock.patch.object(mcp, "ProcessTree") as process_tree:
            for arguments in blocked_cases:
                with self.subTest(arguments=arguments), self.assertRaises(mcp.ExecutionError):
                    self.bridge.games.start(arguments)
            process_tree.assert_not_called()

        diagnostic_record = {
            "control_protocol_version": 1, "type": "diagnostic_restore",
            "diagnostic_restore_mode": True, "capsule_identity": "fixture@map-instance",
            "action_stream_present": True, "action_stream_status": "INTENTIONALLY_INACTIVE",
            "playback_queue_activated": False, "native_restore_status": "RESTORED",
            "native_restore_detail": "native restore validated",
            "replay_origin_events_dispatched": 0, "replay_origin_events_consumed": 0,
        }
        output = (b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"INITIALIZING"}\n'
                  + b"AUTOMATIA_UI " + json.dumps(diagnostic_record).encode("utf-8") + b"\n"
                  + b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"UI_READY"}\n')
        with mock.patch.object(mcp, "ProcessTree", FakeTree), mock.patch.object(FakeTree, "output", output):
            started = self.bridge.games.start({
                "confirmation": "START CAPSULE DIAGNOSTIC RESTORE",
                "capsule_path": artifact_id,
                "capsule_mode": "diagnostic_restore",
            })
            self.wait_for_status("RUNNING")
            self.assertEqual(started["capsule_mode"], "diagnostic_restore")
            command = FakeTree.last_command
            self.assertIn("--automatia-diagnostic-restore", command)
            self.assertNotIn("--automatia-debug-keyboard", command)
            self.assertNotIn("--automatia-debug-mouse", command)
            self.assertEqual(command[-2:], ["--automatia-capsule", str(capsule.resolve())])
            self.assertEqual(self.bridge.games.sessions[started["session_id"]]["diagnostic_restore"],
                             diagnostic_record)
            self.bridge.games.stop({"session_id": started["session_id"]})

    def test_capsule_replay_rejects_missing_action_stream_network_vr_and_undiscovered_paths(self):
        _, missing_actions = self.make_action_capsule(name="missing", with_actions=False)
        _, with_vr = self.make_action_capsule(name="vr", vr=True)
        _, with_network = self.make_action_capsule(name="network", network=True)
        for artifact_id, message in ((missing_actions, "no MCP action stream"),
                                     (with_vr, "network or VR"),
                                     (with_network, "network or VR"),
                                     ("C:/outside/manifest.json", "invalid artifact identifier")):
            with self.subTest(artifact_id=artifact_id), self.assertRaises(mcp.ToolError) as rejected:
                self.bridge.games.start({"confirmation": "START CAPSULE REPLAY",
                                         "capsule_path": artifact_id})
            self.assertIn(message, str(rejected.exception))
        self.assertIsNone(self.bridge.games.session)

    def test_action_stream_validation_requires_matching_session_build_ticks_and_consumed_events(self):
        capsule, artifact_id = self.make_action_capsule()
        summary = self.bridge.capsule(artifact_id, expected_session_id="11111111-1111-4111-8111-111111111111")
        self.assertTrue(summary["complete_replay_capsule"])
        self.assertTrue(summary["static_replay_candidate"])
        self.assertFalse(summary["replay_ready"])
        self.assertEqual(summary["action_stream"]["event_count"], 1)
        stream_path = capsule / "mcp_actions.json"
        stream = json.loads(stream_path.read_text(encoding="utf-8"))
        stream["session_id"] = "22222222-2222-4222-8222-222222222222"
        stream_path.write_text(json.dumps(stream), encoding="utf-8")
        rejected = self.bridge.capsule(artifact_id, expected_session_id="11111111-1111-4111-8111-111111111111")
        self.assertFalse(rejected["complete_replay_capsule"])

        stream["session_id"] = "11111111-1111-4111-8111-111111111111"
        stream["events"][0]["consumed"] = False
        stream_path.write_text(json.dumps(stream), encoding="utf-8")
        rejected = self.bridge.capsule(artifact_id)
        self.assertFalse(rejected["action_stream"]["valid"])

        stream["events"][0]["consumed"] = True
        for mutation in (
                lambda item: item.update(build_identity="different-build"),
                lambda item: item.update(checkpoint_tick=9),
                lambda item: item["events"][0].update(tick=12),
                lambda item: item["events"][0].update(type="arbitrary_command")):
            candidate = json.loads(json.dumps(stream))
            mutation(candidate)
            stream_path.write_text(json.dumps(candidate), encoding="utf-8")
            rejected = self.bridge.capsule(artifact_id)
            self.assertFalse(rejected["action_stream"]["valid"])

    def test_capsule_operations_have_strict_session_name_schemas(self):
        for name in ("automatia_create_bug_capsule_checkpoint", "automatia_capture_bug_capsule",
                     "automatia_find_session_capsule"):
            with self.subTest(name=name):
                with self.assertRaises(mcp.ToolError):
                    mcp.validate_arguments(name, {"session_id": "x" * 36, "capsule_name": "../escape"})
                with self.assertRaises(mcp.ToolError):
                    mcp.validate_arguments(name, {"session_id": "x" * 36, "capsule_name": "ok", "command": "quit"})

    def test_exact_session_capsule_lookup_bypasses_global_scan(self):
        started = self.start_fake_running_session()
        name = "exact_test"
        capsule = self.bridge.games.session["root"] / "bug-capsules" / name
        capsule.mkdir(parents=True)
        manifest = {"automatia_bug_capsule_version": 1, "replay_version": 1,
                    "created_by_build": "fixture", "created_at": "2026-11-03T00:00:00Z",
                    "map": "start.lmp", "map_instance": "fixture", "level": 0,
                    "checkpoint_tick": 10, "failure_tick": 10}
        (capsule / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
        with mock.patch.object(self.bridge, "scan", side_effect=AssertionError("global scan must not run")):
            result = self.bridge.games.find_session_capsule({"session_id": started["session_id"],
                                                             "capsule_name": name})
        self.assertEqual(result["capsule_path"], started["evidence_id"]
                         + "/bug-capsules/" + name + "/manifest.json")
        self.bridge.games.stop({"session_id": started["session_id"]})

    def test_checkpoint_and_capture_reuse_narrow_runtime_commands_and_verify_capsule(self):
        started = self.start_fake_running_session()
        session_id = started["session_id"]
        state = self.focused_sample(
            ui_state={"context": "GAME"},
            local_only=True,
            gameplay_state={"fresh": True, "session_id": session_id,
                            "lifecycle_stage": "UI_READY", "map": {"identity": "start.lmp"},
                            "local_player": {"alive": True}},
        )
        capsule_name = "bounded_acceptance"
        capsule = self.bridge.games.session["root"] / "bug-capsules" / capsule_name
        commands = []

        def send(_session, command, wait=True):
            commands.append(command)
            if command == "get_automation_state":
                return state
            if command == "arm_bug_capsule_checkpoint " + capsule_name:
                return {"session_id": session_id, "capsule_name": capsule_name,
                        "checkpoint_tick": 10, "action_stream_recording": True}
            if command == "capture_bug_capsule " + capsule_name:
                capsule.mkdir(parents=True)
                manifest = {"automatia_bug_capsule_version": 1, "replay_version": 1,
                            "created_by_build": "fixture", "created_at": "2026-11-03T00:00:00Z",
                            "map": "start.lmp", "map_instance": "fixture", "level": 0,
                            "checkpoint_tick": 10, "failure_tick": 11}
                (capsule / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
                checkpoint_doc = {
                    "format": "barony-automatia-checkpoint", "checkpoint_version": 1,
                    "session_id": "123", "character_file": "character.json",
                    "map": "start.lmp", "map_instance": "fixture",
                    "player": {"position": [0, 0, 0], "rotation": [0, 0, 0],
                               "velocity": [0, 0, 0], "playable_floor": 0,
                               "authored_map_layer": 0, "entity_uid": 1},
                    "rng": {key: {} for key in ("local", "net", "map", "map_server", "map_sequence")},
                    "timing": {"ticks": 10, "completion_time": 10, "current_level": 0,
                               "secret_level": False, "map_seed": 7},
                    "world": {"format": "barony-automatia-world", "session_id": "123",
                              "sam_fingerprint": ""},
                }
                replay_doc = {"format": "barony-automatia-logical-replay",
                              "replay_version": 1, "checkpoint_tick": 10,
                              "failure_tick": 11,
                              "frames": [{"tick": 10, "actions": []}]}
                (capsule / "checkpoint.json").write_text(json.dumps(checkpoint_doc), encoding="utf-8")
                character = {"magic_cookie": "BARONYJSONSAVE", "gamekey": 123,
                             "players": [{}], "players_connected": [1]}
                (capsule / "character.json").write_text(json.dumps(character), encoding="utf-8")
                (capsule / "replay.json").write_text(json.dumps(replay_doc), encoding="utf-8")
                diagnostics = {"format": "barony-automatia-diagnostics",
                               "checkpoint_tick": 10, "failure_tick": 11}
                (capsule / "diagnostics.json").write_text(json.dumps(diagnostics), encoding="utf-8")
                stream = {"format": "barony-automatia-mcp-action-stream", "action_stream_version": 1,
                          "source": "mcp", "checkpoint_tick": 10, "failure_tick": 11,
                          "session_id": session_id, "build_identity": "fixture",
                          "events": [{"sequence": 1, "tick": 10, "frame": 1,
                                      "type": "key_down", "consumed": True, "key": "W"}]}
                (capsule / "mcp_actions.json").write_text(json.dumps(stream), encoding="utf-8")
                return {"session_id": session_id, "capsule_name": capsule_name,
                        "capsule_path": "./bug-capsules/" + capsule_name}
            raise AssertionError("unexpected internal command")

        with mock.patch.object(self.bridge.games, "_send_command", side_effect=send):
            checkpoint = self.bridge.games.create_capsule_checkpoint(
                {"session_id": session_id, "capsule_name": capsule_name})
            capture = self.bridge.games.capture_bug_capsule(
                {"session_id": session_id, "capsule_name": capsule_name})
        self.assertTrue(checkpoint["checkpoint_armed"])
        self.assertTrue(capture["captured"])
        self.assertTrue(capture["complete_replay_capsule"])
        self.assertTrue(capture["static_replay_candidate"])
        self.assertFalse(capture["replay_ready"])
        self.assertFalse(capture["deterministic_replay_ready"])
        self.assertFalse(capture["native_deterministic_restore_supported"])
        self.assertTrue(capture["static_restore_preflight"])
        self.assertEqual(capture["action_stream_event_count"], 1)
        exact = self.bridge.games.find_session_capsule(
            {"session_id": session_id, "capsule_name": capsule_name})
        self.assertEqual(exact["capsule_path"], started["evidence_id"]
                         + "/bug-capsules/" + capsule_name + "/manifest.json")
        self.assertEqual(exact["action_stream"]["session_id"], session_id)
        self.assertEqual(commands, ["get_automation_state", "arm_bug_capsule_checkpoint " + capsule_name,
                                    "get_automation_state", "capture_bug_capsule " + capsule_name])
        self.bridge.games.stop({"session_id": session_id})

    def test_replay_readiness_rejects_missing_malformed_or_unmatched_sam_and_metadata(self):
        manifest = {"map": "start.lmp", "map_instance": "fixture", "level": 0,
                    "checkpoint_tick": 10, "failure_tick": 11, "replay_version": 1}
        checkpoint = {"format": "barony-automatia-checkpoint", "checkpoint_version": 1,
                      "session_id": "123", "character_file": "character.json",
                      "map": "start.lmp", "map_instance": "fixture",
                      "player": {"position": [0, 0, 0], "rotation": [0, 0, 0],
                                 "velocity": [0, 0, 0], "playable_floor": 0,
                                 "authored_map_layer": 0, "entity_uid": 1},
                      "rng": {key: {} for key in ("local", "net", "map", "map_server", "map_sequence")},
                      "timing": {"ticks": 10, "completion_time": 10, "current_level": 0,
                                "secret_level": False, "map_seed": 7}, "world": {"format": "barony-automatia-world",
                          "session_id": "123", "sam_fingerprint": "addon@1.2.3+0123456789abcdef"}}
        character = {"magic_cookie": "BARONYJSONSAVE", "gamekey": 123,
                     "players": [{}], "players_connected": [1]}
        self.assertTrue(mcp.validate_capsule_checkpoint(checkpoint, manifest, character)["valid"])
        for fingerprint in (None, "bad", "z@1;a@1", "addon@1.2.3+not-a-digest"):
            invalid = json.loads(json.dumps(checkpoint))
            if fingerprint is None:
                invalid["world"].pop("sam_fingerprint")
            else:
                invalid["world"]["sam_fingerprint"] = fingerprint
            with self.assertRaises(mcp.ToolError):
                mcp.validate_capsule_checkpoint(invalid, manifest, character)
        invalid = json.loads(json.dumps(checkpoint))
        invalid["map"] = "other.lmp"
        with self.assertRaises(mcp.ToolError):
            mcp.validate_capsule_checkpoint(invalid, manifest, character)
        replay = {"format": "barony-automatia-logical-replay", "replay_version": 1,
                  "checkpoint_tick": 10, "failure_tick": 11,
                  "frames": [{"tick": 10, "actions": []}]}
        self.assertTrue(mcp.validate_logical_replay(replay, manifest)["valid"])
        replay["failure_tick"] = 12
        with self.assertRaises(mcp.ToolError):
            mcp.validate_logical_replay(replay, manifest)

    def test_replay_readiness_requires_native_timing_contract(self):
        capsule_dir, artifact_id = self.make_action_capsule()
        summary = self.bridge.capsule(artifact_id)
        self.assertTrue(summary["static_restore_preflight"])
        self.assertTrue(summary["static_replay_candidate"])
        self.assertFalse(summary["replay_ready"])
        self.assertFalse(summary["deterministic_replay_ready"])
        checkpoint_path = capsule_dir / "checkpoint.json"
        original = json.loads(checkpoint_path.read_text(encoding="utf-8"))
        invalid_timing = (
            {**original["timing"], "secret_level": 0},
            {**original["timing"], "ticks": 9},
            {**original["timing"], "current_level": 1},
            {key: value for key, value in original["timing"].items() if key != "map_seed"},
            {**original["timing"], "completion_time": 2 ** 32},
        )
        for timing in invalid_timing:
            with self.subTest(timing=timing):
                candidate = json.loads(json.dumps(original))
                candidate["timing"] = timing
                checkpoint_path.write_text(json.dumps(candidate), encoding="utf-8")
                rejected = self.bridge.capsule(artifact_id)
                self.assertFalse(rejected["static_restore_preflight"])
                self.assertFalse(rejected["complete_replay_capsule"])
                self.assertFalse(rejected["static_replay_candidate"])
        checkpoint_path.write_text(json.dumps(original), encoding="utf-8")

    def mouse_sender(self, focus=None):
        calls = []
        sample = self.focused_sample(**(focus or {}))

        def send(session, command, wait=True):
            calls.append((command, wait))
            if command == "get_automation_state":
                return sample
            return {"accepted": True, "command": command.split(" ", 1)[0],
                    "phase": "queued", "event_consumed": False}
        return calls, send

    def test_mouse_move_and_button_actions_use_owned_sdl_window_commands(self):
        started = self.start_fake_running_session()
        calls, send = self.mouse_sender()
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=send):
            moved = self.bridge.games.mouse({"session_id": started["session_id"],
                                             "action": "move", "x": 200, "y": 100})
            down = self.bridge.games.mouse({"session_id": started["session_id"],
                                            "action": "down", "button": "left", "x": 250, "y": 120})
            up = self.bridge.games.mouse({"session_id": started["session_id"],
                                          "action": "up", "button": "left"})
            right_click = self.bridge.games.mouse({"session_id": started["session_id"],
                                                   "action": "click", "button": "right", "x": 320, "y": 220})
            self.assertEqual(moved["x_window_logical"], 200)
            self.assertEqual(moved["y_window_logical"], 100)
            self.assertEqual(moved["event_consumption"], "not confirmed by queue acknowledgment")
            self.assertEqual(down["button"], "left")
            self.assertEqual(up["focus_required"], False)
            self.assertEqual(right_click["game_response"]["phase"], "queued")
            self.assertEqual([entry[0] for entry in calls], [
                "get_automation_state", "mouse_move 200 100",
                "get_automation_state", "mouse_down left 250 120",
                "mouse_up left",
                "get_automation_state", "mouse_click right 320 220"])
        self.bridge.games.stop({"session_id": started["session_id"]})

    def test_screenshot_mapping_accounts_for_crop_letterbox_and_hidpi(self):
        started = self.start_fake_running_session()
        calls, send = self.mouse_sender()
        args = {"session_id": started["session_id"], "action": "click", "button": "left",
                "coordinate_space": "screenshot", "x": 500, "y": 300,
                "screenshot_width": 1920, "screenshot_height": 1080,
                "viewport_x": 240, "viewport_y": 90,
                "viewport_width": 1440, "viewport_height": 810}
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=send):
            result = self.bridge.games.mouse(args)
        self.assertEqual((result["x_window_logical"], result["y_window_logical"]), (231, 187))
        self.assertEqual(result["coordinate_mapping"]["window_logical_size"], [1280, 720])
        self.assertEqual(calls[-1][0], "mouse_click left 231 187")
        self.bridge.games.stop({"session_id": started["session_id"]})

    def test_mouse_press_rejected_for_unfocused_stale_or_native_disagreement(self):
        started = self.start_fake_running_session()
        sid = started["session_id"]
        variants = (
            {"game_window_focused": False, "sdl_keyboard_focus_matches_game_window": False,
             "sdl_window_input_focus": False, "native_foreground_matches_game_window": False},
            {"focus_state_fresh": False, "focus_sample_age_ms": 1001},
            {"native_foreground_matches_game_window": False},
        )
        for variant in variants:
            calls, send = self.mouse_sender(variant)
            with mock.patch.object(self.bridge.games, "_send_command", side_effect=send):
                with self.assertRaises(mcp.ExecutionError) as blocked:
                    self.bridge.games.mouse({"session_id": sid, "action": "down",
                                             "button": "left", "x": 10, "y": 10})
            self.assertEqual(blocked.exception.status, "BLOCKED")
            self.assertEqual([entry[0] for entry in calls], ["get_automation_state"])
        self.bridge.games.stop({"session_id": sid})

    def test_mouse_release_and_release_all_remain_available_after_focus_loss(self):
        started = self.start_fake_running_session()
        sid = started["session_id"]
        calls, focused_send = self.mouse_sender()
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=focused_send):
            self.bridge.games.mouse({"session_id": sid, "action": "down", "button": "left", "x": 10, "y": 10})
        self.assertIn("left", self.bridge.games.session["held_mouse_buttons"])
        calls.clear()
        _, release_sender = self.mouse_sender({"game_window_focused": False,
                                               "sdl_keyboard_focus_matches_game_window": False,
                                               "sdl_window_input_focus": False,
                                               "native_foreground_matches_game_window": False})
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=release_sender):
            result = self.bridge.games.mouse({"session_id": sid, "action": "up", "button": "left"})
            self.assertEqual(result["focus_required"], False)
            released = self.bridge.games.mouse({"session_id": sid, "action": "release_all"})
            self.assertTrue(released["released"])
            released_everything = self.bridge.games.release({"session_id": sid})
        self.assertEqual(released_everything["game_response"], released_everything["game_responses"]["keyboard"])
        self.assertEqual(released_everything["game_responses"].keys(), {"keyboard", "mouse"})
        self.assertEqual(self.bridge.games.session["held_mouse_buttons"], set())
        self.bridge.games.stop({"session_id": sid})

    def test_mouse_coordinate_and_argument_validation_and_viewport_clipping(self):
        started = self.start_fake_running_session()
        sid = started["session_id"]
        invalid = (
            {"session_id": sid, "action": "move", "x": -1, "y": 0},
            {"session_id": sid, "action": "move", "x": 16385, "y": 0},
            {"session_id": sid, "action": "down", "button": "middle", "x": 0, "y": 0},
        )
        for args in invalid:
            with self.subTest(args=args), self.assertRaises(mcp.ToolError):
                mcp.validate_arguments("automatia_send_mouse_input", args)
        with self.assertRaises(mcp.ToolError):
            self.bridge.games.mouse({"session_id": sid, "action": "click", "button": "left", "x": 0, "y": 0})
        calls, send = self.mouse_sender()
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=send):
            with self.assertRaises(mcp.ToolError):
                self.bridge.games.mouse({"session_id": sid, "action": "move", "x": 1280, "y": 0})
            for args in (
                {"session_id": sid, "action": "click", "button": "left", "x": 5, "y": 5,
                 "coordinate_space": "screenshot", "screenshot_width": 100, "screenshot_height": 100,
                 "viewport_x": 10, "viewport_y": 10, "viewport_width": 80, "viewport_height": 80},
            ):
                with self.assertRaises(mcp.ToolError):
                    self.bridge.games.mouse(args)
        self.bridge.games.stop({"session_id": sid})

    def test_timeout_manual_stop_and_shutdown_release_mouse_tracking(self):
        started = self.start_fake_running_session()
        sid = started["session_id"]
        self.bridge.games.session["held_mouse_buttons"].add("right")
        stopped = self.bridge.games.stop({"session_id": sid})
        self.assertFalse(stopped["process_alive"])
        self.assertEqual(stopped["held_mouse_buttons"], [])
        self.assertTrue(FakeTree.last.terminated)

    def test_mouse_tool_schema_is_strict_and_game_tools_remain_mutating(self):
        schema = mcp.TOOL_MAP["automatia_send_mouse_input"]
        self.assertFalse(schema["additionalProperties"])
        for action in ("move", "down", "up", "click", "release_all"):
            self.assertIn(action, schema["properties"]["action"]["enum"])
        with self.assertRaises(mcp.ToolError):
            mcp.validate_arguments("automatia_send_mouse_input", {
                "session_id": "a" * 36, "action": "move", "x": True, "y": 0})

    def test_startup_and_active_session_deadlines_are_independent(self):
        import threading
        gate = threading.Event()
        original = self.bridge.games._read_output
        with mock.patch.object(mcp, "ProcessTree", FakeTree), \
             mock.patch.object(self.bridge.games, "_read_output", side_effect=lambda session: (gate.wait(), original(session))):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION",
                                               "startup_timeout_seconds": 90,
                                               "active_session_timeout_seconds": 300})
            session = self.bridge.games.session
            self.assertEqual(started["startup_timeout_seconds"], 90)
            self.assertEqual(started["active_session_timeout_seconds"], 300)
            self.assertEqual(started["timeout_seconds"], 300)
            self.assertEqual(session["startup_timeout_seconds"], 90)
            self.assertEqual(session["active_session_timeout_seconds"], 300)
            self.assertGreater(session["startup_deadline"] - mcp.time.monotonic(), 89)
            self.assertIsNone(session["active_session_deadline"])
            gate.set()
            self.wait_for_status("RUNNING")
            self.assertIsNone(session["startup_deadline"])
            self.assertGreater(session["active_session_deadline"] - mcp.time.monotonic(), 299)
            snapshot = self.bridge.games._snapshot()
            self.assertIsNone(snapshot["startup_deadline_remaining_seconds"])
            self.assertGreater(snapshot["active_session_deadline_remaining_seconds"], 299)
            self.bridge.games.stop({"session_id": started["session_id"]})
            gate.set()

    def test_timeout_defaults_and_legacy_alias_are_compatible(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            default_started = self.bridge.games.start({"confirmation": "START GAME SESSION"})
            self.assertEqual(default_started["startup_timeout_seconds"], 180)
            self.assertEqual(default_started["active_session_timeout_seconds"], 600)
            self.assertEqual(default_started["timeout_seconds"], 600)
            self.bridge.games.stop({"session_id": default_started["session_id"]})

            legacy_started = self.bridge.games.start({"confirmation": "START GAME SESSION",
                                                      "timeout_seconds": 120,
                                                      "startup_timeout_seconds": 75})
            self.assertEqual(legacy_started["startup_timeout_seconds"], 75)
            self.assertEqual(legacy_started["active_session_timeout_seconds"], 120)
            self.assertEqual(legacy_started["timeout_seconds"], 120)
            self.bridge.games.stop({"session_id": legacy_started["session_id"]})
        with self.assertRaises(mcp.ToolError):
            mcp.validate_arguments("automatia_start_game_session", {
                "confirmation": "START GAME SESSION", "timeout_seconds": 120,
                "active_session_timeout_seconds": 240})

    def test_timeout_arguments_are_bounded_and_reject_booleans(self):
        for field, value in (("startup_timeout_seconds", 0),
                             ("startup_timeout_seconds", 3601),
                             ("active_session_timeout_seconds", 59),
                             ("active_session_timeout_seconds", 3601),
                             ("startup_timeout_seconds", True)):
            with self.subTest(field=field, value=value), self.assertRaises(mcp.ToolError):
                mcp.validate_arguments("automatia_start_game_session", {
                    "confirmation": "START GAME SESSION", field: value})

    def test_startup_handshake_reports_initializing_then_ui_ready(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION"})
            self.assertEqual(started["status"], "INITIALIZING")
            self.assertEqual(started["startup_stage"], "PROCESS_STARTED")
            self.wait_for_status("RUNNING")
            self.assertEqual(self.bridge.games.session["startup_stage"], "UI_READY")
            self.assertTrue(self.bridge.games.session["readiness"].is_set())
            self.bridge.games.stop({"session_id": started["session_id"]})

    def test_startup_timeout_terminates_owned_process_and_reports_diagnostics(self):
        FakeTree.output = b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"INITIALIZING"}\n'
        with mock.patch.object(mcp, "ProcessTree", FakeTree), \
             mock.patch.object(mcp, "GAME_STARTUP_TIMEOUT_SECONDS", 0.02):
            self.bridge.games.start({"confirmation": "START GAME SESSION"})
            self.wait_for_status("TIMEOUT")
        self.assertIn("startup deadline expired", " ".join(self.bridge.games.session["startup_diagnostics"]))
        self.assertTrue(FakeTree.last.terminated)

    def test_commands_are_blocked_before_readiness(self):
        sid = "77777777-7777-7777-7777-777777777777"
        self.bridge.games.session = {"session_id": sid, "status": "INITIALIZING",
                                     "process": FakeProcess(), "held_keys": set()}
        with self.assertRaises(mcp.ExecutionError) as blocked:
            self.bridge.games._owned(sid)
        self.assertEqual(blocked.exception.status, "BLOCKED")

    def test_protocol_reader_ignores_malformed_output_and_accepts_readiness(self):
        session = {"process": FakeProcess(), "stdout_file": io.BytesIO(),
                   "responses": __import__("queue").Queue(), "readiness": __import__("threading").Event(),
                   "status": "INITIALIZING", "active_session_timeout_seconds": 30,
                   "active_session_deadline": None,
                   "startup_stage": "PROCESS_STARTED", "startup_diagnostics": []}
        session["process"].stdout = io.BytesIO(
            b"ordinary startup output\n"
            b"AUTOMATIA_UI not-json\n"
            b"AUTOMATIA_UI []\n"
            b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":[]}\n'
            b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"INITIALIZING"}\n'
            b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"UI_READY"}\n')
        self.bridge.games._read_output(session)
        self.assertTrue(session["readiness"].is_set())
        self.assertEqual(session["startup_stage"], "UI_READY")
        self.assertTrue(any("malformed" in item for item in session["startup_diagnostics"]))

    def test_native_restore_failed_readiness_is_not_ui_ready_and_terminates_owned_process(self):
        import queue
        import threading
        process = FakeProcess()
        process.stdout = io.BytesIO(
            b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness",'
            b'"stage":"INITIALIZING"}\n'
            b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness",'
            b'"stage":"FAILED"}\n')
        session = {"process": process, "stdout_file": io.BytesIO(),
                   "responses": queue.Queue(), "readiness": threading.Event(),
                   "status": "INITIALIZING", "startup_stage": "PROCESS_STARTED",
                   "startup_deadline": None, "active_session_deadline": None,
                   "active_session_timeout_seconds": 30, "startup_diagnostics": []}
        with mock.patch.object(self.bridge.games, "_cleanup") as cleanup:
            self.bridge.games._read_output(session)
        self.assertEqual(session["status"], "FAILED")
        self.assertEqual(session["startup_stage"], "FAILED")
        self.assertFalse(session["readiness"].is_set())
        cleanup.assert_called_once_with(session, terminate=True)

    def test_late_ui_ready_does_not_resurrect_stopped_session(self):
        import queue
        import threading
        process = FakeProcess()
        process.stdout = io.BytesIO(
            b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness",'
            b'"stage":"UI_READY"}\n')
        session = {"process": process, "stdout_file": io.BytesIO(),
                   "responses": queue.Queue(), "readiness": threading.Event(),
                   "status": "STOPPED", "startup_stage": "STOPPED", "timeout": 30,
                   "active_session_deadline": None, "startup_deadline": None,
                   "active_session_timeout_seconds": 30, "startup_diagnostics": []}
        self.bridge.games._read_output(session)
        self.assertEqual(session["status"], "STOPPED")
        self.assertEqual(session["startup_stage"], "STOPPED")
        self.assertFalse(session["readiness"].is_set())

    def recording_input_state(self, session_id, **overrides):
        state = self.focused_sample(
            ui_state={"context": "GAME"}, local_only=True,
            gameplay_state={"fresh": True, "session_id": session_id,
                            "lifecycle_stage": "UI_READY", "sample_tick": 20,
                            "session_mode": "single_player", "network_session_enabled": False,
                            "map": {"identity": mcp.RECORDING_FIXTURE_MAP},
                            "local_player": {"alive": True, "health": {"hp": 40}}})
        state.update(overrides)
        return state

    def test_recording_rejects_split_down_and_wallclock_hold_without_queueing(self):
        started = self.start_fake_running_session()
        session = self.bridge.games.session
        session["capsule_checkpoint"] = {"capsule_name": "safe", "checkpoint_tick": 10}
        for action in ("down", "hold"):
            with mock.patch.object(self.bridge.games, "_send_command") as send:
                with self.assertRaises(mcp.ExecutionError):
                    self.bridge.games.keyboard({"session_id": started["session_id"],
                                                "key": "W", "action": action,
                                                **({"duration_ms": 20} if action == "hold" else {})})
                send.assert_not_called()

    def test_recording_atomic_tap_verifies_both_consumed_ticks_in_one_call(self):
        started = self.start_fake_running_session()
        sid = started["session_id"]
        self.bridge.games.session["capsule_checkpoint"] = {"capsule_name": "safe", "checkpoint_tick": 10}
        state = self.recording_input_state(sid)
        edges = [{"request_id": "tap1", "session_id": sid, "key": "W", "consumed": True,
                  "phase": phase, "tick": tick, "effective_down": down}
                 for phase, tick, down in (("down", 20, True), ("up", 22, False))]
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=[
                state, {"accepted": True, "request_id": "tap1", "phase": "tap_queued"},
                dict(state, keyboard_events=edges)]) as send:
            result = self.bridge.games.keyboard({"session_id": sid, "key": "W", "action": "tap"})
        self.assertTrue(result["consumption_verified"])
        self.assertEqual(result["consumption"]["up_tick"] - result["consumption"]["down_tick"], 2)
        self.assertEqual([call.args[1] for call in send.call_args_list],
                         ["get_automation_state", "key_tap W", "get_automation_state"])

    def test_recording_queue_acceptance_alone_times_out_and_releases(self):
        started = self.start_fake_running_session()
        sid = started["session_id"]
        self.bridge.games.session["capsule_checkpoint"] = {"capsule_name": "safe", "checkpoint_tick": 10}
        state = self.recording_input_state(sid)
        calls = []
        def send(_session, command, wait=True):
            calls.append(command)
            return state if command == "get_automation_state" else {"accepted": True, "request_id": "tap1"}
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=send), \
             mock.patch.object(mcp.time, "monotonic", side_effect=[0.0, 2.0]):
            with self.assertRaises(mcp.ExecutionError) as failure:
                self.bridge.games.keyboard({"session_id": sid, "key": "W", "action": "tap"})
        self.assertEqual(failure.exception.status, "TIMEOUT")
        self.assertEqual(calls[-1], "key_release_all")

    def test_recording_tap_failure_focus_player_and_cancellation_always_release(self):
        started = self.start_fake_running_session()
        sid = started["session_id"]
        self.bridge.games.session["capsule_checkpoint"] = {"capsule_name": "safe", "checkpoint_tick": 10}
        good = self.recording_input_state(sid)
        no_player = json.loads(json.dumps(good))
        no_player["gameplay_state"]["local_player"] = None
        for outcome in (dict(good, game_window_focused=False), no_player,
                        mcp.ExecutionError("TIMEOUT", "pipe timeout"), KeyboardInterrupt()):
            with self.subTest(outcome=type(outcome).__name__):
                calls = []
                def send(_session, command, wait=True):
                    calls.append(command)
                    if command == "key_release_all":
                        return {"accepted": True}
                    if command == "key_tap W":
                        return {"accepted": True, "request_id": "tap1"}
                    if calls.count("get_automation_state") == 1:
                        return good
                    if isinstance(outcome, BaseException):
                        raise outcome
                    return outcome
                with mock.patch.object(self.bridge.games, "_send_command", side_effect=send):
                    with self.assertRaises((mcp.ExecutionError, KeyboardInterrupt)):
                        self.bridge.games.keyboard({"session_id": sid, "key": "W", "action": "tap"})
                self.assertEqual(calls[-1], "key_release_all")

    def test_recording_rejects_628_tick_consumption_span_and_releases(self):
        started = self.start_fake_running_session()
        sid = started["session_id"]
        self.bridge.games.session["capsule_checkpoint"] = {"capsule_name": "safe", "checkpoint_tick": 10}
        state = self.recording_input_state(sid)
        edges = [{"request_id": "tap1", "session_id": sid, "key": "W", "consumed": True,
                  "phase": phase, "tick": tick, "effective_down": down}
                 for phase, tick, down in (("down", 1733, True), ("up", 2361, False))]
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=[
                state, {"accepted": True, "request_id": "tap1"},
                dict(state, keyboard_events=edges), {"accepted": True}]) as send:
            with self.assertRaises(mcp.ExecutionError):
                self.bridge.games.keyboard({"session_id": sid, "key": "W", "action": "tap"})
        self.assertEqual(send.call_args.args[1], "key_release_all")

    def test_capture_rejection_retains_diagnostics_not_replay_ready_capsule(self):
        started = self.start_fake_running_session()
        sid = started["session_id"]
        session = self.bridge.games.session
        session["capsule_checkpoint"] = {"capsule_name": "safe", "checkpoint_tick": 10}
        valid = self.recording_input_state(sid)
        session["last_valid_player_state"] = valid["gameplay_state"]
        lost = json.loads(json.dumps(valid))
        lost["gameplay_state"]["local_player"] = None
        lost["gameplay_state"]["sample_tick"] = 2003
        with mock.patch.object(self.bridge.games, "_send_command", return_value=lost):
            for _ in range(2):
                with self.assertRaises(mcp.ExecutionError):
                    self.bridge.games.capture_bug_capsule({"session_id": sid, "capsule_name": "safe"})
        paths = list(session["evidence_root"].glob("capture-rejection-*/diagnostics.json"))
        self.assertEqual(len(paths), 2)  # Never overwrite an earlier failure.
        diagnostic = json.loads(paths[0].read_text())
        self.assertFalse(diagnostic["replay_ready"])
        self.assertEqual(diagnostic["checkpoint"]["checkpoint_tick"], 10)
        self.assertTrue(diagnostic["last_valid_player_telemetry"]["local_player"]["alive"])
        self.assertEqual(diagnostic["gameplay_state"]["sample_tick"], 2003)
        self.assertFalse((session["root"] / "bug-capsules").exists())

    def test_recording_fixture_is_deterministic_enclosed_and_has_only_player_start(self):
        data = self.bridge.games._recording_fixture_bytes()
        self.assertEqual(data, self.bridge.games._recording_fixture_bytes())
        self.assertEqual(data[:6], b"BARONY")
        width, height = struct.unpack_from("<II", data, 70)
        self.assertEqual((width, height), (32, 32))
        tiles = struct.unpack_from("<" + "i" * (width * height * 3), data, 78)
        for x in range(width):
            for y in range(height):
                floor, wall, ceiling = tiles[(x * height + y) * 3: (x * height + y) * 3 + 3]
                self.assertEqual((floor, ceiling), (4, 4))
                self.assertEqual(wall, 2 if x in (0, 31) or y in (0, 31) else 0)
        offset = 78 + width * height * 12
        self.assertEqual(struct.unpack_from("<Iiii", data, offset), (1, 1, 256, 256))
        self.assertEqual(len(data), offset + 16)
        root = Path(self.tmp.name) / "fixture-only"
        root.mkdir()
        self.bridge.games._prepare_recording_fixture(root)
        path = root / "maps" / mcp.RECORDING_FIXTURE_MAP
        self.assertEqual(path.read_bytes(), data)
        with self.assertRaises(FileExistsError):
            self.bridge.games._prepare_recording_fixture(root)
        self.assertEqual(path.read_bytes(), data)
        self.assertEqual(self.bridge.games._test_level_start_arguments(),
                         ["-map=" + mcp.RECORDING_FIXTURE_MAP, "-quickstart=Barbarian"])

    def test_focus_loss_blocks_without_sending_any_key_command(self):
        sid = "87878787-8787-8787-8787-878787878787"
        self.bridge.games.session = {"session_id": sid, "status": "RUNNING", "process": FakeProcess(),
                                     "held_keys": set(), "io_lock": __import__("threading").Lock()}
        with mock.patch.object(self.bridge.games, "_send_command", return_value={"game_window_focused": False}) as send:
            with self.assertRaises(mcp.ExecutionError) as blocked:
                self.bridge.games.keyboard({"session_id": sid, "key": "W", "action": "tap"})
        self.assertEqual(blocked.exception.status, "BLOCKED")
        send.assert_called_once_with(self.bridge.games.session, "get_automation_state")
        with mock.patch.object(self.bridge.games, "_send_command", return_value={"accepted": True}) as release:
            self.bridge.games.keyboard({"session_id": sid, "key": "W", "action": "up"})
            release.assert_called_once_with(self.bridge.games.session, "key_up W")
        with mock.patch.object(self.bridge.games, "_send_command", return_value={"accepted": True}) as release_all:
            self.bridge.games.release({"session_id": sid})
            release_all.assert_has_calls([
                mock.call(self.bridge.games.session, "key_release_all"),
                mock.call(self.bridge.games.session, "mouse_release_all")])

    def test_stale_or_disagreeing_focus_is_fail_closed_before_key_command(self):
        sid = "88888888-8888-8888-8888-888888888888"
        self.bridge.games.session = {"session_id": sid, "status": "RUNNING",
                                     "process": FakeProcess(), "held_keys": set(),
                                     "io_lock": __import__("threading").Lock()}
        invalid_samples = (
            self.focused_sample(native_foreground_matches_game_window=False),
            self.focused_sample(sdl_keyboard_focus_matches_game_window=False),
            self.focused_sample(focus_state_fresh=False),
            self.focused_sample(focus_sample_age_ms=1001),
            self.focused_sample(focus_sample_age_ms=True),
            self.focused_sample(game_window_id=0),
            self.focused_sample(game_window_id=True),
            self.focused_sample(ui_ready=False),
            self.focused_sample(focus_history=[]),
            self.focused_sample(focus_history=[{"sdl_window_id": 2, "overall_focus": False,
                                                "reason": "SDL_WINDOWEVENT_FOCUS_LOST"}]),
        )
        for sample in invalid_samples:
            with self.subTest(sample=sample), mock.patch.object(
                    self.bridge.games, "_send_command", return_value=sample) as send:
                with self.assertRaises(mcp.ExecutionError) as blocked:
                    self.bridge.games.keyboard({"session_id": sid, "key": "W", "action": "tap"})
                self.assertEqual(blocked.exception.status, "BLOCKED")
                send.assert_called_once_with(self.bridge.games.session, "get_automation_state")

    def test_focus_return_uses_a_fresh_sample_before_key_tap(self):
        sid = "89898989-8989-8989-8989-898989898989"
        self.bridge.games.session = {"session_id": sid, "status": "RUNNING", "process": FakeProcess(),
                                     "held_keys": set(), "io_lock": __import__("threading").Lock()}
        with mock.patch.object(self.bridge.games, "_send_command",
                               side_effect=[{"game_window_focused": False},
                                            self.focused_sample(),
                                            {"accepted": True}]) as send:
            with self.assertRaises(mcp.ExecutionError) as blocked:
                self.bridge.games.keyboard({"session_id": sid, "key": "Escape", "action": "tap"})
            self.assertEqual(blocked.exception.status, "BLOCKED")
            result = self.bridge.games.keyboard({"session_id": sid, "key": "Escape", "action": "tap"})
        self.assertEqual(result["action"], "tap")
        self.assertEqual([call.args[1] for call in send.call_args_list],
                         ["get_automation_state", "get_automation_state", "key_tap Escape"])

    def test_state_returns_fresh_focus_diagnostics_on_each_query(self):
        sid = "90909090-9090-9090-9090-909090909090"
        self.bridge.games.session = {"session_id": sid, "status": "RUNNING"}
        samples = [
            {"accepted": True, "game_window_focused": False, "game_window_id": 2,
             "sdl_keyboard_focus_matches_game_window": False, "sdl_window_input_focus": False,
             "native_foreground_check_available": True,
             "native_foreground_matches_game_window": False, "native_foreground_check_required": True,
             "focus_state_fresh": True, "focus_sample_frame": 41, "ui_ready": True},
            {"accepted": True, "game_window_focused": True, "game_window_id": 2,
             "sdl_keyboard_focus_matches_game_window": True, "sdl_window_input_focus": True,
             "native_foreground_check_available": True,
             "native_foreground_matches_game_window": True, "native_foreground_check_required": True,
             "focus_state_fresh": True, "focus_sample_frame": 42, "ui_ready": True},
        ]
        with mock.patch.object(self.bridge.games, "_snapshot", return_value={"status": "RUNNING"}), \
             mock.patch.object(self.bridge.games, "_send_command", side_effect=samples) as send:
            away = self.bridge.games.state({"session_id": sid})
            returned = self.bridge.games.state({"session_id": sid})
        self.assertFalse(away["telemetry"]["game_window_focused"])
        self.assertTrue(away["telemetry"]["focus_state_fresh"])
        self.assertTrue(returned["telemetry"]["game_window_focused"])
        self.assertEqual(returned["telemetry"]["focus_sample_frame"], 42)
        self.assertIn("native_foreground_matches_game_window", returned["available_fields"])
        self.assertIn("native_foreground_check_required", returned["available_fields"])
        self.assertIn("focus_history", returned["available_fields"])
        self.assertIn("focus_sample_monotonic_ms", returned["available_fields"])
        self.assertEqual(send.call_count, 2)

    def test_command_transport_uses_request_id_correlation(self):
        import queue
        import threading
        process = FakeProcess()
        response = {"control_protocol_version": 1, "type": "response", "request_id": "1",
                    "command": "get_automation_state", "accepted": True}
        session = {"process": process, "io_lock": threading.Lock(), "responses": queue.Queue(),
                   "request_sequence": 0, "startup_stage": "RUNNING"}
        session["responses"].put(response)
        result = self.bridge.games._send_command(session, "get_automation_state")
        self.assertEqual(result["request_id"], "1")
        self.assertEqual(process.stdin.getvalue(), b"@1 get_automation_state\n")

    def test_missing_command_ack_is_a_diagnostic_timeout(self):
        import queue
        import threading
        process = FakeProcess()
        session = {"process": process, "io_lock": threading.Lock(), "responses": queue.Queue(),
                   "request_sequence": 0, "startup_stage": "RUNNING"}
        with mock.patch.object(mcp, "GAME_COMMAND_TIMEOUT_SECONDS", 0.01):
            with self.assertRaises(mcp.ExecutionError) as timeout:
                self.bridge.games._send_command(session, "get_automation_state")
        self.assertEqual(timeout.exception.status, "TIMEOUT")
        self.assertIn("command_sent=true", str(timeout.exception))
        self.assertIn("response_received=false", str(timeout.exception))

    def test_startup_exit_is_not_misreported_as_timeout(self):
        FakeTree.initial_exit = 1
        FakeTree.output = b""
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            self.bridge.games.start({"confirmation": "START GAME SESSION"})
            session = self.wait_for_status("FAILED")
        self.assertEqual(session["process"].poll(), 1)
        self.assertEqual(session["startup_stage"], "FAILED")

    def test_process_exit_after_ui_ready_is_reported_as_exited(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            self.bridge.games.start({"confirmation": "START GAME SESSION"})
            session = self.wait_for_status("RUNNING")
            FakeTree.last.process.returncode = 0
            session["watchdog"].join(timeout=1)
        self.assertEqual(session["status"], "EXITED")
        self.assertEqual(session["startup_stage"], "STOPPED")
        self.assertEqual(session["exit_code"], 0)

    def test_status_snapshot_classifies_exit_after_ui_ready(self):
        process = FakeProcess()
        process.returncode = 0
        self.bridge.games.session = {
            "session_id": "session-exited-after-ready", "status": "RUNNING",
            "startup_stage": "UI_READY", "process": process,
            "exit_code": None, "started_at": 1.0, "startup_diagnostics": [],
            "startup_deadline": None, "held_keys": set(), "evidence_id": "root0/mcp-game/test",
        }
        snapshot = self.bridge.games._snapshot()
        self.assertEqual(snapshot["status"], "EXITED")
        self.assertEqual(snapshot["startup_stage"], "STOPPED")
        self.assertEqual(snapshot["exit_code"], 0)

    def test_slow_readiness_is_accepted_before_deadline(self):
        event = __import__("threading").Event()
        session = {"readiness": event, "process": FakeProcess()}
        def signal_later():
            mcp.time.sleep(0.03)
            event.set()
        worker = __import__("threading").Thread(target=signal_later)
        worker.start()
        self.assertTrue(self.bridge.games._wait_for_ui_ready(session, 0.5))
        worker.join(timeout=1)

    def test_start_response_is_prompt_and_mcp_status_state_work_while_initializing(self):
        import threading
        gate = threading.Event()
        server = mcp.Server(self.bridge)
        server.dispatch({"jsonrpc": "2.0", "id": "init", "method": "initialize",
                         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "async-session-test", "version": "1"}}})
        server.dispatch({"jsonrpc": "2.0", "method": "notifications/initialized"})
        original = self.bridge.games._read_output
        with mock.patch.object(mcp, "ProcessTree", FakeTree), \
             mock.patch.object(self.bridge.games, "_read_output", side_effect=lambda session: (gate.wait(), original(session))):
            started_at = mcp.time.monotonic()
            started = server.dispatch({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                       "params": {"name": "automatia_start_game_session", "arguments":
                                                  {"confirmation": "START GAME SESSION"}}})["result"]["structuredContent"]
            self.assertLess(mcp.time.monotonic() - started_at, 0.5)
            self.assertEqual(started["status"], "INITIALIZING")
            sid = started["session_id"]
            status = server.dispatch({"jsonrpc": "2.0", "id": 2, "method": "tools/call",
                                      "params": {"name": "automatia_status", "arguments": {}}})
            game_status = status["result"]["structuredContent"]["game_control"]["session"]
            self.assertEqual(game_status["session_id"], sid)
            self.assertTrue(game_status["process_alive"])
            self.assertFalse(game_status["command_processor_ready"])
            state = server.dispatch({"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                                     "params": {"name": "automatia_get_game_state", "arguments": {"session_id": sid}}})
            self.assertFalse(state["result"]["isError"])
            state_value = state["result"]["structuredContent"]
            self.assertFalse(state_value["command_sent"])
            self.assertIsNone(state_value["telemetry"])
            gate.set()
            self.wait_for_status("RUNNING")
            stopped = server.dispatch({"jsonrpc": "2.0", "id": 4, "method": "tools/call",
                                       "params": {"name": "automatia_stop_game_session", "arguments": {"session_id": sid}}})
            self.assertEqual(stopped["result"]["structuredContent"]["status"], "STOPPED")
            self.assertTrue(FakeTree.last.terminated)
            gate.set()

    def test_slow_startup_transitions_to_ready_without_blocking_status(self):
        import threading
        gate = threading.Event()
        original = self.bridge.games._read_output
        with mock.patch.object(mcp, "ProcessTree", FakeTree), \
             mock.patch.object(self.bridge.games, "_read_output", side_effect=lambda session: (gate.wait(), original(session))):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION"})
            self.assertEqual(started["status"], "INITIALIZING")
            self.assertEqual(self.bridge.games._snapshot()["status"], "INITIALIZING")
            gate.set()
            self.wait_for_status("RUNNING")
            self.assertTrue(self.bridge.games.session["readiness"].is_set())
            self.bridge.games.stop({"session_id": started["session_id"]})

    def test_stop_during_startup_terminates_owned_process(self):
        import threading
        gate = threading.Event()
        FakeTree.output = b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"INITIALIZING"}\n'
        original = self.bridge.games._read_output
        with mock.patch.object(mcp, "ProcessTree", FakeTree), \
             mock.patch.object(self.bridge.games, "_read_output", side_effect=lambda session: (gate.wait(), original(session))):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION"})
            gate.set()
            self.bridge.games.session["reader"].join(timeout=1)
            self.assertEqual(self.bridge.games.session["status"], "INITIALIZING")
            result = self.bridge.games.stop({"session_id": started["session_id"]})
        self.assertEqual(result["status"], "STOPPED")
        self.assertTrue(FakeTree.last.terminated)
        self.assertIsNotNone(FakeTree.last.process.poll())
        self.assertEqual(FakeTree.last.terminate_calls, 1)
        self.assertIsNone(self.bridge.games._snapshot()["startup_deadline_remaining_seconds"])

    def test_manual_stop_after_ready_releases_input_and_terminates_once(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION"})
            session = self.wait_for_status("RUNNING")
            session["held_keys"].add("W")
            session["held_mouse_buttons"].add("right")
            with mock.patch.object(self.bridge.games, "_send_command", return_value={"accepted": True}) as send:
                result = self.bridge.games.stop({"session_id": started["session_id"]})
            self.assertEqual(result["status"], "STOPPED")
            self.assertEqual(result["held_keys"], [])
            self.assertEqual(result["held_mouse_buttons"], [])
            self.assertIsNone(result["active_session_deadline_remaining_seconds"])
            send.assert_has_calls([
                mock.call(session, "key_release_all", wait=False),
                mock.call(session, "mouse_release_all", wait=False)])
            self.assertEqual(FakeTree.last.terminate_calls, 1)
            self.bridge.games._cleanup(session, terminate=True)
            self.assertEqual(FakeTree.last.terminate_calls, 1)

    def test_owned_process_can_be_stopped_after_stopped_ack(self):
        FakeTree.output = (b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness",'
                           b'"stage":"STOPPED"}\n')
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION"})
            self.wait_for_status("EXITED")
            state = self.bridge.games.state({"session_id": started["session_id"]})
            self.assertEqual(state["status"], "EXITED")
            result = self.bridge.games.stop({"session_id": started["session_id"]})
        self.assertEqual(result["status"], "EXITED")
        self.assertTrue(FakeTree.last.terminated)

    def test_watchdog_terminates_process_that_outlives_stopped_ack(self):
        FakeTree.output = (b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness",'
                           b'"stage":"STOPPED"}\n')
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            self.bridge.games.start({"confirmation": "START GAME SESSION"})
            session = self.wait_for_status("EXITED")
            session["stopped_at"] = mcp.time.monotonic() - mcp.GAME_STOPPED_EXIT_GRACE_SECONDS - 1
            session["watchdog"].join(timeout=1)
        self.assertTrue(FakeTree.last.terminated)
        self.assertIn("process remained alive after STOPPED", " ".join(session["startup_diagnostics"]))

    def test_game_input_is_not_sent_before_ui_ready(self):
        import threading
        gate = threading.Event()
        FakeTree.output = b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"INITIALIZING"}\n'
        original = self.bridge.games._read_output
        with mock.patch.object(mcp, "ProcessTree", FakeTree), \
             mock.patch.object(self.bridge.games, "_read_output", side_effect=lambda session: (gate.wait(), original(session))):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION"})
            process = self.bridge.games.session["process"]
            gate.set()
            self.bridge.games.session["reader"].join(timeout=1)
            with self.assertRaises(mcp.ExecutionError) as blocked:
                self.bridge.games.keyboard({"session_id": started["session_id"], "key": "Down", "action": "tap"})
            self.assertEqual(blocked.exception.status, "BLOCKED")
            self.assertEqual(process.stdin.getvalue(), b"")
            self.bridge.games.stop({"session_id": started["session_id"]})

    def test_server_disconnect_cleans_up_initializing_game(self):
        FakeTree.output = b'AUTOMATIA_UI {"control_protocol_version":1,"type":"readiness","stage":"INITIALIZING"}\n'
        server = mcp.Server(self.bridge)
        messages = [
            {"jsonrpc": "2.0", "id": "init", "method": "initialize",
             "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                        "clientInfo": {"name": "disconnect-test", "version": "1"}}},
            {"jsonrpc": "2.0", "method": "notifications/initialized"},
            {"jsonrpc": "2.0", "id": 1, "method": "tools/call",
             "params": {"name": "automatia_start_game_session", "arguments":
                        {"confirmation": "START GAME SESSION"}}},
        ]
        source = io.BytesIO("".join(mcp.dumps(item) + "\n" for item in messages).encode())
        target = io.BytesIO()
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            server.serve(source, target)
        response = next(json.loads(line) for line in target.getvalue().splitlines()
                        if json.loads(line).get("id") == 1)
        self.assertEqual(response["result"]["structuredContent"]["status"], "INITIALIZING")
        self.assertEqual(self.bridge.games.session["status"], "STOPPED")
        self.assertTrue(FakeTree.last.terminated)
        self.assertEqual(FakeTree.last.process.stdin.getvalue(), b"")

    def test_game_session_blocks_when_trusted_data_root_lacks_language_asset(self):
        invalid_data = self.repo / "missing-data"
        bridge = mcp.Bridge(self.repo, game_control_enabled=True,
                            developer_authorized_game_control=True,
                            data_dir=invalid_data)
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            with self.assertRaises(mcp.ExecutionError) as rejected:
                bridge.games.start({"confirmation": "START GAME SESSION"})
        self.assertEqual(rejected.exception.status, "BLOCKED")
        self.assertIsNone(FakeTree.last_command)

    def test_session_identity_and_keyboard_key_allowlist(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION"})
            self.wait_for_status("RUNNING")
            with self.assertRaises(mcp.ExecutionError):
                self.bridge.games.state({"session_id": "00000000-0000-0000-0000-000000000000"})
            with mock.patch.object(self.bridge.games, "_send_command", return_value=self.focused_sample()) as send:
                down = self.bridge.games.keyboard({"session_id": started["session_id"], "key": "W", "action": "down"})
                self.assertEqual(down["action"], "down")
                self.assertIn("W", self.bridge.games.session["held_keys"])
                self.bridge.games.release({"session_id": started["session_id"]})
                send.assert_has_calls([
                    mock.call(self.bridge.games.session, "key_release_all"),
                    mock.call(self.bridge.games.session, "mouse_release_all")])
            with self.assertRaises(mcp.ToolError):
                self.bridge.games.keyboard({"session_id": started["session_id"], "key": "F12", "action": "tap"})
            self.bridge.games.shutdown()

    def test_all_game_tools_work_through_json_rpc_with_mocked_process(self):
        server = mcp.Server(self.bridge)
        server.dispatch({"jsonrpc": "2.0", "id": "init", "method": "initialize",
                         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "game-tools", "version": "1"}}})
        server.dispatch({"jsonrpc": "2.0", "method": "notifications/initialized"})
        def call(identifier, name, arguments):
            result = server.dispatch({"jsonrpc": "2.0", "id": identifier, "method": "tools/call",
                                      "params": {"name": name, "arguments": arguments}})["result"]
            self.assertFalse(result["isError"], result)
            return result["structuredContent"]
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = call(1, "automatia_start_game_session", {"confirmation": "START GAME SESSION"})
            sid = started["session_id"]
            self.wait_for_status("RUNNING")
            telemetry = self.focused_sample(command="get_automation_state", focus_sample_frame=12,
                                            ui_state={"screen": "TITLE_SCREEN"})
            with mock.patch.object(self.bridge.games, "_send_command", return_value=telemetry):
                state = call(2, "automatia_get_game_state", {"session_id": sid})
            self.assertTrue(state["telemetry"]["game_window_focused"])
            self.assertTrue(state["telemetry"]["native_foreground_matches_game_window"])
            self.assertTrue(state["telemetry"]["focus_state_fresh"])
            evidence = self.bridge.games.session["evidence_root"]
            def capture(_session, command, wait=True):
                self.assertEqual(command, "capture_evidence")
                shot_dir = evidence / "run-001" / "screenshots"
                shot_dir.mkdir(parents=True)
                (shot_dir / "tick_2_computer_use.png").write_bytes(b"png")
                return {"command": "capture_evidence", "accepted": True}
            with mock.patch.object(self.bridge.games, "_send_command", side_effect=capture):
                shot_response = server.dispatch({"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                                                 "params": {"name": "automatia_capture_screen", "arguments":
                                                            {"session_id": sid}}})["result"]
                self.assertFalse(shot_response["isError"], shot_response)
                shot = shot_response["structuredContent"]
            self.assertTrue(shot["artifact_id"].endswith("tick_2_computer_use.png"))
            image = next(block for block in shot_response["content"] if block["type"] == "image")
            self.assertEqual(base64.b64decode(image["data"]), b"png")
            self.assertEqual(shot["image_content"], "included")
            with mock.patch.object(self.bridge.games, "_send_command", return_value=self.focused_sample()) as send:
                call(4, "automatia_send_keyboard_input", {"session_id": sid, "key": "W", "action": "tap"})
                call(5, "automatia_release_input", {"session_id": sid})
                mouse = call(6, "automatia_send_mouse_input", {
                    "session_id": sid, "action": "move", "x": 10, "y": 20})
                self.assertTrue(any(args[0][1] == "key_tap W" for args in send.call_args_list))
                self.assertEqual((mouse["x_window_logical"], mouse["y_window_logical"]), (10, 20))
                stopped = call(7, "automatia_stop_game_session", {"session_id": sid})
            self.assertEqual(stopped["status"], "STOPPED")

    def test_bounded_hold_releases_key_even_on_error(self):
        session_id = "11111111-1111-1111-1111-111111111111"
        process = FakeProcess()
        session = {"session_id": session_id, "status": "RUNNING", "process": process, "held_keys": set()}
        self.bridge.games.session = session
        calls = []
        def send(_session, command, wait=True):
            calls.append(command)
            return self.focused_sample()
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=send), mock.patch.object(mcp.time, "sleep"):
            result = self.bridge.games.keyboard({"session_id": session_id, "key": "Space", "action": "hold", "duration_ms": 300})
        self.assertEqual(result["duration_ms"], 300)
        self.assertEqual(calls, ["get_automation_state", "key_down Space", "key_up Space"])
        self.assertNotIn("Space", session["held_keys"])

    def test_hold_duration_and_unknown_arguments_are_rejected(self):
        bad_schema_arguments = (
            {"session_id": "1" * 36, "key": "F12", "action": "tap"},
            {"session_id": "1" * 36, "key": "W", "action": "hold", "duration_ms": 1501},
            {"session_id": "1" * 36, "key": "W", "action": "sideways"},
            {"session_id": "1" * 36, "key": "W", "action": "down", "command": "dir"},
        )
        for arguments in bad_schema_arguments:
            with self.subTest(arguments=arguments), self.assertRaises(mcp.ToolError):
                mcp.validate_arguments("automatia_send_keyboard_input", arguments)
        sid = "44444444-4444-4444-4444-444444444444"
        self.bridge.games.session = {"session_id": sid, "status": "RUNNING", "process": FakeProcess(), "held_keys": set()}
        for arguments in (
            {"session_id": sid, "key": "W", "action": "hold"},
            {"session_id": sid, "key": "W", "action": "tap", "duration_ms": 10},
        ):
            with self.subTest(arguments=arguments), self.assertRaises(mcp.ToolError):
                self.bridge.games.keyboard(arguments)

    def test_state_reports_unavailable_gameplay_telemetry_without_inventing_values(self):
        sid = "22222222-2222-2222-2222-222222222222"
        self.bridge.games.session = {"session_id": sid, "status": "RUNNING", "process": FakeProcess(),
                                     "held_keys": set(), "evidence_id": "root0/test", "last_state": None}
        response = {"command": "get_automation_state", "accepted": True,
                    "ui_state": {"context": "GAME"}, "keyboard": {"held": []}, "enabled": True}
        with mock.patch.object(self.bridge.games, "_send_command", return_value=response):
            result = self.bridge.games.state({"session_id": sid})
        self.assertEqual(result["telemetry"], response)
        self.assertIn("map_identity", result["unavailable_fields"])
        self.assertNotIn("player_position", result["telemetry"])

    def test_large_screenshot_over_48k_is_returned_as_bounded_mcp_image_over_stdio(self):
        server = mcp.Server(self.bridge)
        sid = "66666666-6666-6666-6666-666666666666"
        image_bytes = self.make_test_png()
        self.assertGreater(len(image_bytes), 48 * 1024)
        self.assertLessEqual(len(image_bytes), mcp.MAX_GAME_IMAGE_BYTES)
        evidence_root = self.repo / "automatia-tests/results/mcp-game" / sid / "evidence"
        evidence_root.mkdir(parents=True)
        self.bridge.games.session = {
            "session_id": sid, "status": "RUNNING", "process": FakeProcess(),
            "held_keys": set(), "evidence_id": "root0/mcp-game/" + sid,
            "evidence_root": evidence_root,
        }

        def capture(_session, command, wait=True):
            if command == "capture_evidence":
                shots = evidence_root / "run-large" / "screenshots"
                shots.mkdir(parents=True)
                (shots / "tick_7_computer_use.png").write_bytes(image_bytes)
            return {"command": command.split(" ", 1)[0], "accepted": True}

        messages = [
            {"jsonrpc": "2.0", "id": "init", "method": "initialize",
             "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                        "clientInfo": {"name": "large-image-test", "version": "1"}}},
            {"jsonrpc": "2.0", "method": "notifications/initialized"},
            {"jsonrpc": "2.0", "id": 1, "method": "tools/call",
             "params": {"name": "automatia_capture_screen", "arguments": {"session_id": sid}}},
        ]
        source = "".join(mcp.dumps(message) + "\n" for message in messages).encode("utf-8")
        target = io.BytesIO()
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=capture):
            with mock.patch.object(self.bridge.games, "shutdown"):
                with mock.patch.object(self.bridge.jobs, "shutdown"):
                    server.serve(io.BytesIO(source), target)
        output = target.getvalue()
        self.assertLessEqual(len(output), mcp.MAX_IMAGE_RESPONSE)
        responses = [json.loads(line) for line in output.splitlines()]
        response = next(item for item in responses if item.get("id") == 1)["result"]
        self.assertFalse(response["isError"])
        image = next(block for block in response["content"] if block["type"] == "image")
        self.assertEqual(base64.b64decode(image["data"]), image_bytes)
        self.assertEqual(response["structuredContent"]["image_content"], "included")

        def capture_oversized(_session, command, wait=True):
            if command == "capture_evidence":
                shots = evidence_root / "run-large" / "screenshots"
                (shots / "tick_8_computer_use.png").write_bytes(
                    b"\\x89PNG\\r\\n\\x1a\\n" + b"x" * mcp.MAX_GAME_IMAGE_BYTES)
            return {"command": command.split(" ", 1)[0], "accepted": True}

        with mock.patch.object(self.bridge.games, "_send_command", side_effect=capture_oversized):
            oversized = server.dispatch({"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                                         "params": {"name": "automatia_capture_screen", "arguments":
                                                    {"session_id": sid}}})["result"]
        self.assertFalse(oversized["isError"])
        self.assertEqual(oversized["structuredContent"]["image_content"], "not_returned")
        self.assertFalse(any(block["type"] == "image" for block in oversized["content"]))

    def test_capture_returns_only_a_real_new_evidence_file(self):
        sid = "33333333-3333-3333-3333-333333333333"
        evidence = self.repo / "automatia-tests/results/mcp-game" / sid / "evidence"
        evidence.mkdir(parents=True)
        self.bridge.games.session = {"session_id": sid, "status": "RUNNING", "process": FakeProcess(),
                                     "held_keys": set(), "evidence_id": "root0/mcp-game/" + sid,
                                     "evidence_root": evidence}
        def capture(*args, **kwargs):
            shots = evidence / "run-001" / "screenshots"
            shots.mkdir(parents=True)
            (shots / "tick_10_computer_use.png").write_bytes(b"PNG")
            return {"accepted": True}
        with mock.patch.object(self.bridge.games, "_send_command", side_effect=capture):
            result = self.bridge.games.capture({"session_id": sid})
        self.assertTrue(result["captured"])
        self.assertTrue(result["artifact_id"].endswith("/evidence/run-001/screenshots/tick_10_computer_use.png"))
        self.assertEqual(result["size_bytes"], 3)

    def test_stop_and_disconnect_release_owned_process_tree(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION"})
            with mock.patch.object(self.bridge.games, "_send_command", return_value={"accepted": True}):
                stopped = self.bridge.games.stop({"session_id": started["session_id"]})
            self.assertEqual(stopped["status"], "STOPPED")
            self.assertTrue(FakeTree.last.terminated)

    def test_timeout_terminates_only_owned_process_and_clears_keys(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.bridge.games.start({"confirmation": "START GAME SESSION", "timeout_seconds": 60})
            self.wait_for_status("RUNNING")
            session = self.bridge.games.session
            session["held_keys"].add("W")
            session["held_mouse_buttons"].add("left")
            session["active_session_deadline"] = 0
            with mock.patch.object(self.bridge.games, "_send_command", return_value={"queued": True}) as send:
                self.bridge.games._watchdog(session)
            session["watchdog"].join(timeout=2)
            self.assertFalse(session["watchdog"].is_alive())
            self.assertEqual(session["status"], "TIMEOUT")
            self.assertEqual(session["held_keys"], set())
            self.assertEqual(session["held_mouse_buttons"], set())
            self.assertTrue(FakeTree.last.terminated)
            self.assertEqual(FakeTree.last.terminate_calls, 1)
            self.assertIsNone(self.bridge.games._snapshot()["active_session_deadline_remaining_seconds"])
            send.assert_has_calls([
                mock.call(session, "key_release_all", wait=False),
                mock.call(session, "mouse_release_all", wait=False)])
            self.assertIn("active-session deadline expired", " ".join(session["startup_diagnostics"]))
            self.assertEqual(self.bridge.games._snapshot()["session_id"], started["session_id"])
            self.bridge.games._cleanup(session, terminate=True)
            self.assertEqual(FakeTree.last.terminate_calls, 1)

    def test_mcp_action_error_attempts_release_of_session_owned_keys(self):
        sid = "55555555-5555-5555-5555-555555555555"
        session = {"session_id": sid, "status": "RUNNING", "process": FakeProcess(),
                   "held_keys": {"W"}, "held_mouse_buttons": {"left"},
                   "evidence_id": "root0/mcp-game/test", "started_at": 0}
        self.bridge.games.session = session
        server = mcp.Server(self.bridge)
        server.dispatch({"jsonrpc": "2.0", "id": "init", "method": "initialize",
                         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "game-test", "version": "1"}}})
        server.dispatch({"jsonrpc": "2.0", "method": "notifications/initialized"})
        with mock.patch.object(self.bridge.games, "_send_command", return_value={"queued": True}) as send:
            result = server.dispatch({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                      "params": {"name": "automatia_send_keyboard_input", "arguments":
                                                 {"session_id": sid, "key": "W", "action": "invalid"}}})
        self.assertTrue(result["result"]["isError"])
        send.assert_has_calls([
            mock.call(session, "key_release_all", wait=False),
            mock.call(session, "mouse_release_all", wait=False)])
        self.assertEqual(session["held_keys"], set())

    def test_start_confirmation_and_configured_build_traversal_are_rejected(self):
        with self.assertRaises(mcp.ExecutionError):
            self.bridge.games.start({"confirmation": "start it"})
        with self.assertRaises(mcp.ToolError):
            mcp.Bridge(self.repo, build_dir="../outside", game_control_enabled=True,
                       developer_authorized_game_control=True)


if __name__ == "__main__":
    unittest.main(verbosity=2)
