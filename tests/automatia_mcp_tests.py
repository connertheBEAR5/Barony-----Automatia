#!/usr/bin/env python3
"""Phase 2A public-stdio acceptance tests. Never runs game/regression processes."""
from __future__ import annotations

import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools/automatia_mcp.py"
spec = importlib.util.spec_from_file_location("automatia_mcp", SCRIPT)
mcp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mcp)


def request(method, params=None, identifier=1):
    value = {"jsonrpc": "2.0", "id": identifier, "method": method}
    if params is not None:
        value["params"] = params
    return value


def init(version="2025-06-18"):
    return [request("initialize", {"protocolVersion": version, "capabilities": {}, "clientInfo": {"name": "phase2a-acceptance", "version": "1"}}, "init"),
            {"jsonrpc": "2.0", "method": "notifications/initialized"}]


def call(name, arguments=None, identifier=1):
    return request("tools/call", {"name": name, "arguments": arguments if arguments is not None else {}}, identifier)


def snapshot(root):
    return {str(p.relative_to(root)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in root.rglob("*") if p.is_file() and not p.is_symlink()}


class StdioAcceptance(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="automatia-mcp-acceptance-")
        self.addCleanup(self.temporary.cleanup)
        self.repo = Path(self.temporary.name) / "project with spaces"
        self.repo.mkdir()
        (self.repo / "tools").mkdir()
        # Only an existence marker. The server imports the REAL trusted sibling runner.
        (self.repo / "tools/automatia_test.py").touch()
        self.artifacts = self.repo / "automatia-tests/results"
        self.artifacts.mkdir(parents=True)
        definitions = self.repo / "automatia-tests/definitions"
        definitions.mkdir()
        suites = self.repo / "automatia-tests/suites"
        suites.mkdir()
        (definitions / "pass.json").write_text(json.dumps({"automatia_test_version": 1, "name": "pass", "type": "automation", "classification": "HEADLESS", "executable": "NEVER_EXECUTE_THIS", "timeout_seconds": 5}), encoding="utf-8")
        (definitions / "invalid.json").write_text('{"automatia_test_version":99}', encoding="utf-8")
        (suites / "smoke.json").write_text(json.dumps({"automatia_suite_version": 1, "name": "smoke", "tests": ["pass"]}), encoding="utf-8")
        build = self.repo / "build-steam"
        build.mkdir()
        (build / "CMakeCache.txt").write_text("STEAMWORKS:BOOL=ON\nBARONY_SUPER_MULTIPLAYER:BOOL=ON\nEOS:BOOL=OFF\nPLAYFAB:BOOL=OFF\n", encoding="utf-8")
        capsule = self.artifacts / "run/capsule"
        capsule.mkdir(parents=True)
        self.manifest = {"automatia_bug_capsule_version": 1, "replay_version": 1, "created_by_build": "fixture", "created_at": "2026-11-01", "map": "start.lmp", "map_instance": "world", "level": 0, "checkpoint_tick": 10, "failure_tick": 20, "platform": "windows", "automation_config": {"password": "SECRET_CAPSULE"}}
        (capsule / "manifest.json").write_text(json.dumps(self.manifest), encoding="utf-8")
        checkpoint = {"format": "barony-automatia-checkpoint", "checkpoint_version": 1,
                      "session_id": "123", "character_file": "character.json",
                      "map": "start.lmp", "map_instance": "world",
                      "player": {"position": [0, 0, 0], "rotation": [0, 0, 0],
                                 "velocity": [0, 0, 0], "playable_floor": 0,
                                 "authored_map_layer": 0, "entity_uid": 1},
                      "rng": {key: {} for key in ("local", "net", "map", "map_server", "map_sequence")},
                      "timing": {}, "world": {"format": "barony-automatia-world",
                          "session_id": "123", "sam_fingerprint": ""}}
        character = {"magic_cookie": "BARONYJSONSAVE", "gamekey": 123,
                     "players": [{}], "players_connected": [1]}
        replay = {"format": "barony-automatia-logical-replay", "replay_version": 1,
                  "checkpoint_tick": 10, "failure_tick": 20,
                  "frames": [{"tick": 10, "actions": []}]}
        diagnostics = {"format": "barony-automatia-diagnostics",
                       "checkpoint_tick": 10, "failure_tick": 20}
        action_stream = {"format": "barony-automatia-mcp-action-stream",
                         "action_stream_version": 1, "source": "mcp",
                         "checkpoint_tick": 10, "failure_tick": 20,
                         "session_id": "11111111-1111-4111-8111-111111111111",
                         "build_identity": "fixture",
                         "events": [{"sequence": 1, "tick": 10, "frame": 1,
                                     "type": "key_down", "consumed": True, "key": "W"}]}
        for name, document in (("checkpoint.json", checkpoint), ("character.json", character),
                               ("replay.json", replay), ("diagnostics.json", diagnostics),
                               ("mcp_actions.json", action_stream)):
            (capsule / name).write_text(json.dumps(document), encoding="utf-8")
        self.log = self.artifacts / "run/stdout.log"
        self.log.write_text("normal first line\npassword=SECRET_LOG\nAuthorization: Bearer SECRET_BEARER\nnormal last line\n", encoding="utf-8")
        (self.artifacts / "run/result.json").write_text(json.dumps({"result_version": 1, "status": "EXPECTED_FAIL", "message": "password=SECRET_MESSAGE", "token": "SECRET_JSON", "command": ["SECRET_COMMAND"], "first_known_divergence_tick": 14}), encoding="utf-8")
        (self.artifacts / "private.txt").write_text("SECRET_ARBITRARY", encoding="utf-8")
        (self.artifacts / "credentials.log").write_text("SECRET_CREDENTIAL_FILE", encoding="utf-8")
        profile = self.artifacts / "profile"
        profile.mkdir()
        (profile / "stdout.log").write_text("SECRET_PROFILE", encoding="utf-8")

    def exchange(self, messages, initialize=True, repo=None, artifact_root=None):
        before = snapshot(self.repo)
        wire = b""
        for message in ((init() if initialize else []) + messages):
            wire += message if isinstance(message, bytes) else (json.dumps(message) + "\n").encode("utf-8")
        command = [sys.executable, "-B", "-u", str(SCRIPT), "--repo-root", str(repo or self.repo)]
        if artifact_root:
            command += ["--artifact-root", str(artifact_root)]
        process = subprocess.run(command, input=wire, capture_output=True, timeout=30, cwd=self.temporary.name, check=False)
        self.assertEqual(process.returncode, 0, process.stderr.decode(errors="replace"))
        self.assertEqual(snapshot(self.repo), before, "server changed/deleted fixture files")
        lines = process.stdout.splitlines()
        self.assertTrue(all(len(line) + 1 <= mcp.MAX_RESPONSE for line in lines))
        responses = [json.loads(line) for line in lines]
        self.assertTrue(all(v.get("jsonrpc") == "2.0" for v in responses))
        return responses

    def invoke(self, name, arguments=None):
        return self.exchange([call(name, arguments)])[-1]["result"]

    def data(self, result):
        self.assertFalse(result["isError"], result)
        self.assertEqual(json.loads(result["content"][0]["text"]), result["structuredContent"])
        return result["structuredContent"]

    def test_initialize_discovery_and_all_tool_schemas(self):
        responses = self.exchange([request("tools/list")])
        self.assertEqual(responses[0]["result"]["protocolVersion"], "2025-06-18")
        tools = responses[-1]["result"]["tools"]
        self.assertEqual({t["name"] for t in tools}, set(mcp.TOOL_MAP))
        self.assertEqual(len(tools), 21)
        self.assertTrue(all(t["inputSchema"]["additionalProperties"] is False for t in tools))
        by_name = {tool["name"]: tool for tool in tools}
        self.assertFalse(by_name["automatia_run_test"]["annotations"]["readOnlyHint"])
        self.assertFalse(by_name["automatia_send_mouse_input"]["annotations"]["readOnlyHint"])
        self.assertFalse(by_name["automatia_send_keyboard_input"]["annotations"]["readOnlyHint"])
        self.assertFalse(by_name["automatia_skip_story_intro"]["annotations"]["readOnlyHint"])
        self.assertFalse(by_name["automatia_enter_test_level"]["annotations"]["readOnlyHint"])
        self.assertTrue(by_name["automatia_enter_test_level"]["annotations"]["destructiveHint"])
        self.assertTrue(by_name["automatia_get_game_state"]["annotations"]["readOnlyHint"])
        self.assertTrue(by_name["automatia_status"]["annotations"]["readOnlyHint"])

    def test_all_six_tools_over_real_stdio(self):
        messages = [call("automatia_status", identifier=1), call("automatia_list_tests", identifier=2),
                    call("automatia_list_capsules", identifier=3), call("automatia_inspect_capsule", {"path": "root0/run/capsule/manifest.json"}, 4),
                    call("automatia_get_evidence", {"path": "root0/run/result.json"}, 5), call("automatia_list_artifacts", identifier=6)]
        responses = self.exchange(messages)[1:]
        self.assertEqual(len(responses), 6)
        data = [self.data(r["result"]) for r in responses]
        self.assertEqual(data[0]["runner"]["max_player_slots"], 15)
        self.assertEqual(data[0]["builds"][0]["cached_options"]["EOS"], "OFF")
        self.assertEqual(data[0]["test_status"], "NOT_EXECUTED_BY_BRIDGE")
        self.assertEqual(data[1]["total_discovered"], 3)
        self.assertTrue(any(not t["valid"] for t in data[1]["items"]))
        self.assertEqual(data[2]["items"][0]["path"], "root0/run/capsule/manifest.json")
        self.assertTrue(data[3]["complete_required_components"])
        self.assertFalse(data[3]["native_restore_validated"])
        self.assertEqual(data[4]["metadata"]["status"], "EXPECTED_FAIL")
        self.assertEqual(data[4]["metadata"]["first_known_divergence_tick"], 14)
        output = json.dumps(data)
        self.assertNotIn("SECRET_", output)
        self.assertNotIn("private.txt", output)
        self.assertNotIn("credentials.log", output)
        self.assertNotIn("profile/stdout.log", output)

    def test_gameplay_tools_are_present_but_fail_closed_by_default(self):
        started = self.invoke("automatia_start_game_session", {"confirmation": "START GAME SESSION"})
        self.assertTrue(started["isError"])
        self.assertEqual(started["structuredContent"]["error"]["code"], "GAME_SESSION_REJECTED")
        self.assertEqual(started["structuredContent"]["error"]["status"], "BLOCKED")
        state = self.invoke("automatia_get_game_state", {"session_id": "00000000-0000-0000-0000-000000000000"})
        self.assertTrue(state["isError"])
        self.assertEqual(state["structuredContent"]["error"]["code"], "GAME_SESSION_REJECTED")
        self.assertEqual(state["structuredContent"]["error"]["status"], "BLOCKED")
        status = self.data(self.invoke("automatia_status"))
        self.assertFalse(status["game_control"]["enabled"])
        self.assertFalse(status["game_control"]["developer_authorized"])
        self.assertFalse(status["game_control"]["active_session"])

    def test_story_skip_and_test_level_are_gated_and_accept_no_arbitrary_arguments(self):
        enter = self.invoke("automatia_enter_test_level", {
            "confirmation": "START ISOLATED SINGLE-PLAYER TEST LEVEL"})
        self.assertTrue(enter["isError"])
        self.assertEqual(enter["structuredContent"]["error"]["status"], "BLOCKED")
        skip = self.invoke("automatia_skip_story_intro", {
            "session_id": "00000000-0000-0000-0000-000000000000"})
        self.assertTrue(skip["isError"])
        self.assertEqual(skip["structuredContent"]["error"]["status"], "BLOCKED")
        with self.assertRaises(mcp.ToolError):
            mcp.validate_arguments("automatia_enter_test_level", {
                "confirmation": "START ISOLATED SINGLE-PLAYER TEST LEVEL",
                "map": "multiplayer.lmp"})
        with self.assertRaises(mcp.ToolError):
            mcp.validate_arguments("automatia_skip_story_intro", {
                "session_id": "00000000-0000-0000-0000-000000000000",
                "command": "/arbitrary"})

    def test_test_level_readiness_rejects_menu_network_wrong_session_and_dead_player(self):
        session_id = "00000000-0000-0000-0000-000000000001"
        good = {"ui_state": {"context": "GAME"}, "gameplay_state": {
            "fresh": True, "session_id": session_id, "lifecycle_stage": "UI_READY",
            "session_mode": "single_player", "network_session_enabled": False,
            "map": {"identity": mcp.RECORDING_FIXTURE_MAP},
            "local_player": {"alive": True, "health": {"hp": 40}}}}
        self.assertTrue(mcp.GameSessions._test_level_state_is_ready(good, session_id))
        self.assertFalse(mcp.GameSessions._test_level_state_is_ready(good, "00000000-0000-0000-0000-000000000002"))
        for mutation in (
            lambda state: state["ui_state"].update(context="MENU"),
            lambda state: state["gameplay_state"].update(session_mode="server"),
            lambda state: state["gameplay_state"].update(network_session_enabled=True),
            lambda state: state["gameplay_state"]["map"].update(identity="other.lmp"),
            lambda state: state["gameplay_state"]["local_player"].update(alive=False),
            lambda state: state["gameplay_state"]["local_player"]["health"].update(hp=0),
            lambda state: state["gameplay_state"].update(fresh=False),
        ):
            invalid = json.loads(json.dumps(good))
            mutation(invalid)
            self.assertFalse(mcp.GameSessions._test_level_state_is_ready(invalid, session_id))

    def test_test_level_profile_is_fixed_and_has_no_network_or_user_supplied_path(self):
        args = mcp.GameSessions._test_level_start_arguments()
        self.assertEqual(args, ["-map=" + mcp.RECORDING_FIXTURE_MAP, "-quickstart=Barbarian"])
        self.assertFalse(any("LAN" in arg or "server" in arg.lower() for arg in args))

    def test_log_redaction_and_offset_cannot_bypass_secret_label(self):
        for offset in (0, 18, 28, 44):
            data = self.data(self.invoke("automatia_get_evidence", {"path": "root0/run/stdout.log", "offset": offset, "max_bytes": 4096}))
            self.assertNotIn("SECRET", data["text"])
            self.assertTrue(data["redacted"])

    def test_invalid_arguments(self):
        cases = [("automatia_status", {"run": True}), ("automatia_list_tests", {"limit": True}),
                 ("automatia_list_tests", {"limit": 51}), ("automatia_list_tests", {"offset": -1}),
                 ("automatia_list_tests", {"kind": "execute"}), ("automatia_list_capsules", []),
                 ("automatia_inspect_capsule", {}), ("automatia_get_evidence", {"path": 1}),
                 ("automatia_get_evidence", {"path": "root0/run/stdout.log", "max_bytes": 8193})]
        for name, arguments in cases:
            with self.subTest(name=name, arguments=arguments):
                self.assertTrue(self.invoke(name, arguments)["isError"])

    def test_missing_and_out_of_scope_paths(self):
        paths = ["root0/no/result.json", "../result.json", "/etc/passwd", "C:/Windows/win.ini", "\\\\server\\share\\stdout.log",
                 "root0/../private.txt", "root0/run/../../private.txt", "root99/run/stdout.log", "root0/run/stdout.log:secret",
                 "root0/run\\stdout.log", "root0//run/stdout.log", "root0/run/./stdout.log", "root0/.git/stdout.log",
                 "root0/profile/stdout.log", "root0/credentials.log", "root0/private.txt", "root0/run/capsule/checkpoint.json",
                 "root0/CON.log", "root0/run /stdout.log", "root0/run./stdout.log", "root0/run/stdout.log\x00"]
        for path in paths:
            with self.subTest(path=path):
                self.assertTrue(self.invoke("automatia_get_evidence", {"path": path})["isError"])

    def test_missing_component_not_claimed_complete(self):
        # Isolated test fixture only, never user data.
        (self.artifacts / "run/capsule/replay.json").unlink()
        data = self.data(self.invoke("automatia_inspect_capsule", {"path": "root0/run/capsule"}))
        self.assertFalse(data["complete_required_components"])
        self.assertFalse(data["components"]["replay.json"])

    def test_mcp_action_stream_is_discovered_as_metadata_but_not_read_as_evidence(self):
        component = self.artifacts / "run/capsule/mcp_actions.json"
        component.write_text('{"action_stream_version":1}', encoding="utf-8")
        inspected = self.data(self.invoke("automatia_inspect_capsule", {
            "path": "root0/run/capsule/manifest.json"}))
        self.assertTrue(inspected["components"]["mcp_actions.json"])
        artifacts = self.data(self.invoke("automatia_list_artifacts"))
        self.assertTrue(any(item["path"] == "root0/run/capsule/mcp_actions.json"
                            for item in artifacts["items"]))
        denied = self.invoke("automatia_get_evidence", {
            "path": "root0/run/capsule/mcp_actions.json"})
        self.assertTrue(denied["isError"])

    def test_malformed_future_and_oversized_json(self):
        path = self.artifacts / "run/capsule/manifest.json"
        for document in ("{", "[]", json.dumps(dict(self.manifest, automatia_bug_capsule_version=2)),
                         json.dumps(dict(self.manifest, checkpoint_tick=True)), json.dumps(dict(self.manifest, failure_tick=1)), " " * (mcp.MAX_JSON + 1)):
            path.write_text(document, encoding="utf-8")
            self.assertTrue(self.invoke("automatia_inspect_capsule", {"path": "root0/run/capsule/manifest.json"})["isError"])

    def test_future_evidence_is_explicitly_unverified(self):
        (self.artifacts / "run/result.json").write_text('{"result_version":99,"status":"PASS"}', encoding="utf-8")
        data = self.data(self.invoke("automatia_get_evidence", {"path": "root0/run/result.json"}))
        self.assertEqual(data["version_status"], "UNSUPPORTED_OR_UNVERSIONED")

    def test_empty_or_missing_artifact_root(self):
        responses = self.exchange([call("automatia_list_artifacts"), call("automatia_list_capsules", identifier=2)], artifact_root=self.repo / "not-created")
        self.assertTrue(all(self.data(r["result"])["items"] == [] for r in responses[1:]))
        self.assertFalse((self.repo / "not-created").exists())

    def test_pagination(self):
        first = self.data(self.invoke("automatia_list_tests", {"limit": 1}))
        second = self.data(self.invoke("automatia_list_tests", {"limit": 1, "offset": first["next_offset"]}))
        self.assertNotEqual(first["items"], second["items"])
        self.assertEqual(self.data(self.invoke("automatia_list_tests", {"offset": 10000}))["items"], [])

    def test_output_size_limit_and_multibyte_text(self):
        self.log.write_text("漢字" * 10000 + "\nnext\n", encoding="utf-8")
        data = self.data(self.invoke("automatia_get_evidence", {"path": "root0/run/stdout.log", "max_bytes": 20}))
        self.assertLessEqual(len(data["text"].encode("utf-8")), 20)
        self.assertTrue(data["truncated"])
        self.log.write_text("x" * (16 * 1024 * 1024 + 1), encoding="utf-8")
        self.assertTrue(self.invoke("automatia_get_evidence", {"path": "root0/run/stdout.log"})["isError"])

    def test_json_rpc_parse_errors_invalid_requests_and_recovery(self):
        responses = self.exchange([b"not JSON\n", b"\xff\n", b"[]\n", b"{\"jsonrpc\":\"2.0\",\"id\":true,\"method\":\"ping\"}\n",
                                   request("unknown", identifier="keep-id"), request("ping", identifier=9)])
        self.assertEqual([r["error"]["code"] for r in responses[1:-1]], [-32700, -32700, -32600, -32600, -32601])
        self.assertEqual(responses[-2]["id"], "keep-id")
        self.assertEqual(responses[-1]["id"], 9)
        self.assertEqual(responses[-1]["result"], {})

    def test_initialize_order_versions_and_notifications(self):
        responses = self.exchange([request("tools/list"), *init("future-version"), {"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": 7}}, request("ping", identifier="ok")], initialize=False)
        self.assertEqual(responses[0]["error"]["code"], -32002)
        self.assertEqual(responses[1]["result"]["protocolVersion"], mcp.PROTOCOLS[-1])
        self.assertEqual(len(responses), 3)
        self.assertEqual(responses[-1]["id"], "ok")
        self.assertEqual(self.exchange([request("initialize", {})])[-1]["error"]["code"], -32600)

    def test_unknown_tool_and_invalid_json_rpc_params(self):
        responses = self.exchange([call("execute_shell", {"command": "never"}), request("tools/list", {"cursor": "bad"}), request("tools/call", [])])
        self.assertTrue(all(r["error"]["code"] == -32602 for r in responses[1:]))

    def test_oversized_input_recovers(self):
        responses = self.exchange([b"x" * (mcp.MAX_REQUEST + 100) + b"\n", request("ping", identifier=99)])
        self.assertEqual(responses[-2]["error"]["code"], -32700)
        self.assertEqual(responses[-1]["id"], 99)

    def test_hardlink_read_rejected(self):
        source = Path(self.temporary.name) / "outside.log"
        source.write_text("SECRET_HARDLINK", encoding="utf-8")
        try:
            os.link(source, self.artifacts / "linked.log")
        except OSError as error:
            self.skipTest(str(error))
        self.assertTrue(self.invoke("automatia_get_evidence", {"path": "root0/linked.log"})["isError"])
        self.assertEqual(source.read_text(), "SECRET_HARDLINK")

    def test_symlink_read_and_scan_rejected(self):
        source = Path(self.temporary.name) / "outside.log"
        source.write_text("SECRET_SYMLINK", encoding="utf-8")
        try:
            (self.artifacts / "linked.log").symlink_to(source)
        except OSError as error:
            self.skipTest(str(error))
        self.assertTrue(self.invoke("automatia_get_evidence", {"path": "root0/linked.log"})["isError"])
        items = self.data(self.invoke("automatia_list_artifacts"))["items"]
        self.assertFalse(any(i["path"].endswith("linked.log") for i in items))

    @unittest.skipUnless(os.name == "nt", "Windows junction test")
    def test_windows_junction_escape(self):
        outside = Path(self.temporary.name) / "outside"
        outside.mkdir()
        (outside / "stdout.log").write_text("SECRET_JUNCTION", encoding="utf-8")
        junction = self.artifacts / "junction"
        command = subprocess.run(["cmd", "/c", "mklink", "/J", str(junction), str(outside)], capture_output=True)
        if command.returncode:
            self.skipTest("junction creation unavailable")
        self.addCleanup(lambda: os.rmdir(junction) if junction.exists() else None)
        self.assertTrue(self.invoke("automatia_get_evidence", {"path": "root0/junction/stdout.log"})["isError"])
        items = self.data(self.invoke("automatia_list_artifacts"))["items"]
        self.assertFalse(any("junction/" in i["path"] for i in items))

    def test_actual_dirty_repository_status_and_catalog(self):
        responses = self.exchange([call("automatia_status"), call("automatia_list_tests", {"limit": 5}, 2)], repo=ROOT)
        data = self.data(responses[1]["result"])
        self.assertTrue(data["git"]["working_tree"]["dirty"])
        self.assertEqual(data["git"]["branch"], "master")
        self.assertEqual(data["runner"]["max_player_slots"], 15)
        self.assertTrue(self.data(responses[2]["result"])["items"])

    def test_private_key_block_cannot_be_read_by_offset(self):
        self.log.write_text("before\n-----BEGIN RSA PRIVATE KEY-----\nUNLABELLED_KEY_MATERIAL\n-----END RSA PRIVATE KEY-----\nafter\n", encoding="utf-8")
        for offset in (0, 40, 60):
            data = self.data(self.invoke("automatia_get_evidence", {"path": "root0/run/stdout.log", "offset": offset, "max_bytes": 4}))
            self.assertNotIn("UNLABELLED", data["text"])
            self.assertLessEqual(len(data["text"].encode()), 4)

    def test_known_bearer_jwt_and_provider_key_patterns(self):
        self.log.write_text("eyJfixture.payload.signature\nghp_fixture123\nBearer opaque-value\nAKIA0123456789ABCDEF\n", encoding="utf-8")
        data = self.data(self.invoke("automatia_get_evidence", {"path": "root0/run/stdout.log"}))
        for value in ("eyJfixture", "ghp_fixture", "opaque-value", "AKIA0123456789ABCDEF"):
            self.assertNotIn(value, data["text"])

    def test_discovery_depth_limit_is_explicit(self):
        deep = self.artifacts.joinpath(*(["deep"] * 14))
        deep.mkdir(parents=True)
        (deep / "result.json").write_text('{}', encoding="utf-8")
        data = self.data(self.invoke("automatia_list_artifacts"))
        self.assertTrue(data["scan_limited"])
        self.assertFalse(any("deep/" in item["path"] for item in data["items"]))

    def test_oversized_structured_response_rejected(self):
        directory = self.repo / "automatia-tests/definitions"
        for number in range(12):
            (directory / f"large-{number}.json").write_text(json.dumps({"automatia_test_version": 1, "name": "x" * 8192}), encoding="utf-8")
        self.assertTrue(self.invoke("automatia_list_tests", {"limit": 50})["isError"])
        self.assertEqual(len(self.data(self.invoke("automatia_list_tests", {"limit": 1}))["items"]), 1)

    def test_json_metadata_rejects_offset_and_filters_unknown_fields(self):
        self.assertTrue(self.invoke("automatia_get_evidence", {"path": "root0/run/result.json", "offset": 1})["isError"])
        data = self.data(self.invoke("automatia_get_evidence", {"path": "root0/run/result.json"}))
        self.assertNotIn("command", data["metadata"])
        self.assertNotIn("token", data["metadata"])

    def test_nested_suite_commands_and_environment_are_not_exported(self):
        (self.artifacts / "suite_result.json").write_text(json.dumps({
            "suite_result_version": 1, "suite": "smoke", "status": "PASS", "counts": {"pass": 1},
            "tests": [{"test": "one", "status": "PASS", "command": ["-password", "OPAQUE_SENSITIVE_VALUE"],
                       "environment": {"VALUE": "OPAQUE_ENV_VALUE"}}]}), encoding="utf-8")
        data = self.data(self.invoke("automatia_get_evidence", {"path": "root0/suite_result.json"}))
        self.assertEqual(data["metadata"]["counts"], {"pass": 1})
        self.assertEqual(data["version_status"], "SUPPORTED_METADATA_VERSION")
        self.assertEqual(data["metadata"]["tests"], [{"test": "one", "status": "PASS"}])
        self.assertNotIn("OPAQUE_", json.dumps(data))

    def test_screenshots_are_listed_as_metadata_only(self):
        screenshots = self.artifacts / "run/screenshots"
        screenshots.mkdir()
        (screenshots / "tick_000000000010_final.png").write_bytes(b"NOT_AN_IMAGE_OR_PUBLIC_CONTENT")
        items = self.data(self.invoke("automatia_list_artifacts"))["items"]
        self.assertTrue(any(i["path"].endswith("tick_000000000010_final.png") for i in items))
        data = self.data(self.invoke("automatia_get_evidence", {"path": "root0/run/screenshots/tick_000000000010_final.png"}))
        self.assertFalse(data["content_returned"])
        self.assertEqual(data["media_type"], "image/png")
        self.assertNotIn("NOT_AN_IMAGE", json.dumps(data))

    def test_configuration_matches_supported_discovery_file(self):
        project = json.loads((ROOT / ".jcode/mcp.json").read_text(encoding="utf-8"))
        discovery = json.loads((ROOT / ".mcp.json").read_text(encoding="utf-8"))
        self.assertEqual(project["mcpServers"]["automatia"], discovery["mcpServers"]["automatia"])
        server = project["mcpServers"]["automatia"]
        self.assertEqual(server["command"], "python")
        self.assertIn("tools/automatia_mcp.py", server["args"])
        self.assertNotIn("/home/", json.dumps(server))


if __name__ == "__main__":
    unittest.main(verbosity=2)
