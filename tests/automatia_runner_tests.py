#!/usr/bin/env python3
"""Focused unit tests for Automatia process-result classification and manifests."""
from __future__ import annotations

import argparse
import importlib.util
import json
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("automatia_test_runner", ROOT / "tools/automatia_test.py")
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)


class FakeProcess:
    def __init__(self, return_code: int, timed_out: bool = False):
        self.return_code = return_code
        self.timed_out = timed_out

    def poll(self):
        return None if self.timed_out else self.return_code

    def wait(self, timeout=None):
        if self.timed_out:
            raise subprocess.TimeoutExpired("fixture.exe", timeout)
        return self.return_code

    def terminate(self):
        self.timed_out = False
        self.return_code = -15

    def kill(self):
        self.terminate()


class RunnerClassificationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="automatia-runner-classification-")
        self.addCleanup(self.temp.cleanup)
        self.repo = Path(self.temp.name)
        self.build = self.repo / "build"
        self.executable = self.build / "Release" / "fixture.exe"
        self.executable.parent.mkdir(parents=True)
        self.executable.write_bytes(b"fixture executable placeholder")
        definition_path = self.repo / "definition.json"
        definition_path.write_text(json.dumps({
            "automatia_test_version": 1,
            "name": "fixture",
            "type": "automation",
            "classification": "HEADLESS",
            "executable": "{build_dir}/{config}/fixture.exe",
            "result_mode": "process_exit",
            "failure_markers": ["FAILED:"],
            "timeout_seconds": 2,
        }), encoding="utf-8")
        self.definition = runner.validate_definition(runner.read_json(definition_path), definition_path)
        self.options = argparse.Namespace(
            repo_root=str(self.repo), build_dir=str(self.build), config="Release",
            results_root=str(self.repo / "results"), timeout=None, executable=None,
            allow_vr_runtime=False,
        )
        self.captured = {}

    def run_fake(self, return_code: int, stderr: str = "", stdout: str = "", timed_out: bool = False,
                 definition=None, evidence_status=None):
        def popen(command, **kwargs):
            self.captured["command"] = command
            self.captured["cwd"] = kwargs["cwd"]
            kwargs["stdout"].write(stdout)
            kwargs["stderr"].write(stderr)
            if evidence_status is not None:
                evidence_dir = Path(command[command.index("--automatia-results") + 1])
                (evidence_dir / "result.json").write_text(json.dumps({
                    "result_version": 1, "status": evidence_status,
                }), encoding="utf-8")
            process = FakeProcess(return_code, timed_out)
            self.captured["process"] = process
            return process

        with mock.patch.object(runner.subprocess, "Popen", side_effect=popen):
            exit_code, result = runner.run_definition(definition or self.definition, self.options)
        return exit_code, result

    def test_passing_process_exit_contract(self):
        exit_code, result = self.run_fake(0)
        self.assertEqual(exit_code, runner.EXIT_PASS)
        self.assertEqual(result["status"], "PASS")

    def test_explicit_characterization_assertion_is_fail(self):
        exit_code, result = self.run_fake(1, stderr="FAILED: contains(progress contract)\n")
        self.assertEqual(exit_code, runner.EXIT_FAIL)
        self.assertEqual(result["status"], "FAIL")
        self.assertIn("reported failure output", result["message"])

    def test_explicit_failure_marker_overrides_zero_exit(self):
        exit_code, result = self.run_fake(0, stderr="FAILED: harness returned success unexpectedly\n")
        self.assertEqual(exit_code, runner.EXIT_FAIL)
        self.assertEqual(result["status"], "FAIL")

    def test_unmarked_exit_one_is_not_assumed_to_be_assertion_or_crash(self):
        exit_code, result = self.run_fake(1, stderr="unclassified diagnostic\n")
        self.assertEqual(exit_code, runner.EXIT_ERROR)
        self.assertEqual(result["status"], "ERROR")

    def test_confirmed_abnormal_termination_takes_precedence_over_marker(self):
        self.assertTrue(runner.is_abnormal_process_exit(-11))
        self.assertTrue(runner.is_abnormal_process_exit(0xC0000005, "nt"))
        self.assertFalse(runner.is_abnormal_process_exit(0xC0000001, "nt"))
        self.assertFalse(runner.is_abnormal_process_exit(1, "nt"))
        exit_code, result = self.run_fake(0xC0000005, stderr="FAILED: emitted before access violation\n")
        self.assertEqual(exit_code, runner.EXIT_CRASH)
        self.assertEqual(result["status"], "CRASH")

    def test_evidence_mode_failure_and_missing_result_preserve_legacy_contract(self):
        evidence_definition = dict(self.definition, result_mode="evidence")
        exit_code, result = self.run_fake(1, definition=evidence_definition, evidence_status="FAIL")
        self.assertEqual(exit_code, runner.EXIT_FAIL)
        self.assertEqual(result["status"], "FAIL")
        exit_code, result = self.run_fake(7, definition=evidence_definition)
        self.assertEqual(exit_code, runner.EXIT_CRASH)
        self.assertEqual(result["status"], "CRASH")

    def test_nonzero_exit_with_pass_evidence_is_an_error_not_a_pass(self):
        evidence_definition = dict(self.definition, result_mode="evidence")
        exit_code, result = self.run_fake(1, definition=evidence_definition, evidence_status="PASS")
        self.assertEqual(exit_code, runner.EXIT_ERROR)
        self.assertEqual(result["status"], "ERROR")

    def test_timeout_remains_timeout_even_if_termination_is_nonzero(self):
        exit_code, result = self.run_fake(-15, timed_out=True)
        self.assertEqual(exit_code, runner.EXIT_TIMEOUT)
        self.assertEqual(result["status"], "TIMEOUT")
        self.assertTrue(result["timed_out"])

    def test_command_manifest_records_executable_working_directory_and_config(self):
        self.run_fake(0)
        manifest = json.loads((Path(self.captured["cwd"]) / "results" /
                               next(path.name for path in (Path(self.captured["cwd"]) / "results").iterdir()) /
                               "command.json").read_text(encoding="utf-8"))
        self.assertEqual(self.captured["command"][0], str(self.executable.resolve()))
        self.assertEqual(manifest["argv"][0], str(self.executable.resolve()))
        self.assertEqual(Path(manifest["cwd"]), self.repo)
        self.assertEqual(Path(manifest["build_dir"]), self.build)
        self.assertEqual(manifest["config"], "Release")
        self.assertIn("Release", manifest["argv"][0])
        self.assertFalse(manifest["shell"])

    def test_failure_marker_contract_is_validated(self):
        self.assertEqual(self.definition["failure_markers"], ["FAILED:"])
        for invalid in ([""], ["line\nbreak"], ["x" * 257], ["DUP", "DUP"], [1]):
            value = dict(self.definition, failure_markers=invalid)
            with self.assertRaises(runner.RunnerConfigError):
                runner.validate_definition(value, self.repo / "invalid.json")


if __name__ == "__main__":
    unittest.main(verbosity=2)
