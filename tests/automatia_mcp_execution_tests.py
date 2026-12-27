#!/usr/bin/env python3
"""Mocked Phase 2B bridge lifecycle tests. Never starts the real runner/game."""
from __future__ import annotations

import importlib.util
import io
import json
import tempfile
from pathlib import Path
import sys
import threading
import time
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("automatia_mcp_execution", ROOT / "tools/automatia_mcp.py")
mcp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mcp)


class FakeProcess:
    def __init__(self, return_code=0, wait_for_terminate=False):
        self.return_code = None if wait_for_terminate else return_code
        self.wait_for_terminate = wait_for_terminate

    def poll(self):
        return self.return_code

    def wait(self, timeout=None):
        self.return_code = 1
        return self.return_code


class FakeTree:
    next_status = "PASS"
    next_exit = 0
    wait_for_terminate = False
    last_command = None
    last_kwargs = None

    def __init__(self):
        self.process = None

    def spawn(self, command, **kwargs):
        type(self).last_command = list(command)
        type(self).last_kwargs = dict(kwargs)
        root = Path(command[command.index("--results-root") + 1])
        suite_root = root / "suite-playable-z-mock"
        suite_root.mkdir()
        result = {"suite_result_version": 1, "suite": "playable-z", "status": self.next_status,
                  "exit_code": self.next_exit, "counts": {"pass": int(self.next_status == "PASS"), "fail": int(self.next_status == "FAIL")},
                  "tests": []}
        (suite_root / "suite_result.json").write_text(json.dumps(result), encoding="utf-8")
        stdout = kwargs["stdout"]
        stdout.write(f"suite playable-z: {self.next_status} ({suite_root})\n".encode())
        stdout.flush()
        self.process = FakeProcess(self.next_exit, self.wait_for_terminate)
        return self.process

    def terminate(self, process):
        process.return_code = -1

    def close(self):
        pass


class FakeInputPipe:
    def write(self, data):
        return len(data)

    def flush(self):
        pass

    def close(self):
        pass


class FakeGameProcess:
    def __init__(self):
        self.return_code = None
        self.stdin = FakeInputPipe()
        self.stdout = io.BytesIO()
        self.pid = 43210

    def poll(self):
        return self.return_code


class FakeGameTree:
    last_command = None
    last_kwargs = None
    process = None
    spawn_count = 0

    def __init__(self):
        pass

    def spawn(self, command, **kwargs):
        type(self).spawn_count += 1
        type(self).last_command = list(command)
        type(self).last_kwargs = dict(kwargs)
        type(self).process = FakeGameProcess()
        return type(self).process

    def terminate(self, process):
        process.return_code = -1

    def close(self):
        pass


class ExecutionLifecycle(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="automatia-mcp-execution-")
        self.addCleanup(self.temporary.cleanup)
        self.repo = Path(self.temporary.name) / "repo"
        (self.repo / "tools").mkdir(parents=True)
        (self.repo / "tools/automatia_test.py").touch()
        self.build_dir = self.repo / "build-test"
        executable = self.build_dir / "Release" / ("barony.exe" if mcp.os.name == "nt" else "barony")
        executable.parent.mkdir(parents=True)
        executable.touch()
        self.data_dir = Path(self.temporary.name) / "licensed-data"
        (self.data_dir / "lang").mkdir(parents=True)
        (self.data_dir / "lang/en.txt").write_text("fixture", encoding="utf-8")
        definitions = self.repo / "automatia-tests/definitions"
        suites = self.repo / "automatia-tests/suites"
        definitions.mkdir(parents=True)
        suites.mkdir(parents=True)
        definition = {"automatia_test_version": 1, "name": "fixture", "type": "automation",
                      "classification": "HEADLESS", "executable": "fake.exe", "timeout_seconds": 3}
        (definitions / "fixture.json").write_text(json.dumps(definition), encoding="utf-8")
        suite = {"automatia_suite_version": 1, "name": "playable-z", "tests": ["fixture"]}
        (suites / "playable-z.json").write_text(json.dumps(suite), encoding="utf-8")
        self.results = self.repo / "automatia-tests/results"
        self.bridge = mcp.Bridge(self.repo, execution_enabled=True, developer_authorized=True)
        self.game_bridge = mcp.Bridge(
            self.repo, game_control_enabled=True,
            developer_authorized_game_control=True,
            build_dir="build-test", data_dir=self.data_dir)
        FakeTree.next_status = "PASS"
        FakeTree.next_exit = 0
        FakeTree.wait_for_terminate = False
        FakeTree.last_command = None
        FakeTree.last_kwargs = None

    def start(self, timeout=10):
        return self.bridge.jobs.start({"suite": "playable-z", "confirmation": "RUN playable-z", "timeout_seconds": timeout})

    def finish(self, started):
        job = self.bridge.jobs.jobs[started["job_id"]]
        worker = job["worker"]
        if worker:
            worker.join(timeout=3)
        self.assertFalse(worker and worker.is_alive(), "mock job should finish")
        return self.bridge.jobs.get(started["job_id"])

    def test_both_startup_gates_and_confirmation_are_required(self):
        disabled = mcp.Bridge(self.repo)
        with self.assertRaises(mcp.ExecutionError) as blocked:
            disabled.jobs.start({"suite": "playable-z", "confirmation": "RUN playable-z"})
        self.assertEqual(blocked.exception.status, "BLOCKED")
        with self.assertRaises(mcp.ExecutionError):
            self.bridge.jobs.start({"suite": "playable-z", "confirmation": "yes"})
        with self.assertRaises(mcp.ExecutionError):
            self.bridge.jobs.start({"suite": "not-a-suite", "confirmation": "RUN not-a-suite"})
        server = mcp.Server(disabled)
        server.dispatch({"jsonrpc": "2.0", "id": "init", "method": "initialize",
                         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "test", "version": "1"}}})
        server.dispatch({"jsonrpc": "2.0", "method": "notifications/initialized"})
        response = server.dispatch({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                    "params": {"name": "automatia_run_test", "arguments":
                                               {"suite": "playable-z", "confirmation": "RUN playable-z"}}})
        self.assertTrue(response["result"]["isError"])
        self.assertEqual(response["result"]["structuredContent"]["error"]["status"], "BLOCKED")

    def test_mocked_success_and_evidence(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            result = self.finish(self.start())
        self.assertEqual(result["status"], "PASS")
        self.assertEqual(result["runner_status"], "PASS")
        self.assertEqual(len(result["evidence"]), 3)
        self.assertTrue((self.results / "suite-playable-z-mock/suite_result.json").is_file())

    def test_mocked_failure_status(self):
        FakeTree.next_status, FakeTree.next_exit = "FAIL", 1
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            result = self.finish(self.start())
        self.assertEqual(result["status"], "FAIL")

    def test_mocked_crash_status_is_not_collapsed_to_fail(self):
        FakeTree.next_status, FakeTree.next_exit = "CRASH", 3
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            result = self.finish(self.start())
        self.assertEqual(result["status"], "CRASH")
        self.assertEqual(result["runner_status"], "CRASH")

    def test_runner_command_records_catalog_suite_repo_build_and_config(self):
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            result = self.finish(self.start())
        command = FakeTree.last_command
        self.assertEqual(Path(command[command.index("suite") - 1]), self.repo / "tools/automatia_test.py")
        self.assertEqual(command[command.index("suite") + 1], "playable-z")
        self.assertEqual(Path(command[command.index("--repo-root") + 1]), self.repo)
        self.assertEqual(Path(command[command.index("--build-dir") + 1]), self.repo / "build-codex-master")
        self.assertEqual(command[command.index("--config") + 1], "Release")
        self.assertEqual(Path(FakeTree.last_kwargs["cwd"]), self.repo)
        self.assertEqual(result["status"], "PASS")

    def test_mocked_timeout_terminates_owned_process_tree(self):
        FakeTree.wait_for_terminate = True
        calls = iter((0.0, 20.0))
        with mock.patch.object(mcp, "ProcessTree", FakeTree), mock.patch.object(mcp.time, "monotonic", side_effect=lambda: next(calls)):
            result = self.finish(self.start(timeout=1))
        self.assertEqual(result["status"], "TIMEOUT")
        self.assertIn("deadline", result["error"])

    def test_mocked_cancel_and_unknown_job(self):
        FakeTree.wait_for_terminate = True
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.start()
            job = self.bridge.jobs.jobs[started["job_id"]]
            job["cancel"].set()
            result = self.finish(started)
        self.assertEqual(result["status"], "CANCELLED")
        self.assertEqual(self.bridge.jobs.get("00000000-0000-0000-0000-000000000000")["status"], "NOT RUN")

    def test_test_level_start_uses_fixed_quickstart_and_fresh_owned_working_directory(self):
        FakeGameTree.last_command = None
        FakeGameTree.spawn_count = 0
        profile = Path(self.temporary.name) / "existing-user-profile"
        profile.mkdir()
        sentinel = profile / "savegame.dat"
        sentinel.write_bytes(b"existing-user-save-must-not-change")
        sentinel_before = sentinel.read_bytes()
        with mock.patch.object(mcp, "ProcessTree", FakeGameTree):
            started = self.game_bridge.games.start({
                "confirmation": "START ISOLATED SINGLE-PLAYER TEST LEVEL",
                "startup_profile": "isolated_test_level",
                "startup_timeout_seconds": 120,
                "active_session_timeout_seconds": 300})
            command = FakeGameTree.last_command
            working = Path(FakeGameTree.last_kwargs["cwd"])
            self.assertEqual(Path(started["working_directory"]), working)
            self.assertTrue(working.is_relative_to(self.results / "mcp-game"))
            self.assertEqual(command[-2:], ["-map=" + mcp.RECORDING_FIXTURE_MAP, "-quickstart=Barbarian"])
            self.assertEqual((working / "maps" / mcp.RECORDING_FIXTURE_MAP).read_bytes(),
                             mcp.GameSessions._recording_fixture_bytes())
            self.assertFalse(any(arg.lower() in {"--lan", "--headless"} for arg in command))
            self.assertEqual(FakeGameTree.spawn_count, 1)
            self.assertNotEqual(working, profile)
            self.assertEqual(sentinel.read_bytes(), sentinel_before)
            stopped = self.game_bridge.games.stop({"session_id": started["session_id"]})
            self.assertEqual(stopped["status"], "STOPPED")
        self.assertEqual(FakeGameTree.spawn_count, 1)

    def test_unknown_internal_startup_profile_is_rejected_before_launch(self):
        FakeGameTree.spawn_count = 0
        with mock.patch.object(mcp, "ProcessTree", FakeGameTree):
            with self.assertRaises(mcp.ExecutionError) as blocked:
                self.game_bridge.games.start({"confirmation": "START GAME SESSION",
                                              "startup_profile": "arbitrary-profile"})
        self.assertEqual(blocked.exception.status, "BLOCKED")
        self.assertEqual(FakeGameTree.spawn_count, 0)

    @staticmethod
    def _focused_menu_state():
        return {"ui_ready": True, "focus_state_fresh": True, "focus_sample_age_ms": 5,
                "game_window_focused": True, "sdl_keyboard_focus_matches_game_window": True,
                "sdl_window_input_focus": True, "native_foreground_check_required": False,
                "game_window_id": 1, "focus_history": [{"overall_focus": True, "sdl_window_id": 1}],
                "ui_state": {"context": "MENU", "menu": "STORY"}}

    def test_story_skip_requires_owned_fresh_focus_and_verifies_result(self):
        games = self.game_bridge.games
        session = {"session_id": "owned-session", "status": "RUNNING"}
        runtime_result = {"accepted": True, "skipped": True, "story_intro_active": False,
                          "ui_state": {"context": "MENU", "menu": "MAIN_MENU"}}
        with (mock.patch.object(games, "_owned", return_value=session),
              mock.patch.object(games, "_send_command", side_effect=(self._focused_menu_state(), runtime_result)) as send):
            result = games.skip_story_intro({"session_id": "owned-session"})
        self.assertEqual(result["status"], "SKIPPED")
        self.assertEqual(result["ui_state"]["menu"], "MAIN_MENU")
        self.assertEqual([call.args[1] for call in send.call_args_list],
                         ["get_automation_state", "skip_story_intro"])

    def test_story_not_active_is_reported_without_claiming_skip(self):
        games = self.game_bridge.games
        session = {"session_id": "owned-session", "status": "RUNNING"}
        runtime_result = {"accepted": True, "skipped": False, "story_intro_active": False,
                          "ui_state": {"context": "MENU", "menu": "MAIN_MENU"}}
        with (mock.patch.object(games, "_owned", return_value=session),
              mock.patch.object(games, "_send_command", side_effect=(self._focused_menu_state(), runtime_result))):
            result = games.skip_story_intro({"session_id": "owned-session"})
        self.assertEqual(result["status"], "NOT_ACTIVE")
        self.assertFalse(result["skipped"])

    def test_story_transition_failure_or_non_menu_result_is_rejected(self):
        games = self.game_bridge.games
        session = {"session_id": "owned-session", "status": "RUNNING"}
        for runtime_result in (
            {"accepted": True, "skipped": False, "story_intro_active": True,
             "ui_state": {"context": "MENU", "menu": "STORY"}},
            {"accepted": True, "skipped": True, "story_intro_active": False,
             "ui_state": {"context": "GAME"}},
        ):
            with (mock.patch.object(games, "_owned", return_value=session),
                  mock.patch.object(games, "_send_command",
                                    side_effect=(self._focused_menu_state(), runtime_result))):
                with self.assertRaises(mcp.ExecutionError) as blocked:
                    games.skip_story_intro({"session_id": "owned-session"})
            self.assertEqual(blocked.exception.status, "BLOCKED")

    def test_story_skip_rejects_focus_loss_before_mutating_story(self):
        games = self.game_bridge.games
        session = {"session_id": "owned-session", "status": "RUNNING"}
        focus = self._focused_menu_state()
        focus["game_window_focused"] = False
        with (mock.patch.object(games, "_owned", return_value=session),
              mock.patch.object(games, "_send_command", return_value=focus) as send):
            with self.assertRaises(mcp.ExecutionError) as blocked:
                games.skip_story_intro({"session_id": "owned-session"})
        self.assertEqual(blocked.exception.status, "BLOCKED")
        send.assert_called_once_with(session, "get_automation_state")

    def test_test_level_returns_ready_only_for_verified_single_player_telemetry(self):
        games = self.game_bridge.games
        session_id = "00000000-0000-0000-0000-000000000020"
        process = FakeGameProcess()
        readiness = threading.Event()
        readiness.set()
        session = {"session_id": session_id, "status": "RUNNING", "process": process,
                   "startup_deadline": time.monotonic() + 10,
                   "active_session_deadline": time.monotonic() + 60,
                   "readiness": readiness}
        telemetry = {"ui_state": {"context": "GAME"}, "gameplay_state": {
            "fresh": True, "session_id": session_id, "lifecycle_stage": "UI_READY",
            "session_mode": "single_player", "network_session_enabled": False,
            "map": {"identity": mcp.RECORDING_FIXTURE_MAP},
            "local_player": {"alive": True, "health": {"hp": 20}}}}
        launched = {"session_id": session_id, "status": "INITIALIZING"}
        with (mock.patch.object(games, "start", return_value=launched) as start,
              mock.patch.object(games, "_owned", return_value=session),
              mock.patch.object(games, "_send_command", return_value=telemetry)):
            result = games.enter_test_level({
                "confirmation": "START ISOLATED SINGLE-PLAYER TEST LEVEL"})
        start.assert_called_once()
        self.assertEqual(result["status"], "READY")
        self.assertTrue(result["verified"]["save_directory_isolated"])

    def test_test_level_wrong_confirmation_does_not_launch(self):
        FakeGameTree.spawn_count = 0
        with mock.patch.object(mcp, "ProcessTree", FakeGameTree):
            with self.assertRaises(mcp.ExecutionError) as blocked:
                self.game_bridge.games.start({
                    "confirmation": "START GAME SESSION",
                    "startup_profile": "isolated_test_level"})
        self.assertEqual(blocked.exception.status, "BLOCKED")
        self.assertEqual(FakeGameTree.spawn_count, 0)

    def test_test_level_timeout_stops_one_owned_attempt_and_never_retries(self):
        games = self.game_bridge.games
        session = {"startup_deadline": time.monotonic() - 1,
                   "readiness": threading.Event(), "process": FakeGameProcess()}
        launched = {"session_id": "00000000-0000-0000-0000-000000000010"}
        with (mock.patch.object(games, "_authorized"),
              mock.patch.object(games, "start", return_value=launched) as start,
              mock.patch.object(games, "_owned", return_value=session),
              mock.patch.object(games, "stop") as stop):
            with self.assertRaises(mcp.ExecutionError) as timed_out:
                games.enter_test_level({
                    "confirmation": "START ISOLATED SINGLE-PLAYER TEST LEVEL"})
        self.assertEqual(timed_out.exception.status, "TIMEOUT")
        start.assert_called_once()
        stop.assert_called_once_with({"session_id": launched["session_id"]})

    def test_test_level_exited_before_readiness_stops_without_deadline_wait_or_retry(self):
        games = self.game_bridge.games
        process = mock.Mock()
        process.poll.return_value = 1
        session = {"startup_deadline": time.monotonic() + 180,
                   "readiness": threading.Event(), "process": process}
        launched = {"session_id": "00000000-0000-0000-0000-000000000021"}
        began = time.monotonic()
        with (mock.patch.object(games, "start", return_value=launched) as start,
              mock.patch.object(games, "_owned", return_value=session),
              mock.patch.object(games, "stop") as stop):
            with self.assertRaises(mcp.ExecutionError) as exited:
                games.enter_test_level({"confirmation": "START ISOLATED SINGLE-PLAYER TEST LEVEL"})
        self.assertEqual(exited.exception.status, "BLOCKED")
        self.assertLess(time.monotonic() - began, 2)
        start.assert_called_once()
        stop.assert_called_once_with({"session_id": launched["session_id"]})

    def test_run_result_and_cancel_tools_work_over_json_rpc(self):
        FakeTree.wait_for_terminate = True
        server = mcp.Server(self.bridge)
        initialized = server.dispatch({"jsonrpc": "2.0", "id": "init", "method": "initialize",
                                       "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                                  "clientInfo": {"name": "execution-test", "version": "1"}}})
        self.assertEqual(initialized["result"]["serverInfo"]["name"], "automatia")
        server.dispatch({"jsonrpc": "2.0", "method": "notifications/initialized"})
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = server.dispatch({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                       "params": {"name": "automatia_run_test", "arguments":
                                                  {"suite": "playable-z", "confirmation": "RUN playable-z"}}})
            job_id = started["result"]["structuredContent"]["job_id"]
            fetched = server.dispatch({"jsonrpc": "2.0", "id": 2, "method": "tools/call",
                                       "params": {"name": "automatia_test_result", "arguments": {"job_id": job_id}}})
            self.assertEqual(fetched["result"]["structuredContent"]["status"], "RUNNING")
            cancelled = server.dispatch({"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                                         "params": {"name": "automatia_cancel_test", "arguments":
                                                    {"job_id": job_id, "confirmation": "CANCEL " + job_id}}})
        self.assertFalse(started["result"]["isError"])
        self.assertFalse(cancelled["result"]["isError"])
        self.assertEqual(cancelled["result"]["structuredContent"]["status"], "CANCELLED")

    def test_conflict_and_server_shutdown_cancel_owned_job(self):
        FakeTree.wait_for_terminate = True
        with mock.patch.object(mcp, "ProcessTree", FakeTree):
            started = self.start()
            with self.assertRaises(mcp.ExecutionError) as conflict:
                self.start()
            self.assertEqual(conflict.exception.status, "BLOCKED")
            self.bridge.jobs.shutdown()
        self.assertEqual(self.bridge.jobs.get(started["job_id"])["status"], "CANCELLED")

    def test_status_mapping_and_schema_bounds(self):
        self.assertEqual(mcp.TestJobs._map_status("REQUIREMENT_NOT_AVAILABLE"), "BLOCKED")
        self.assertEqual(mcp.TestJobs._map_status("TIMEOUT"), "TIMEOUT")
        self.assertEqual(mcp.TestJobs._map_status("FAIL"), "FAIL")
        self.assertEqual(mcp.TestJobs._map_status("CRASH"), "CRASH")
        self.assertEqual(mcp.TestJobs._map_status("ERROR"), "ERROR")
        for arguments in ({"suite": "playable-z", "confirmation": "RUN playable-z", "timeout_seconds": True},
                          {"suite": "playable-z", "confirmation": "RUN playable-z", "timeout_seconds": 3601}):
            with self.assertRaises(mcp.ToolError):
                mcp.validate_arguments("automatia_run_test", arguments)

    def test_shared_lock_is_exclusive(self):
        lock_path = self.results / ".lock"
        one, two = mcp.SharedTestLock(lock_path), mcp.SharedTestLock(lock_path)
        self.assertTrue(one.acquire())
        self.assertFalse(two.acquire())
        one.release()
        self.assertTrue(two.acquire())
        two.release()


if __name__ == "__main__":
    unittest.main(verbosity=2)
