"""Fail-closed, end-to-end Phase 3E replay acceptance evaluator.

Consumes persisted capsule metadata, a pinned source timeline/coverage manifest,
run-native evidence, native stdout protocol records, and the bridge terminal receipt.
It never infers success from logical replay status alone.
"""
from __future__ import annotations

import argparse
import base64
import datetime
import hashlib
import json
import os
import pathlib
import uuid
from typing import Any

FORMAT = "barony-phase3e-reference-coverage"
REFERENCE_COVERAGE_VERSION = 2
MAX_COVERAGE_POINTS = 100_000
SESSION_FORMAT = "barony-phase3e-session-evidence"
CAPSULE_COMPONENTS = ("manifest.json", "checkpoint.json", "character.json",
                      "replay.json", "diagnostics.json", "mcp_actions.json")
SESSION_EVIDENCE_ROLES = ("candidate_timeline", "native_result", "bridge_terminal",
                          "native_stdout", "coverage_manifest", "reference_timeline")
CANONICAL_CATEGORIES = {
    1: frozenset({"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
                  "RNG", "MAP", "GAMEPLAY_TIMERS"}),
    2: frozenset({"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
                  "RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"}),
    3: frozenset({"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
                  "RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"}),
    4: frozenset({"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
                  "RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"}),
}


def _sha256(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _repo_relative(path: pathlib.Path, repo_root: pathlib.Path) -> str:
    resolved = path.resolve(strict=True)
    root = repo_root.resolve(strict=True)
    if not resolved.is_relative_to(root) or not resolved.is_file():
        raise ValueError(f"evidence path is not a project-local regular file: {path.name}")
    return resolved.relative_to(root).as_posix()


def _reference_executable_observation(repo_root: pathlib.Path,
                                      coverage: dict[str, Any]) -> tuple[pathlib.Path, str]:
    """Verify the source executable identity bound by a v2 coverage manifest."""
    if (coverage.get("format") != FORMAT
            or coverage.get("version") != REFERENCE_COVERAGE_VERSION):
        raise ValueError("reference coverage manifest must use version 2 executable provenance")
    session_id = coverage.get("capsule_session_id")
    if not isinstance(session_id, str) or not session_id:
        raise ValueError("reference coverage has no source capsule session identity")
    expected_relative = (
        f"automatia-tests/results/mcp-game/{session_id}/supervised_recording_observation.json")
    relative = coverage.get("source_executable_observation")
    if (not isinstance(relative, str) or relative != expected_relative
            or pathlib.PurePosixPath(relative).is_absolute()
            or ".." in pathlib.PurePosixPath(relative).parts):
        raise ValueError("source executable observation is not canonically owned by the source session")
    observation_path = (repo_root / pathlib.Path(relative)).resolve(strict=True)
    root = repo_root.resolve(strict=True)
    if not observation_path.is_relative_to(root) or not observation_path.is_file():
        raise ValueError("source executable observation is not a project-local regular file")
    observation = _read_json(observation_path)
    source_hash = coverage.get("reference_executable_sha256")
    approved_hash = coverage.get("approved_executable_sha256")
    observation_hash = (observation.get("executable_sha256")
                        if isinstance(observation, dict) else None)
    digest = _sha256(observation_path)
    pinned_digest = coverage.get("source_executable_observation_sha256")
    valid_hash = lambda value: (isinstance(value, str) and len(value) == 64
                                and all(character in "0123456789abcdef" for character in value))
    if (not isinstance(observation, dict)
            or observation.get("format") != "automatia-supervised-recording-observation"
            or observation.get("session_id") != session_id
            or not valid_hash(source_hash) or not valid_hash(approved_hash)
            or not valid_hash(observation_hash) or source_hash != approved_hash
            or observation_hash != source_hash or pinned_digest != digest):
        raise ValueError("source executable observation, source pin, and approved replay build do not match")
    return observation_path, source_hash


def _read_jsonl_bounded(path: pathlib.Path, limit: int = 64 * 1024 * 1024) -> list[dict[str, Any]]:
    raw = path.read_bytes()
    if len(raw) > limit:
        raise ValueError(f"evidence exceeds the bounded session-manifest limit: {path.name}")
    return _parse_jsonl_bytes(raw, str(path))


def build_session_manifest(*, repo_root: pathlib.Path, session_id: str,
                           executable_path: pathlib.Path, executable_sha256_at_start: str,
                           capsule_directory: pathlib.Path, fixture_path: pathlib.Path,
                           capsule_sha256_at_start: dict[str, str],
                           fixture_sha256_at_stage: str,
                           coverage_path: pathlib.Path, candidate_timeline_path: pathlib.Path,
                           native_result_path: pathlib.Path, bridge_terminal_path: pathlib.Path,
                           stdout_path: pathlib.Path,
                           native_evidence_resolution_error: str | None = None) -> dict[str, Any]:
    """Create the canonical evidence index. It summarizes evidence but never decides acceptance."""
    errors: list[dict[str, str]] = []

    def file_ref(path: pathlib.Path, provenance: str) -> dict[str, Any]:
        try:
            return {"path": _repo_relative(path, repo_root), "sha256": _sha256(path),
                    "provenance": provenance}
        except (OSError, ValueError) as exc:
            errors.append({"code": "EVIDENCE_FILE_MISSING", "detail": f"{path.name}: {exc}"})
            return {"path": None, "sha256": None, "provenance": provenance}

    executable_start = str(executable_sha256_at_start).lower()
    executable_end = None
    try:
        executable_ref = file_ref(executable_path, "project_local_release_executable")
        executable_end = executable_ref["sha256"]
    except Exception as exc:
        errors.append({"code": "EXECUTABLE_IDENTITY_MISSING", "detail": str(exc)})
        executable_ref = {"path": None, "sha256": None,
                          "provenance": "project_local_release_executable"}

    capsule_identity: dict[str, Any] = {}
    component_refs: dict[str, Any] = {}
    for name in CAPSULE_COMPONENTS:
        component_refs[name] = file_ref(capsule_directory / name,
                                        "discovered_immutable_capsule_component")
    try:
        capsule_identity = _read_json(capsule_directory / "mcp_actions.json")
    except (OSError, ValueError, TypeError) as exc:
        errors.append({"code": "CAPSULE_ACTIONS_MISSING", "detail": str(exc)})
    try:
        capsule_header = _read_json(capsule_directory / "manifest.json")
    except (OSError, ValueError, TypeError) as exc:
        capsule_header = {}
        errors.append({"code": "CAPSULE_MANIFEST_MISSING", "detail": str(exc)})

    fixture_ref = file_ref(fixture_path, "bridge_generated_recording_room_fixture")
    coverage_ref = file_ref(coverage_path, "pinned_phase3e_coverage_manifest")
    reference_ref: dict[str, Any] = {"path": None, "sha256": None,
                                     "provenance": "independent_source_recording"}
    source_executable_ref: dict[str, Any] = {
        "path": None, "sha256": None,
        "provenance": "independent_source_executable_observation"}
    coverage: dict[str, Any] = {}
    try:
        coverage = _read_json(coverage_path)
        relative = pathlib.Path(coverage["reference_timeline"])
        if relative.is_absolute() or ".." in relative.parts:
            raise ValueError("reference path is not repository-relative")
        reference_ref = file_ref(repo_root / relative,
                                 "independent_source_recording:" + str(coverage.get("reference_run_id", "")))
    except (OSError, ValueError, TypeError, KeyError) as exc:
        errors.append({"code": "REFERENCE_EVIDENCE_MISSING", "detail": str(exc)})
    try:
        observation_path, _ = _reference_executable_observation(repo_root, coverage)
        source_executable_ref = file_ref(
            observation_path, "independent_source_executable_observation")
    except (OSError, ValueError, TypeError, KeyError, json.JSONDecodeError) as exc:
        errors.append({"code": "REFERENCE_INCOMPATIBLE",
                       "detail": f"source executable provenance: {exc}"})

    evidence = {
        "candidate_timeline": file_ref(candidate_timeline_path, "native_automatia_timeline"),
        "native_result": file_ref(native_result_path, "native_automatia_result"),
        "bridge_terminal": file_ref(bridge_terminal_path, "mcp_owned_process_cleanup_receipt"),
        "native_stdout": file_ref(stdout_path, "captured_native_stdout_protocol"),
        "coverage_manifest": coverage_ref,
        "reference_timeline": reference_ref,
    }

    timeline_rows: list[dict[str, Any]] = []
    stdout_rows: list[dict[str, Any]] = []
    native_result: dict[str, Any] = {}
    terminal: dict[str, Any] = {}
    stdout_parse_errors: list[dict[str, Any]] = []
    for label, path, loader, destination in (
            ("candidate_timeline", candidate_timeline_path, _read_jsonl_bounded, "timeline"),
            ("native_stdout", stdout_path, lambda p: _stdout_protocol(p, stdout_parse_errors), "stdout"),
            ("native_result", native_result_path, _read_json, "native"),
            ("bridge_terminal", bridge_terminal_path, _read_json, "terminal")):
        try:
            value = loader(path)
            if destination == "timeline":
                timeline_rows = value
            elif destination == "stdout":
                stdout_rows = value
            elif destination == "native":
                native_result = value
            else:
                terminal = value
        except (OSError, ValueError, TypeError, json.JSONDecodeError) as exc:
            errors.append({"code": "EVIDENCE_PARSE_FAILED", "detail": f"{label}: {exc}"})

    events = [row for _, row in _event_rows(timeline_rows)]
    event_named = lambda name: [row for row in events if row.get("event") == name]
    playback_start = event_named("mcp_action_stream_replay_started")
    queued = event_named("mcp_action_stream_replay_queued")
    terminals = event_named("mcp_action_stream_playback_terminal")
    expected_points: list[dict[str, Any]] = []
    try:
        expected_points = [{"tick": tick, "phase": phase}
                           for tick, phase in sorted(_coverage_points(coverage))]
    except (TypeError, ValueError) as exc:
        errors.append({"code": "REFERENCE_COVERAGE_INVALID", "detail": str(exc)})
    candidate_point_keys = set()
    for candidate_row in timeline_rows:
        candidate_key = _sample_key(candidate_row)
        if candidate_key is not None:
            candidate_point_keys.add(candidate_key)
    candidate_points = [{"tick": key[0], "phase": key[1]}
                        for key in sorted(candidate_point_keys)]
    action_stream = capsule_identity.get("events", []) if isinstance(capsule_identity, dict) else []
    actions_by_event = {}
    for name in ("mcp_action_stream_event_queued", "mcp_action_stream_event_dispatched",
                 "mcp_action_stream_event_consumed"):
        actions_by_event[name] = [row for row in events if row.get("event") == name]
    focus_fields = ("ui_ready", "game_window_focused", "focus_state_fresh",
                    "sdl_keyboard_focus_matches_game_window", "sdl_window_input_focus",
                    "native_foreground_check_required", "native_foreground_check_available",
                    "native_foreground_matches_game_window")
    focus_observations = [{key: row.get(key) for key in focus_fields if key in row}
                          for row in playback_start]
    ready_rows = [row for row in stdout_rows
                  if row.get("type") == "readiness" and row.get("stage") == "UI_READY"]
    native_restores = event_named("checkpoint_restored")
    observations = {
        "native_restore": {"result_status": native_result.get("status"),
                            "checkpoint_restored_records": native_restores},
        "readiness_and_focus": {"ui_ready_records": ready_rows,
                                "playback_start_focus_records": focus_observations},
        "playback": {"queue_records": queued, "activation_records": playback_start,
                     "terminal_records": terminals,
                     "logical_completion_records": event_named("logical_replay_completed")},
        "actions": {"expected": action_stream,
                    "scheduled": actions_by_event["mcp_action_stream_event_queued"],
                    "dispatched": actions_by_event["mcp_action_stream_event_dispatched"],
                    "consumed": actions_by_event["mcp_action_stream_event_consumed"]},
        "phase_comparison_inputs": {"required_points": expected_points,
                                    "candidate_points": candidate_points,
                                    "comparison_authority": "tools/automatia_phase3e_acceptance.py"},
        "input_state": {"playback_terminal_records": terminals,
                        "bridge_held_keys_before_cleanup": terminal.get("held_bridge_keys_before_cleanup"),
                        "bridge_held_buttons_before_cleanup": terminal.get("held_bridge_buttons_before_cleanup"),
                        "release_commands_accepted": terminal.get("release_commands_accepted"),
                        "last_state": terminal.get("last_state")},
        "cleanup": {key: terminal.get(key) for key in
                    ("session_status", "cleanup_complete", "cleanup_reason", "process_alive", "exit_code")},
    }
    component_hashes = {name: item.get("sha256") for name, item in component_refs.items()}
    component_stability = {
        name: {"sha256_at_start": capsule_sha256_at_start.get(name),
               "sha256_at_finalization": component_hashes.get(name),
               "stable": bool(capsule_sha256_at_start.get(name)
                              and capsule_sha256_at_start.get(name) == component_hashes.get(name))}
        for name in CAPSULE_COMPONENTS
    }
    for name, item in component_stability.items():
        if not item["stable"]:
            errors.append({"code": "CAPSULE_COMPONENT_CHANGED",
                           "detail": f"{name} is missing at launch or changed during the attempt"})
    if not executable_start or not executable_end or executable_start != executable_end:
        errors.append({"code": "EXECUTABLE_IDENTITY_MISMATCH",
                       "detail": "executable identity is missing or changed during the attempt"})
    if not fixture_sha256_at_stage or fixture_sha256_at_stage.lower() != fixture_ref.get("sha256"):
        errors.append({"code": "FIXTURE_IDENTITY_MISMATCH",
                       "detail": "staged recording-room fixture identity is missing or changed"})
    if reference_ref.get("sha256") != coverage.get("reference_timeline_sha256"):
        errors.append({"code": "REFERENCE_INCOMPATIBLE",
                       "detail": "independent reference timeline hash does not match the pinned manifest"})
    if component_hashes.get("mcp_actions.json") != coverage.get("action_stream_sha256"):
        errors.append({"code": "CAPSULE_INTEGRITY_FAILURE",
                       "detail": "capsule action stream does not match the pinned source hash"})
    missing_roles = [name for name, item in evidence.items()
                     if not isinstance(item.get("sha256"), str)]
    errors.extend({"code": "EVIDENCE_PARSE_FAILED", "detail": json.dumps(item, sort_keys=True)}
                  for item in stdout_parse_errors)
    if native_evidence_resolution_error:
        errors.append({"code": "NATIVE_EVIDENCE_UNRESOLVED",
                       "detail": native_evidence_resolution_error[:512]})
    return {
        "format": SESSION_FORMAT, "version": 1, "session_id": session_id,
        "created_at_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "session_root": _safe_relative_or_none(bridge_terminal_path.parent, repo_root),
        "provenance": {"collector": "tools/automatia_mcp.py:GameSessions",
                       "decision_engine": "tools/automatia_phase3e_acceptance.py",
                       "evidence_is_source_of_truth": True},
        "executable": {**executable_ref, "sha256_at_start": executable_start,
                       "sha256_at_finalization": executable_end,
                       "identity_stable": bool(executable_start and executable_start == executable_end)},
        "capsule": {"source_path": _safe_relative_or_none(capsule_directory, repo_root),
                    "session_id": capsule_identity.get("session_id") if isinstance(capsule_identity, dict) else None,
                    "build_identity": capsule_identity.get("build_identity") if isinstance(capsule_identity, dict) else None,
                    "checkpoint_tick": capsule_identity.get("checkpoint_tick") if isinstance(capsule_identity, dict) else None,
                    "failure_tick": capsule_identity.get("failure_tick") if isinstance(capsule_identity, dict) else None,
                    "header": {key: capsule_header.get(key) for key in
                               ("created_by_build", "map", "map_instance", "checkpoint_tick", "failure_tick")},
                    "components": component_refs, "component_sha256": component_hashes,
                    "component_stability": component_stability},
        "fixture": {**fixture_ref, "identity": fixture_path.name,
                    "sha256_at_stage": str(fixture_sha256_at_stage).lower(),
                    "sha256_stable": bool(fixture_sha256_at_stage
                                           and str(fixture_sha256_at_stage).lower() == fixture_ref.get("sha256"))},
        "reference": {"coverage_manifest": coverage_ref,
                      "timeline": reference_ref,
                      "executable_sha256": coverage.get("reference_executable_sha256"),
                      "source_executable_observation": source_executable_ref,
                      "run_id": coverage.get("reference_run_id"),
                      "required_point_count": len(expected_points),
                      "pinned_timeline_sha256": coverage.get("reference_timeline_sha256")},
        "evidence": evidence, "observations": observations,
        "native_stdout_protocol_errors": stdout_parse_errors,
        "native_evidence_resolution_error": native_evidence_resolution_error,
        "completeness": {"source_files_complete": not errors and not missing_roles,
                         "missing_roles": missing_roles, "errors": errors},
    }


def _safe_relative_or_none(path: pathlib.Path, repo_root: pathlib.Path) -> str | None:
    try:
        resolved = path.resolve(strict=True)
        root = repo_root.resolve(strict=True)
        if not resolved.is_relative_to(root):
            return None
        return resolved.relative_to(root).as_posix()
    except (OSError, ValueError):
        return None


def _resolve_manifest_file(repo_root: pathlib.Path, descriptor: Any, label: str) -> pathlib.Path:
    if not isinstance(descriptor, dict):
        raise ValueError(f"session evidence manifest lacks {label} reference")
    relative = descriptor.get("path")
    if (not isinstance(relative, str) or not relative
            or pathlib.PurePosixPath(relative).is_absolute()
            or ".." in pathlib.PurePosixPath(relative).parts):
        raise ValueError(f"session evidence manifest has unsafe {label} path")
    path = (repo_root / pathlib.Path(relative)).resolve(strict=True)
    root = repo_root.resolve(strict=True)
    if not path.is_relative_to(root) or not path.is_file():
        raise ValueError(f"session evidence manifest {label} is not a project-local file")
    return path


def _validate_session_manifest(repo_root: pathlib.Path, session_manifest: dict[str, Any],
                               session_manifest_path: pathlib.Path, *, session_id: str,
                               executable_path: pathlib.Path, capsule_directory: pathlib.Path,
                               capsule_sha256_at_start: dict[str, str], fixture_path: pathlib.Path,
                               fixture_sha256_at_stage: str, coverage_path: pathlib.Path,
                               candidate_timeline_path: pathlib.Path, native_result_path: pathlib.Path,
                               bridge_terminal_path: pathlib.Path, stdout_path: pathlib.Path,
                               bridge_terminal: dict[str, Any]) -> list[dict[str, str]]:
    reasons: list[dict[str, str]] = []

    def incomplete(detail: str) -> None:
        _reason(reasons, "SESSION_EVIDENCE_MANIFEST_INCOMPLETE", detail)

    if (session_manifest.get("format") != SESSION_FORMAT or session_manifest.get("version") != 1
            or not isinstance(session_manifest.get("session_id"), str)
            or not isinstance(session_manifest.get("created_at_utc"), str)):
        incomplete("canonical session evidence manifest identity or version is missing")
        return reasons
    if session_manifest_path.name != "phase3e_session_manifest.json":
        incomplete("canonical session manifest has an unexpected filename")
    if session_manifest.get("session_id") != session_id or bridge_terminal.get("session_id") != session_id:
        _reason(reasons, "PROCESS_CLEANUP_FAILED", "session evidence, terminal receipt, and owned session IDs differ")
    provenance = session_manifest.get("provenance")
    if (not isinstance(provenance, dict)
            or provenance.get("collector") != "tools/automatia_mcp.py:GameSessions"
            or provenance.get("decision_engine") != "tools/automatia_phase3e_acceptance.py"
            or provenance.get("evidence_is_source_of_truth") is not True):
        incomplete("session evidence provenance is missing or unsupported")
    completeness = session_manifest.get("completeness")
    if not isinstance(completeness, dict) or completeness.get("source_files_complete") is not True:
        incomplete("canonical evidence collector reports missing or malformed source files")
    if isinstance(completeness, dict) and (completeness.get("missing_roles") or completeness.get("errors")):
        incomplete("canonical evidence manifest records missing roles or collection errors")
    observations = session_manifest.get("observations")
    required_observations = {"native_restore", "readiness_and_focus", "playback", "actions",
                             "phase_comparison_inputs", "input_state", "cleanup"}
    if not isinstance(observations, dict) or not required_observations.issubset(observations):
        incomplete("canonical observations omit one or more required evidence domains")

    try:
        executable = session_manifest.get("executable")
        executable_path = _resolve_manifest_file(repo_root, executable, "executable")
        executable_digest = _sha256(executable_path)
        if (not isinstance(executable, dict)
                or executable.get("sha256") != executable_digest
                or executable.get("sha256_at_start") != executable_digest
                or executable.get("sha256_at_finalization") != executable_digest
                or executable.get("identity_stable") is not True):
            _reason(reasons, "EXECUTABLE_IDENTITY_MISMATCH", "executable hash is missing or changed during the session")

        capsule = session_manifest.get("capsule")
        if not isinstance(capsule, dict):
            raise ValueError("capsule identity is absent")
        capsule_root = _resolve_manifest_file(repo_root,
                                              {"path": capsule.get("source_path") + "/manifest.json"
                                               if isinstance(capsule.get("source_path"), str) else None},
                                              "capsule manifest").parent
        component_refs = capsule.get("components")
        component_hashes = capsule.get("component_sha256")
        stability = capsule.get("component_stability")
        reference_doc = session_manifest.get("reference")
        if not isinstance(reference_doc, dict):
            raise ValueError("reference identity is absent or malformed")
        coverage_ref = reference_doc.get("coverage_manifest")
        coverage_path = _resolve_manifest_file(repo_root, coverage_ref, "coverage manifest")
        coverage = _read_json(coverage_path)
        observation_path, source_executable_sha256 = _reference_executable_observation(
            repo_root, coverage)
        observation_ref = reference_doc.get("source_executable_observation")
        if (reference_doc.get("executable_sha256") != source_executable_sha256
                or not isinstance(observation_ref, dict)
                or observation_ref.get("path") != _repo_relative(observation_path, repo_root)
                or observation_ref.get("sha256") != _sha256(observation_path)):
            _reason(reasons, "REFERENCE_INCOMPATIBLE",
                    "source executable observation differs from its canonical session evidence")
        expected_components = coverage.get("capsule_component_sha256")
        if (not isinstance(expected_components, dict)
                or set(expected_components) != set(CAPSULE_COMPONENTS)
                or not isinstance(component_refs, dict) or not isinstance(component_hashes, dict)
                or not isinstance(stability, dict)):
            incomplete("capsule component identities are absent")
        else:
            for name in CAPSULE_COMPONENTS:
                path = capsule_root / name
                actual = _sha256(path)
                ref = component_refs.get(name)
                state = stability.get(name)
                if (not isinstance(ref, dict) or ref.get("path") != _repo_relative(path, repo_root)
                        or ref.get("sha256") != actual or component_hashes.get(name) != actual
                        or not isinstance(state, dict) or state.get("stable") is not True
                        or state.get("sha256_at_start") != actual
                        or state.get("sha256_at_finalization") != actual):
                    _reason(reasons, "CAPSULE_INTEGRITY_FAILURE", f"capsule component identity mismatch: {name}")
                if isinstance(expected_components, dict) and expected_components.get(name) != actual:
                    _reason(reasons, "CAPSULE_INTEGRITY_FAILURE", f"capsule component differs from pinned checkpoint: {name}")
        action_doc = _read_json(capsule_root / "mcp_actions.json")
        if (capsule.get("session_id") != action_doc.get("session_id")
                or capsule.get("build_identity") != action_doc.get("build_identity")
                or capsule.get("checkpoint_tick") != action_doc.get("checkpoint_tick")
                or capsule.get("failure_tick") != action_doc.get("failure_tick")):
            _reason(reasons, "CAPSULE_INTEGRITY_FAILURE", "capsule session/build/tick identity disagrees with action stream")

        fixture = session_manifest.get("fixture")
        fixture_path = _resolve_manifest_file(repo_root, fixture, "recording-room fixture")
        fixture_digest = _sha256(fixture_path)
        if (fixture.get("identity") != fixture_path.name or fixture.get("sha256") != fixture_digest
                or fixture.get("sha256_at_stage") != fixture_digest or fixture.get("sha256_stable") is not True
                or coverage.get("recording_room_fixture_sha256") != fixture_digest):
            _reason(reasons, "FIXTURE_IDENTITY_MISMATCH", "recording-room fixture differs from its staged or pinned identity")

        if executable.get("sha256") != coverage.get("approved_executable_sha256"):
            _reason(reasons, "EXECUTABLE_IDENTITY_MISMATCH", "Release executable differs from the approved Phase 3E build hash")

        evidence = session_manifest.get("evidence")
        if not isinstance(evidence, dict) or set(evidence) != set(SESSION_EVIDENCE_ROLES):
            incomplete("canonical evidence references are missing or contain unsupported roles")
        else:
            for role in SESSION_EVIDENCE_ROLES:
                descriptor = evidence.get(role)
                path = _resolve_manifest_file(repo_root, descriptor, role)
                actual = _sha256(path)
                if (descriptor.get("sha256") != actual
                        or not isinstance(descriptor.get("provenance"), str)
                        or not descriptor.get("provenance")):
                    incomplete(f"evidence hash or provenance is invalid for {role}")
            expected_session_root = session_manifest.get("session_root")
            if (not isinstance(expected_session_root, str)
                    or _safe_relative_or_none(session_manifest_path.parent, repo_root) != expected_session_root):
                incomplete("session manifest is not stored in its declared unique session directory")

        reference = session_manifest.get("reference")
        if (reference.get("run_id") != coverage.get("reference_run_id")
              or reference.get("pinned_timeline_sha256") != coverage.get("reference_timeline_sha256")
              or reference.get("required_point_count") != len(_coverage_points(coverage))):
            _reason(reasons, "REFERENCE_INCOMPATIBLE", "reference source identity or mandatory coverage differs from pinned manifest")

        expected_manifest = build_session_manifest(
            repo_root=repo_root, session_id=session_id, executable_path=executable_path,
            executable_sha256_at_start=(session_manifest.get("executable") or {}).get("sha256_at_start", ""),
            capsule_directory=capsule_directory, fixture_path=fixture_path,
            capsule_sha256_at_start=capsule_sha256_at_start,
            fixture_sha256_at_stage=fixture_sha256_at_stage,
            coverage_path=coverage_path, candidate_timeline_path=candidate_timeline_path,
            native_result_path=native_result_path, bridge_terminal_path=bridge_terminal_path,
            stdout_path=stdout_path,
            native_evidence_resolution_error=session_manifest.get("native_evidence_resolution_error"))
        for field in ("session_root", "provenance", "executable", "capsule", "fixture",
                      "reference", "evidence", "observations", "native_stdout_protocol_errors",
                      "native_evidence_resolution_error", "completeness"):
            if session_manifest.get(field) != expected_manifest.get(field):
                _reason(reasons, "EVIDENCE_MANIFEST_INCONSISTENT",
                        f"canonical session manifest field {field} does not match the actual evidence")
    except (OSError, ValueError, TypeError, KeyError, json.JSONDecodeError) as exc:
        incomplete(f"canonical manifest could not be verified: {exc}")
    return reasons


def _read_json(path: pathlib.Path) -> Any:
    return json.loads(path.read_text(encoding="utf-8"), parse_constant=_reject_json_constant)


def _reject_json_constant(value: str) -> None:
    raise ValueError(f"non-finite JSON number is not permitted: {value}")


def _read_jsonl(path: pathlib.Path) -> list[dict[str, Any]]:
    raw = path.read_bytes()
    return _parse_jsonl_bytes(raw, str(path))


def _parse_jsonl_bytes(raw: bytes, label: str = "evidence") -> list[dict[str, Any]]:
    if not raw or not raw.endswith(b"\n"):
        raise ValueError(f"evidence is empty or truncated (missing final newline): {label}")
    rows = []
    for number, line in enumerate(raw.splitlines(), 1):
        if not line:
            continue
        value = json.loads(line, parse_constant=_reject_json_constant)
        if not isinstance(value, dict):
            raise ValueError(f"non-object JSONL record at {label}:{number}")
        rows.append(value)
    if not rows:
        raise ValueError(f"evidence contains no records: {label}")
    return rows


def _event_rows(rows: list[dict[str, Any]]) -> list[tuple[int, dict[str, Any]]]:
    return [(index, row) for index, row in enumerate(rows)
            if row.get("record_type") == "event" and isinstance(row.get("event"), str)]


def _reason(reasons: list[dict[str, str]], code: str, detail: str) -> None:
    reasons.append({"code": code, "detail": detail})


FAIL_CODES = {
    "CAPSULE_INTEGRITY_FAILURE", "REFERENCE_INCOMPATIBLE", "NATIVE_RESTORE_OR_REPLAY_FAILED",
    "PROCESS_CLEANUP_FAILED", "UI_READY_MISSING", "FOCUS_NOT_CONFIRMED", "PLAYBACK_FAILED",
    "EVENT_ACCOUNTING_MISMATCH", "EVENT_ORDER_MISMATCH", "EVENT_IDENTITY_MISMATCH",
    "EVENT_TICK_MISMATCH", "CONSUMPTION_TICK_MISMATCH", "CONSUMPTION_ORDER_MISMATCH",
    "INPUT_NOT_CLEAN", "STATE_DIVERGENCE", "UNEXPECTED_REPLAY_SAMPLE", "DUPLICATE_REPLAY_SAMPLE",
    "UNEXPECTED_REFERENCE_SAMPLE", "DUPLICATE_REFERENCE_SAMPLE", "REFERENCE_COVERAGE_INVALID",
    "NATIVE_RESTORE_MISSING", "LOGICAL_REPLAY_INCOMPLETE", "PLAYBACK_QUEUE_RESIDUE",
    "PLAYBACK_QUEUE_MISMATCH", "PLAYBACK_STREAM_MISMATCH", "PLAYBACK_TERMINAL_ORDER",
    "PLAYBACK_START_ORDER", "UNEXPECTED_PLAYBACK_EVIDENCE", "UNEXPECTED_REPLAY_INPUT",
    "FOCUS_LOST_DURING_PLAYBACK", "CAPSULE_EVENT_STREAM_INVALID",
    "EXECUTABLE_IDENTITY_MISMATCH", "FIXTURE_IDENTITY_MISMATCH",
    "EVIDENCE_MANIFEST_INCONSISTENT", "INVALID_STATE_SAMPLE",
}


def _deduplicate_and_classify(result: dict[str, Any]) -> dict[str, Any]:
    unique: list[dict[str, str]] = []
    seen = set()
    for item in result.get("reasons", []):
        token = (item.get("code"), item.get("detail"))
        if token not in seen:
            seen.add(token)
            unique.append(item)
    result["reasons"] = unique
    result["status"] = ("FAIL" if any(item.get("code") in FAIL_CODES for item in unique)
                        else "INCOMPLETE" if unique else "PASS")
    return result


def _sample_key(row: dict[str, Any]) -> tuple[int, str] | None:
    if row.get("record_type") != "state":
        return None
    tick, phase = row.get("tick"), row.get("sample_phase")
    if type(tick) is not int or not isinstance(phase, str):
        return None
    return tick, phase


def _coverage_points(manifest: dict[str, Any]) -> set[tuple[int, str]]:
    points: set[tuple[int, str]] = set()
    samples = manifest.get("mandatory_samples")
    ranges = manifest.get("mandatory_ranges")
    if not isinstance(samples, list) or not isinstance(ranges, list):
        raise ValueError("coverage manifest must explicitly define mandatory_samples and mandatory_ranges")
    for sample in samples:
        if (not isinstance(sample, dict) or type(sample.get("tick")) is not int
                or not 0 <= sample.get("tick", -1) < 2 ** 64
                or not isinstance(sample.get("phase"), str)
                or not sample["phase"] or len(sample["phase"]) > 64):
            raise ValueError("invalid mandatory reference sample")
        key = (sample["tick"], sample["phase"])
        if key in points:
            raise ValueError(f"duplicate required coverage point {key}")
        points.add(key)
    for span in ranges:
        if (not isinstance(span, dict) or type(span.get("start_tick")) is not int
                or type(span.get("end_tick")) is not int or span["end_tick"] < span["start_tick"]
                or span["start_tick"] < 0 or span["end_tick"] >= 2 ** 64
                or not isinstance(span.get("phase"), str)
                or not span["phase"] or len(span["phase"]) > 64):
            raise ValueError("invalid mandatory reference range")
        if span["end_tick"] - span["start_tick"] + 1 > MAX_COVERAGE_POINTS - len(points):
            raise ValueError("reference coverage exceeds the bounded point limit")
        for tick in range(span["start_tick"], span["end_tick"] + 1):
            key = (tick, span["phase"])
            if key in points:
                raise ValueError(f"overlapping mandatory coverage point {key}")
            points.add(key)
    if not points:
        raise ValueError("reference coverage is empty")
    return points


def _index_samples(rows: list[dict[str, Any]], points: set[tuple[int, str]],
                   reasons: list[dict[str, str]], label: str,
                   expected_hash_version: Any) -> dict[tuple[int, str], dict[str, Any]]:
    relevant_ticks = [tick for tick, _ in points]
    low, high = min(relevant_ticks), max(relevant_ticks)
    found: dict[tuple[int, str], dict[str, Any]] = {}
    for row in rows:
        key = _sample_key(row)
        if key is None or not low <= key[0] <= high:
            continue
        if key not in points:
            _reason(reasons, "UNEXPECTED_REFERENCE_SAMPLE" if label == "reference" else "UNEXPECTED_REPLAY_SAMPLE",
                    f"unexpected {label} sample at tick={key[0]} phase={key[1]}")
            continue
        if key in found:
            _reason(reasons, "DUPLICATE_REFERENCE_SAMPLE" if label == "reference" else "DUPLICATE_REPLAY_SAMPLE",
                    f"duplicate {label} sample at tick={key[0]} phase={key[1]}")
            continue
        found[key] = row
        root_hash = row.get("root_hash")
        categories = row.get("categories")
        hash_version = row.get("hash_version")
        required_categories = CANONICAL_CATEGORIES.get(hash_version)
        hash_value_valid = lambda value: (
            (type(value) is int and 0 <= value < 2 ** 64)
            or (isinstance(value, str) and bool(value) and len(value) <= 128)
        )
        if (type(hash_version) is not int or hash_version != expected_hash_version
                or required_categories is None
                or not hash_value_valid(root_hash)
                or not isinstance(categories, dict)
                or set(categories) != required_categories
                or any(not isinstance(name, str) or not name or not hash_value_valid(value)
                       for name, value in categories.items())):
            _reason(reasons, "INVALID_STATE_SAMPLE",
                    f"missing valid root/category hashes at tick={key[0]} phase={key[1]} ({label})")
    for key in sorted(points):
        if key not in found:
            code = "REFERENCE_EVIDENCE_MISSING" if label == "reference" else "REPLAY_SAMPLE_MISSING"
            _reason(reasons, code, f"missing {label} sample at tick={key[0]} phase={key[1]}")
    return found


def _verify_reference_provenance(capsule: dict[str, Any], reference_rows: list[dict[str, Any]],
                                 manifest: dict[str, Any], reasons: list[dict[str, str]]) -> None:
    source_executable = manifest.get("reference_executable_sha256")
    approved_executable = manifest.get("approved_executable_sha256")
    valid_sha256 = lambda value: (isinstance(value, str) and len(value) == 64
                                  and all(character in "0123456789abcdef" for character in value))
    if (manifest.get("format") != FORMAT
            or manifest.get("version") != REFERENCE_COVERAGE_VERSION
            or not valid_sha256(source_executable)
            or not valid_sha256(approved_executable)
            or source_executable != approved_executable):
        _reason(reasons, "REFERENCE_INCOMPATIBLE",
                "coverage does not bind the independent source executable to the approved replay build")
    if manifest.get("capsule_session_id") != capsule.get("session_id"):
        _reason(reasons, "REFERENCE_INCOMPATIBLE", "reference coverage session does not match capsule")
    if manifest.get("capsule_created_by_build") != capsule.get("build_identity"):
        _reason(reasons, "REFERENCE_INCOMPATIBLE", "reference build identity does not match capsule")
    if manifest.get("reference_metadata_build") != manifest.get("capsule_created_by_build"):
        _reason(reasons, "REFERENCE_INCOMPATIBLE", "reference recording metadata build is not compatible")
    contract = manifest.get("event_contract", {})
    if not isinstance(contract, dict):
        _reason(reasons, "REFERENCE_INCOMPATIBLE", "event contract is not an object")
        contract = {}
    if (contract.get("dispatch_tick") != "exact_recorded_simulation_tick"
            or contract.get("source_frame_is_not_simulation_tick") is not True
            or contract.get("consumption_order") != "same_event_after_dispatch_before_next_required_event"):
        _reason(reasons, "REFERENCE_INCOMPATIBLE", "action timing/consumption contract is missing or unsupported")
    if (type(manifest.get("hash_version")) is not int
            or manifest.get("hash_version") not in CANONICAL_CATEGORIES
            or manifest.get("comparison") != "root_and_categories_exact"):
        _reason(reasons, "REFERENCE_INCOMPATIBLE", "unsupported reference hash/comparison contract")
    events = [row for _, row in _event_rows(reference_rows)]
    actions = capsule.get("events", [])
    if not isinstance(actions, list):
        _reason(reasons, "CAPSULE_EVENT_STREAM_INVALID", "capsule events is not a list")
        return
    for action in actions:
        if not isinstance(action, dict):
            _reason(reasons, "CAPSULE_EVENT_STREAM_INVALID", "capsule contains a malformed action")
            continue
        if action.get("type") in {"key_down", "key_up"}:
            wanted_phase = "down" if action["type"] == "key_down" else "up"
            matches = [row for row in events if row.get("event") == "keyboard_event_consumed"
                       and row.get("session_id") == capsule.get("session_id")
                       and row.get("key") == action.get("key")
                       and row.get("phase") == wanted_phase
                       and row.get("tick") == action.get("tick")
                       and row.get("frame") == action.get("frame")
                       and row.get("consumed") is True]
        elif action.get("type") in {"mouse_move", "mouse_button_down", "mouse_button_up"}:
            wanted_event_type = {
                "mouse_move": "motion_consumed",
                "mouse_button_down": "button_down_consumed",
                "mouse_button_up": "button_up_consumed",
            }[action["type"]]
            wanted_button = "none" if action["type"] == "mouse_move" else action.get("button")
            matches = [row for row in events if row.get("event") == "mouse_input"
                       and row.get("session_id") == capsule.get("session_id")
                       and row.get("stage") == "EVENT_CONSUMED_BY_GAME_INPUT"
                       and row.get("event_type") == wanted_event_type
                       and row.get("button") == wanted_button
                       and row.get("x_window_logical") == action.get("x")
                       and row.get("y_window_logical") == action.get("y")
                       and row.get("tick") == action.get("tick")
                       and row.get("frame") == action.get("frame")
                       and row.get("accepted") is True
                       and row.get("source") == "automatia_game_window_sdl"]
        else:
            matches = []
        if len(matches) != 1:
            _reason(reasons, "REFERENCE_INCOMPATIBLE",
                    f"source timeline does not contain exactly one authentic consumed action sequence={action.get('sequence')}")


def _verify_events(capsule: dict[str, Any], timeline: list[dict[str, Any]],
                   manifest: dict[str, Any], reasons: list[dict[str, str]]) -> None:
    indexed = _event_rows(timeline)
    named = [(i, e) for i, e in indexed if e.get("event", "").startswith("mcp_action_stream_")]
    started = [(i, e) for i, e in named if e.get("event") == "mcp_action_stream_replay_started"]
    queued = [(i, e) for i, e in named if e.get("event") == "mcp_action_stream_replay_queued"]
    if len(started) != 1:
        _reason(reasons, "PLAYBACK_START_MISSING", f"expected exactly one playback-start record, found {len(started)}")
    else:
        _, record = started[0]
        focus_fields = ["ui_ready", "game_window_focused", "focus_state_fresh",
                        "sdl_keyboard_focus_matches_game_window", "sdl_window_input_focus"]
        if any(record.get(field) is not True for field in focus_fields):
            _reason(reasons, "FOCUS_NOT_CONFIRMED", "playback start lacks positive fresh UI/SDL focus evidence")
        if record.get("native_foreground_check_required") is True and (
                record.get("native_foreground_check_available") is not True
                or record.get("native_foreground_matches_game_window") is not True):
            _reason(reasons, "FOCUS_NOT_CONFIRMED", "required native foreground focus evidence is missing or negative")
        expected = capsule.get("events", [])
        if (record.get("event_count") != len(expected)
                or record.get("recorded_session_id") != capsule.get("session_id")):
            _reason(reasons, "PLAYBACK_STREAM_MISMATCH", "playback start event_count differs from capsule")

    queue_events = [(i, e) for i, e in named if e.get("event") == "mcp_action_stream_replay_queued"]
    if len(queue_events) != 1:
        _reason(reasons, "PLAYBACK_QUEUE_MISMATCH", f"expected one MCP playback queue record, found {len(queue_events)}")
    elif queue_events[0][1].get("recorded_session_id") != capsule.get("session_id"):
        _reason(reasons, "PLAYBACK_STREAM_MISMATCH", "queued action stream session does not match capsule")
    if len(queued) == 1 and len(started) == 1 and queued[0][0] >= started[0][0]:
        _reason(reasons, "PLAYBACK_START_ORDER", "playback activation did not follow the validated queue record")

    allowed_names = {
        "mcp_action_stream_replay_queued", "mcp_action_stream_replay_started",
        "mcp_action_stream_event_queued", "mcp_action_stream_event_dispatched",
        "mcp_action_stream_event_consumed", "mcp_action_stream_event_rejected",
        "mcp_action_stream_replay_cancelled", "mcp_action_stream_replay_blocked",
        "mcp_action_stream_playback_terminal",
    }
    for _, record in named:
        if record.get("event") not in allowed_names:
            _reason(reasons, "UNEXPECTED_PLAYBACK_EVIDENCE",
                    f"unexpected MCP action-stream event {record.get('event')!r}")

    # Source-tagged replay input is independently accounted in addition to the
    # correlated MCP dispatch/consumption records. Unknown replay-origin input
    # event kinds are not allowed to disappear from the final event count.
    for _, record in indexed:
        if (record.get("source") == "automatia_action_stream_replay"
                and record.get("event") not in {
                    "keyboard_input", "mcp_action_stream_event_queued",
                    "mcp_action_stream_event_dispatched", "mcp_action_stream_event_consumed",
                }):
            _reason(reasons, "UNEXPECTED_REPLAY_INPUT",
                    f"unexpected replay-origin input evidence {record.get('event')!r}")

    expected_events = capsule.get("events")
    if not isinstance(expected_events, list) or not expected_events:
        _reason(reasons, "CAPSULE_EVENT_STREAM_INVALID", "capsule action stream is missing or empty")
        expected_events = []
    sequences = [e.get("sequence") for e in expected_events if isinstance(e, dict)]
    if (len(sequences) != len(expected_events)
            or any(type(sequence) is not int or sequence < 1 for sequence in sequences)
            or any(left >= right for left, right in zip(sequences, sequences[1:]))):
        _reason(reasons, "CAPSULE_EVENT_STREAM_INVALID", "capsule action sequence IDs are missing, duplicated, or unordered")

    for event_name in ("mcp_action_stream_event_queued",
                       "mcp_action_stream_event_dispatched",
                       "mcp_action_stream_event_consumed"):
        actual = [(i, e) for i, e in named if e.get("event") == event_name]
        if len(actual) != len(expected_events):
            _reason(reasons, "EVENT_ACCOUNTING_MISMATCH",
                    f"{event_name} count {len(actual)} != required {len(expected_events)}")
        for position, action in enumerate(expected_events):
            if not isinstance(action, dict):
                continue
            if position >= len(actual):
                continue
            index, record = actual[position]
            expected_type = action.get("type")
            is_consumed = event_name.endswith("consumed")
            expected_tick = action.get("tick")
            if record.get("sequence") != action.get("sequence") or record.get("type") != expected_type:
                _reason(reasons, "EVENT_ORDER_MISMATCH",
                        f"{event_name} order/identity mismatch at expected sequence={action.get('sequence')}")
            if action.get("key") is not None and record.get("key") != action.get("key"):
                _reason(reasons, "EVENT_IDENTITY_MISMATCH", f"key mismatch for sequence={action.get('sequence')}")
            if expected_type == "mouse_move" or expected_type in {
                    "mouse_button_down", "mouse_button_up"}:
                if (record.get("x") != action.get("x")
                        or record.get("y") != action.get("y")):
                    _reason(reasons, "EVENT_IDENTITY_MISMATCH",
                            f"mouse coordinates mismatch for sequence={action.get('sequence')}")
                if (expected_type != "mouse_move"
                        and record.get("button") != action.get("button")):
                    _reason(reasons, "EVENT_IDENTITY_MISMATCH",
                            f"mouse button mismatch for sequence={action.get('sequence')}")
            if event_name.endswith("queued") or event_name.endswith("dispatched"):
                observed = record.get("tick")
                valid_tick_pair = type(expected_tick) is int and type(capsule.get("checkpoint_tick")) is int
                if (observed != expected_tick or record.get("timing_aligned") is not True
                        or record.get("expected_source_tick") != expected_tick
                        or record.get("expected_source_frame") != action.get("frame")
                        or record.get("checkpoint_tick") != capsule.get("checkpoint_tick")
                        or not valid_tick_pair
                        or record.get("checkpoint_relative_offset") != (expected_tick - capsule["checkpoint_tick"] if valid_tick_pair else None)):
                    _reason(reasons, "EVENT_TICK_MISMATCH",
                            f"sequence={action.get('sequence')} expected dispatch tick={expected_tick}, observed={observed}")
            if is_consumed:
                if record.get("source") != "automatia_action_stream_replay":
                    _reason(reasons, "CONSUMPTION_EVIDENCE_MISSING",
                            f"sequence={action.get('sequence')} lacks replay-origin SDL consumption evidence")
                consumed_tick = record.get("tick")
                contract = manifest.get("event_contract")
                if not isinstance(contract, dict):
                    contract = {}
                    _reason(reasons, "REFERENCE_INCOMPATIBLE", "event contract is not an object")
                delta = contract.get("consumption_tick_delta_max")
                minimum = contract.get("consumption_tick_delta_min")
                if type(consumed_tick) is not int or type(expected_tick) is not int:
                    _reason(reasons, "CONSUMPTION_EVIDENCE_MISSING", f"sequence={action.get('sequence')} has no valid consumption tick")
                elif type(minimum) is not int or type(delta) is not int or not minimum <= consumed_tick - expected_tick <= delta:
                    _reason(reasons, "CONSUMPTION_TICK_MISMATCH",
                            f"sequence={action.get('sequence')} consumed at tick={consumed_tick}, expected tick={expected_tick} plus allowed delta [{minimum},{delta}]")
                dispatches = [(di, d) for di, d in named if d.get("event") == "mcp_action_stream_event_dispatched"
                              and d.get("sequence") == action.get("sequence")]
                if len(dispatches) != 1 or index <= dispatches[0][0]:
                    _reason(reasons, "CONSUMPTION_ORDER_MISMATCH", f"sequence={action.get('sequence')} consumption did not follow its single dispatch")
                if (record.get("timing_aligned") is not True
                        or record.get("expected_source_tick") != expected_tick
                        or record.get("expected_source_frame") != action.get("frame")
                        or record.get("checkpoint_tick") != capsule.get("checkpoint_tick")
                        or type(expected_tick) is not int
                        or type(capsule.get("checkpoint_tick")) is not int
                        or record.get("checkpoint_relative_offset") != (expected_tick - capsule["checkpoint_tick"] if type(expected_tick) is int and type(capsule.get("checkpoint_tick")) is int else None)
                        or (type(consumed_tick) is int and type(expected_tick) is int
                            and record.get("consumption_tick_delta") != consumed_tick - expected_tick)):
                    _reason(reasons, "CONSUMPTION_TICK_MISMATCH", f"sequence={action.get('sequence')} consumption not marked timing-aligned")
    expected_keyboard_events = [action for action in expected_events
                                if isinstance(action, dict)
                                and action.get("type") in {"key_down", "key_up"}]
    replay_inputs = [e for _, e in indexed if e.get("event") == "keyboard_input"
                     and e.get("source") == "automatia_action_stream_replay"]
    if len(replay_inputs) != len(expected_keyboard_events):
        _reason(reasons, "EVENT_ACCOUNTING_MISMATCH",
                f"replay-origin keyboard_input count {len(replay_inputs)} != required {len(expected_keyboard_events)}")
    for actual, action in zip(replay_inputs, expected_keyboard_events):
        if not isinstance(action, dict):
            continue
        phase = "down" if action.get("type") == "key_down" else "up"
        if (actual.get("key") != action.get("key") or actual.get("phase") != phase
                or actual.get("tick") != action.get("tick")):
            _reason(reasons, "EVENT_IDENTITY_MISMATCH",
                    f"replay-origin keyboard input does not match sequence={action.get('sequence')}")
    for _, event in named:
        if event.get("event") in {"mcp_action_stream_event_rejected", "mcp_action_stream_replay_cancelled",
                                   "mcp_action_stream_replay_blocked"}:
            _reason(reasons, "PLAYBACK_FAILED", f"playback reported {event.get('event')}: {event.get('reason', 'no reason')}")
    terminals = [(i, e) for i, e in named if e.get("event") == "mcp_action_stream_playback_terminal"]
    if len(terminals) != 1:
        _reason(reasons, "PLAYBACK_TERMINAL_MISSING", f"expected exactly one successful playback terminal record, found {len(terminals)}")
    else:
        _, terminal = terminals[0]
        if terminal.get("status") != "COMPLETE":
            _reason(reasons, "PLAYBACK_FAILED", f"playback terminal status is {terminal.get('status')!r}")
        expected_count = len(expected_events)
        for name in ("expected_event_count", "dispatched_event_count", "consumed_event_count"):
            if terminal.get(name) != expected_count:
                _reason(reasons, "EVENT_ACCOUNTING_MISMATCH", f"terminal {name} is not {expected_count}")
        for name in ("held_key_count", "held_button_count", "pending_release_count"):
            if terminal.get(name) != 0:
                _reason(reasons, "INPUT_NOT_CLEAN", f"terminal {name} is not zero")
    if started and terminals and terminals[0][0] <= started[0][0]:
        _reason(reasons, "PLAYBACK_TERMINAL_ORDER", "playback terminal precedes playback activation")
    if queued and terminals and terminals[0][0] <= queued[0][0]:
        _reason(reasons, "PLAYBACK_TERMINAL_ORDER", "playback terminal precedes queue activation")
    if started and terminals:
        for index, focus_event in indexed:
            focus = focus_event.get("focus")
            if (started[0][0] < index < terminals[0][0]
                    and focus_event.get("event") == "window_focus_transition"
                    and isinstance(focus, dict) and focus.get("overall_focus") is not True):
                _reason(reasons, "FOCUS_LOST_DURING_PLAYBACK",
                        f"focus loss during MCP playback at tick={focus_event.get('tick')}")


def evaluate_documents(*, capsule: dict[str, Any], manifest: dict[str, Any],
                       reference_rows: list[dict[str, Any]] | None,
                       replay_rows: list[dict[str, Any]] | None,
                       native_result: dict[str, Any] | None,
                       bridge_terminal: dict[str, Any] | None,
                       stdout_rows: list[dict[str, Any]] | None,
                       reference_hash_matches: bool = False,
                       capsule_hash_matches: bool = False) -> dict[str, Any]:
    reasons: list[dict[str, str]] = []
    if not isinstance(capsule, dict) or not isinstance(manifest, dict):
        _reason(reasons, "EVIDENCE_SCHEMA_INVALID", "capsule and coverage manifest must be JSON objects")
        return {"format": "barony-phase3e-acceptance", "version": 1,
                "status": "INCOMPLETE", "reasons": reasons,
                "required_event_sequences": [], "reference_coverage_count": 0}
    if native_result is not None and not isinstance(native_result, dict):
        _reason(reasons, "EVIDENCE_SCHEMA_INVALID", "native result must be a JSON object")
        native_result = None
    if bridge_terminal is not None and not isinstance(bridge_terminal, dict):
        _reason(reasons, "EVIDENCE_SCHEMA_INVALID", "bridge terminal receipt must be a JSON object")
        bridge_terminal = None
    if stdout_rows is not None and (not isinstance(stdout_rows, list)
            or any(not isinstance(row, dict) for row in stdout_rows)):
        _reason(reasons, "EVIDENCE_SCHEMA_INVALID", "native stdout protocol rows must be JSON objects")
        stdout_rows = None
    if reference_rows is not None and (not isinstance(reference_rows, list)
            or any(not isinstance(row, dict) for row in reference_rows)):
        _reason(reasons, "EVIDENCE_SCHEMA_INVALID", "reference timeline rows must be JSON objects")
        reference_rows = None
    if replay_rows is not None and (not isinstance(replay_rows, list)
            or any(not isinstance(row, dict) for row in replay_rows)):
        _reason(reasons, "EVIDENCE_SCHEMA_INVALID", "candidate timeline rows must be JSON objects")
        replay_rows = None
    if reference_rows is None or not reference_rows:
        _reason(reasons, "REFERENCE_EVIDENCE_MISSING", "no authentic source reference timeline was supplied")
    if reference_hash_matches is not True:
        _reason(reasons, "REFERENCE_INCOMPATIBLE", "reference timeline SHA-256 does not match coverage manifest")
    if capsule_hash_matches is not True:
        _reason(reasons, "CAPSULE_INTEGRITY_FAILURE", "capsule action-stream bytes do not match pinned identity/hash")
    if replay_rows is None or not replay_rows:
        _reason(reasons, "EVIDENCE_INCOMPLETE", "candidate replay timeline is missing")
    if native_result is None:
        _reason(reasons, "NATIVE_RESULT_MISSING", "native result document is missing")
    elif native_result.get("status") != "PASS":
        _reason(reasons, "NATIVE_RESTORE_OR_REPLAY_FAILED", f"native result status is {native_result.get('status')!r}")
    if bridge_terminal is None:
        _reason(reasons, "BRIDGE_TERMINAL_MISSING", "bridge process/session terminal receipt is missing")
    elif (bridge_terminal.get("cleanup_complete") is not True or bridge_terminal.get("process_alive") is not False
          or bridge_terminal.get("session_status") not in {"STOPPED", "EXITED"}):
        _reason(reasons, "PROCESS_CLEANUP_FAILED", "owned process/session cleanup is not positively confirmed")
    if bridge_terminal is not None:
        if (bridge_terminal.get("held_bridge_keys_before_cleanup") != []
                or bridge_terminal.get("held_bridge_buttons_before_cleanup") != []
                or bridge_terminal.get("release_commands_accepted") is not True):
            _reason(reasons, "INPUT_NOT_CLEAN", "bridge-owned input state or release command status is not positively clean")
    if stdout_rows is None:
        _reason(reasons, "EVIDENCE_INCOMPLETE", "native stdout/protocol evidence is missing or malformed")
    else:
        ready = [r for r in stdout_rows if r.get("type") == "readiness" and r.get("stage") == "UI_READY"]
        if not ready:
            _reason(reasons, "UI_READY_MISSING", "native stdout has no genuine UI_READY record")
        playback_terminal = [r for r in stdout_rows if r.get("type") == "action_stream_playback"]
        if (len(playback_terminal) == 1
                and playback_terminal[0].get("status") in {"FAILED", "CANCELLED"}):
            _reason(reasons, "PLAYBACK_FAILED",
                    f"native stdout playback terminal is {playback_terminal[0].get('status')}")
        elif len(playback_terminal) != 1 or playback_terminal[0].get("status") != "COMPLETE":
            _reason(reasons, "PLAYBACK_TERMINAL_MISSING", "native stdout lacks one successful MCP playback terminal record")
    if bridge_terminal is not None:
        if replay_rows is not None:
            starts = [e for _, e in _event_rows(replay_rows)
                      if e.get("event") == "mcp_action_stream_replay_started"]
            if len(starts) == 1 and bridge_terminal.get("session_id") != starts[0].get("owned_session_id"):
                _reason(reasons, "PROCESS_CLEANUP_FAILED", "bridge terminal receipt belongs to a different session")
        readiness = bridge_terminal.get("readiness_events", [])
        if not isinstance(readiness, list) or not any(
                isinstance(item, dict) and item.get("stage") == "UI_READY" for item in readiness):
            _reason(reasons, "UI_READY_MISSING", "bridge receipt does not confirm UI_READY")
        state = bridge_terminal.get("last_state")
        if not isinstance(state, dict):
            _reason(reasons, "FINAL_STATE_MISSING", "bridge has no final native telemetry snapshot")
        else:
            if state.get("playback_terminal_status") in {"FAILED", "CANCELLED"}:
                _reason(reasons, "PLAYBACK_FAILED",
                        f"final native state reports playback {state.get('playback_terminal_status')}")
            elif state.get("playback_terminal_status") != "COMPLETE":
                _reason(reasons, "PLAYBACK_TERMINAL_MISSING", "final native state does not confirm completed MCP playback")
            if state.get("playback_queue_activated") is not False:
                _reason(reasons, "PLAYBACK_QUEUE_RESIDUE", "playback queue remains active at terminal state")
            for field in ("playback_held_key_count", "playback_held_button_count", "playback_pending_consumption_count"):
                if state.get(field) != 0:
                    _reason(reasons, "INPUT_NOT_CLEAN", f"final native state {field} is not zero")
    phase_comparisons: list[dict[str, Any]] = []
    if replay_rows is not None and replay_rows:
        events = [e for _, e in _event_rows(replay_rows)]
        restored = [e for e in events if e.get("event") == "checkpoint_restored"]
        if not restored or not any(e.get("tick") == capsule.get("checkpoint_tick") for e in restored):
            _reason(reasons, "NATIVE_RESTORE_MISSING", "timeline lacks checkpoint_restored")
        completed = [e for e in events if e.get("event") == "logical_replay_completed"]
        if not completed or not any(e.get("tick") == capsule.get("failure_tick")
                                    and e.get("failure_tick") == capsule.get("failure_tick")
                                    for e in completed):
            _reason(reasons, "LOGICAL_REPLAY_INCOMPLETE", "logical replay completion is not positively recorded")
        if reference_rows:
            try:
                points = _coverage_points(manifest)
                _verify_reference_provenance(capsule, reference_rows, manifest, reasons)
                expected = _index_samples(reference_rows, points, reasons, "reference",
                                          manifest.get("hash_version"))
                actual = _index_samples(replay_rows, points, reasons, "replay",
                                        manifest.get("hash_version"))
                for key in sorted(points):
                    ref, got = expected.get(key), actual.get(key)
                    if ref is None or got is None:
                        phase_comparisons.append({"tick": key[0], "phase": key[1],
                                                  "status": "MISSING",
                                                  "reference_present": ref is not None,
                                                  "replay_present": got is not None})
                        continue
                    matches = (ref.get("hash_version") == got.get("hash_version")
                               == manifest.get("hash_version")
                               and ref.get("root_hash") == got.get("root_hash")
                               and ref.get("categories") == got.get("categories"))
                    phase_comparisons.append({"tick": key[0], "phase": key[1],
                                              "status": "MATCH" if matches else "DIVERGED",
                                              "expected_root_hash": ref.get("root_hash"),
                                              "actual_root_hash": got.get("root_hash")})
                    if not matches:
                        _reason(reasons, "STATE_DIVERGENCE",
                                f"state mismatch at tick={key[0]} phase={key[1]} expected_root={ref.get('root_hash')} actual_root={got.get('root_hash')}")
            except (TypeError, ValueError) as exc:
                _reason(reasons, "REFERENCE_COVERAGE_INVALID", str(exc))
        _verify_events(capsule, replay_rows, manifest, reasons)

    coverage_count = 0
    try:
        coverage_count = len(_coverage_points(manifest))
    except (TypeError, ValueError):
        pass
    return _deduplicate_and_classify({"format": "barony-phase3e-acceptance", "version": 1,
            "status": "INCOMPLETE", "reasons": reasons,
            "required_event_sequences": [e.get("sequence") for e in capsule.get("events", [])
                                          if isinstance(e, dict)]
                if isinstance(capsule.get("events"), list) else [],
            "reference_coverage_count": coverage_count,
            "phase_comparisons": phase_comparisons})


def _stdout_protocol(path: pathlib.Path, errors: list[dict[str, Any]] | None = None) -> list[dict[str, Any]]:
    raw = path.read_bytes()
    if len(raw) > 8 * 1024 * 1024:
        raise ValueError("native stdout exceeds the bounded 8 MiB protocol inspection limit")
    if not raw or not raw.endswith(b"\n"):
        raise ValueError("native stdout is empty or truncated (missing final newline)")
    records = []
    for number, line in enumerate(raw.splitlines(), 1):
        if not line.startswith(b"AUTOMATIA_UI "):
            continue
        try:
            row = json.loads(line[len(b"AUTOMATIA_UI "):].decode("utf-8"),
                             parse_constant=_reject_json_constant)
            if not isinstance(row, dict) or row.get("control_protocol_version") != 1:
                raise ValueError("record is not a version-1 JSON object")
        except (UnicodeDecodeError, ValueError, json.JSONDecodeError) as exc:
            if errors is None:
                raise ValueError(f"malformed AutomatiaUI protocol record at line {number}: {exc}") from exc
            payload = line[:4096]
            errors.append({"code": "MALFORMED_AUTOMATIA_UI_RECORD", "line": number,
                           "raw_length": len(line),
                           "raw_record_base64": base64.b64encode(payload).decode("ascii"),
                           "raw_record_truncated": len(line) > len(payload),
                           "detail": str(exc)[:256]})
            continue
        records.append(row)
    return records


def evaluate_paths(repo_root: pathlib.Path, capsule_actions_path: pathlib.Path,
                   coverage_path: pathlib.Path, candidate_timeline_path: pathlib.Path,
                   native_result_path: pathlib.Path, bridge_terminal_path: pathlib.Path,
                   stdout_path: pathlib.Path,
                   session_manifest_path: pathlib.Path | None = None) -> dict[str, Any]:
    reasons: list[dict[str, str]] = []
    capsule_bytes = None
    capsule: Any = None
    manifest: Any = None
    reference_rows = replay_rows = stdout_rows = None
    native_result = bridge_terminal = None
    reference_hash_matches = capsule_hash_matches = False
    stdout_parse_errors: list[dict[str, Any]] = []

    def load(label: str, path: pathlib.Path, loader):
        try:
            return loader(path)
        except (OSError, ValueError, TypeError, KeyError, json.JSONDecodeError) as exc:
            _reason(reasons, "EVIDENCE_INCOMPLETE", f"{label}: {type(exc).__name__}: {exc}")
            return None

    try:
        capsule_bytes = capsule_actions_path.read_bytes()
        capsule = json.loads(capsule_bytes, parse_constant=_reject_json_constant)
    except (OSError, ValueError, TypeError, json.JSONDecodeError) as exc:
        _reason(reasons, "EVIDENCE_INCOMPLETE", f"capsule action stream: {type(exc).__name__}: {exc}")

    manifest = load("coverage manifest", coverage_path, _read_json)
    if isinstance(manifest, dict):
        if capsule_bytes is not None:
            capsule_hash_matches = hashlib.sha256(capsule_bytes).hexdigest().lower() == str(
                manifest.get("action_stream_sha256", "")).lower()
        if (manifest.get("format") != FORMAT
                or manifest.get("version") != REFERENCE_COVERAGE_VERSION):
            _reason(reasons, "REFERENCE_COVERAGE_INVALID", "unsupported reference coverage manifest")
        try:
            relative_reference = pathlib.Path(manifest["reference_timeline"])
            if relative_reference.is_absolute() or ".." in relative_reference.parts:
                raise ValueError("reference timeline path must remain repository-relative")
            reference_path = (repo_root / relative_reference).resolve(strict=True)
            resolved_root = repo_root.resolve(strict=True)
            if not reference_path.is_relative_to(resolved_root):
                raise ValueError("reference timeline path escapes the repository root")
            if not manifest.get("reference_run_id") or manifest["reference_run_id"] not in relative_reference.parts:
                raise ValueError("reference timeline path is not bound to its declared source run")
            reference_bytes = reference_path.read_bytes()
            reference_rows = _read_jsonl(reference_path)
            reference_hash_matches = hashlib.sha256(reference_bytes).hexdigest().lower() == str(
                manifest.get("reference_timeline_sha256", "")).lower()
        except (OSError, ValueError, TypeError, KeyError, json.JSONDecodeError) as exc:
            _reason(reasons, "REFERENCE_EVIDENCE_MISSING", f"reference timeline: {type(exc).__name__}: {exc}")

    replay_rows = load("candidate timeline", candidate_timeline_path, _read_jsonl)
    native_result = load("native result", native_result_path, _read_json)
    bridge_terminal = load("bridge terminal", bridge_terminal_path, _read_json)
    stdout_rows = load("native stdout", stdout_path,
                       lambda path: _stdout_protocol(path, stdout_parse_errors))
    for parse_error in stdout_parse_errors:
        _reason(reasons, "EVIDENCE_PARSE_FAILED", json.dumps(parse_error, sort_keys=True))

    if isinstance(capsule, dict) and isinstance(manifest, dict):
        result = evaluate_documents(
            capsule=capsule, manifest=manifest,
            reference_rows=reference_rows, replay_rows=replay_rows,
            native_result=native_result, bridge_terminal=bridge_terminal,
            stdout_rows=stdout_rows,
            reference_hash_matches=reference_hash_matches,
            capsule_hash_matches=capsule_hash_matches)
    else:
        result = {"format": "barony-phase3e-acceptance", "version": 1,
                  "status": "INCOMPLETE", "reasons": [],
                  "required_event_sequences": [], "reference_coverage_count": 0,
                  "phase_comparisons": []}
    result["reasons"].extend(reasons)
    result["native_stdout_protocol_errors"] = stdout_parse_errors
    try:
        if session_manifest_path is None:
            _reason(result["reasons"], "SESSION_EVIDENCE_MANIFEST_MISSING",
                    "production acceptance requires a canonical per-session evidence manifest")
        else:
            try:
                session_manifest = _read_json(session_manifest_path)
                # The source paths are supplied by the owned session, while the manifest
                # must independently repeat and hash-bind those same inputs.
                manifest_capsule = session_manifest.get("capsule", {})
                capsule_dir_rel = manifest_capsule.get("source_path")
                capsule_directory = (repo_root / capsule_dir_rel).resolve(strict=True)
                executable_path = _resolve_manifest_file(repo_root, session_manifest.get("executable"), "executable")
                fixture_path = _resolve_manifest_file(repo_root, session_manifest.get("fixture"), "recording-room fixture")
                capsule_start = {
                    name: value.get("sha256_at_start")
                    for name, value in (manifest_capsule.get("component_stability") or {}).items()
                    if isinstance(value, dict)
                }
                reference_path = (repo_root / pathlib.Path(manifest["reference_timeline"])).resolve(strict=True)
                if not isinstance(bridge_terminal, dict):
                    raise ValueError("owned bridge terminal receipt is missing")
                if (bridge_terminal.get("session_id") != session_manifest.get("session_id")
                        or bridge_terminal.get("session_status") not in {"STOPPED", "EXITED", "FAILED", "TIMEOUT"}):
                    _reason(result["reasons"], "PROCESS_CLEANUP_FAILED",
                            "session manifest does not bind to a cleaned terminal session")
                result["reasons"].extend(_validate_session_manifest(
                    repo_root, session_manifest, session_manifest_path,
                    session_id=str(bridge_terminal.get("session_id", "")),
                    executable_path=executable_path, capsule_directory=capsule_directory,
                    capsule_sha256_at_start=capsule_start, fixture_path=fixture_path,
                    fixture_sha256_at_stage=str((session_manifest.get("fixture") or {}).get("sha256_at_stage", "")),
                    coverage_path=coverage_path, candidate_timeline_path=candidate_timeline_path,
                    native_result_path=native_result_path, bridge_terminal_path=bridge_terminal_path,
                    stdout_path=stdout_path, bridge_terminal=bridge_terminal))
                if reference_path != (repo_root / session_manifest.get("reference", {}).get("timeline", {}).get("path", "")).resolve(strict=True):
                    _reason(result["reasons"], "EVIDENCE_MANIFEST_INCONSISTENT",
                            "session manifest reference timeline differs from the pinned coverage manifest")
            except (OSError, ValueError, TypeError, KeyError, json.JSONDecodeError) as exc:
                _reason(result["reasons"], "SESSION_EVIDENCE_MANIFEST_INCOMPLETE",
                        f"canonical session manifest is missing, malformed, or unsafe: {exc}")
    except (OSError, ValueError, TypeError, KeyError, json.JSONDecodeError) as exc:
        _reason(result["reasons"], "SESSION_EVIDENCE_MANIFEST_INCOMPLETE", str(exc))
    return _deduplicate_and_classify(result)


def evaluate_protected_session(repo_root: pathlib.Path,
                               session_manifest_path: pathlib.Path | None) -> dict[str, Any]:
    """Re-evaluate one explicitly selected canonical replay session for CTest.

    All evidence paths are taken from that session's canonical manifest and then
    revalidated by ``evaluate_paths``. This entrypoint never searches for or
    selects historical evidence.
    """
    root = repo_root.resolve(strict=True)
    if session_manifest_path is None:
        return {
            "format": "barony-phase3e-acceptance",
            "version": 1,
            "status": "BLOCKED",
            "acceptance_evaluator_status": "INCOMPLETE",
            "reasons": [{
                "code": "SESSION_EVIDENCE_MANIFEST_MISSING",
                "detail": "set AUTOMATIA_PHASE3E_SESSION_MANIFEST to the exact canonical replay-session manifest",
            }],
            "required_event_sequences": [],
            "reference_coverage_count": 0,
            "phase_comparisons": [],
        }

    try:
        supplied_manifest = pathlib.Path(session_manifest_path)
        if not supplied_manifest.is_absolute():
            raise ValueError("protected CTest requires an explicitly supplied absolute session-manifest path")
        manifest_path = supplied_manifest.resolve(strict=True)
        if (not manifest_path.is_relative_to(root)
                or not manifest_path.is_file()
                or manifest_path.name != "phase3e_session_manifest.json"):
            raise ValueError("selected evidence is not a project-local canonical Phase 3E session manifest")
        session_manifest = _read_json(manifest_path)
        if not isinstance(session_manifest, dict):
            raise ValueError("canonical session manifest must be a JSON object")

        capsule = session_manifest.get("capsule")
        capsule_relative = capsule.get("source_path") if isinstance(capsule, dict) else None
        capsule_path = pathlib.PurePosixPath(capsule_relative) if isinstance(capsule_relative, str) else None
        if (capsule_path is None or capsule_path.is_absolute()
                or ".." in capsule_path.parts or not capsule_path.parts):
            raise ValueError("canonical session manifest has no safe, explicit capsule directory")
        capsule_directory = (root / pathlib.Path(*capsule_path.parts)).resolve(strict=True)
        if not capsule_directory.is_relative_to(root) or not capsule_directory.is_dir():
            raise ValueError("selected capsule directory is not a project-local directory")

        reference = session_manifest.get("reference")
        evidence = session_manifest.get("evidence")
        if not isinstance(reference, dict) or not isinstance(evidence, dict):
            raise ValueError("canonical session manifest omits reference or replay evidence roles")

        coverage_path = _resolve_manifest_file(
            root, reference.get("coverage_manifest"), "coverage manifest")
        candidate_timeline_path = _resolve_manifest_file(
            root, evidence.get("candidate_timeline"), "candidate timeline")
        native_result_path = _resolve_manifest_file(
            root, evidence.get("native_result"), "native result")
        bridge_terminal_path = _resolve_manifest_file(
            root, evidence.get("bridge_terminal"), "bridge terminal receipt")
        stdout_path = _resolve_manifest_file(
            root, evidence.get("native_stdout"), "native stdout")

        result = evaluate_paths(
            root,
            capsule_directory / "mcp_actions.json",
            coverage_path,
            candidate_timeline_path,
            native_result_path,
            bridge_terminal_path,
            stdout_path,
            manifest_path,
        )
        evaluator_status = result.get("status", "INCOMPLETE")
        result["acceptance_evaluator_status"] = evaluator_status
        result["protected_session_manifest"] = _repo_relative(manifest_path, root)

        # Preserve terminal process outcomes as first-class protected-test
        # verdicts. The complete evaluator result and reasons remain attached.
        native_result = _read_json(native_result_path)
        bridge_terminal = _read_json(bridge_terminal_path)
        native_status = native_result.get("status") if isinstance(native_result, dict) else None
        terminal_status = bridge_terminal.get("session_status") if isinstance(bridge_terminal, dict) else None
        if native_status == "TIMEOUT" or terminal_status == "TIMEOUT":
            result["status"] = "TIMEOUT"
        elif native_status in ("CRASH", "CRASHED") or terminal_status in ("CRASH", "CRASHED"):
            result["status"] = "CRASH"
        elif evaluator_status == "PASS":
            result["status"] = "PASS"
        elif evaluator_status == "FAIL":
            result["status"] = "FAIL"
        else:
            result["status"] = "BLOCKED"
        return result
    except (OSError, ValueError, TypeError, KeyError, json.JSONDecodeError) as exc:
        return {
            "format": "barony-phase3e-acceptance",
            "version": 1,
            "status": "BLOCKED",
            "acceptance_evaluator_status": "INCOMPLETE",
            "reasons": [{
                "code": "SESSION_EVIDENCE_MANIFEST_INCOMPLETE",
                "detail": f"{type(exc).__name__}: {exc}",
            }],
            "required_event_sequences": [],
            "reference_coverage_count": 0,
            "phase_comparisons": [],
        }


def run_session_acceptance(*, repo_root: pathlib.Path, session_id: str,
                           executable_path: pathlib.Path, executable_sha256_at_start: str,
                           capsule_directory: pathlib.Path, capsule_sha256_at_start: dict[str, str],
                           fixture_path: pathlib.Path, fixture_sha256_at_stage: str,
                           coverage_path: pathlib.Path, candidate_timeline_path: pathlib.Path,
                           native_result_path: pathlib.Path, bridge_terminal_path: pathlib.Path,
                           stdout_path: pathlib.Path, session_manifest_output: pathlib.Path,
                           result_output: pathlib.Path,
                           native_evidence_resolution_error: str | None = None) -> dict[str, Any]:
    """Build, validate, evaluate, and exclusively persist one session verdict."""
    session_manifest = build_session_manifest(
        repo_root=repo_root, session_id=session_id, executable_path=executable_path,
        executable_sha256_at_start=executable_sha256_at_start,
        capsule_directory=capsule_directory, fixture_path=fixture_path,
        capsule_sha256_at_start=capsule_sha256_at_start,
        fixture_sha256_at_stage=fixture_sha256_at_stage,
        coverage_path=coverage_path, candidate_timeline_path=candidate_timeline_path,
        native_result_path=native_result_path, bridge_terminal_path=bridge_terminal_path,
        stdout_path=stdout_path,
        native_evidence_resolution_error=native_evidence_resolution_error)
    _write_json_exclusive(session_manifest_output, session_manifest)
    result = evaluate_paths(repo_root, capsule_directory / "mcp_actions.json", coverage_path,
                            candidate_timeline_path, native_result_path, bridge_terminal_path,
                            stdout_path, session_manifest_output)
    result["session_id"] = session_id
    result["session_manifest"] = {
        "path": _repo_relative(session_manifest_output, repo_root),
        "sha256": _sha256(session_manifest_output),
    }
    result["evaluator"] = {
        "path": "tools/automatia_phase3e_acceptance.py",
        "version": 1,
        "sha256": _sha256(pathlib.Path(__file__).resolve()),
    }
    result["executable_sha256"] = executable_sha256_at_start
    result["reference_timeline_sha256"] = session_manifest.get("reference", {}).get("timeline", {}).get("sha256")
    result["evaluated_at_utc"] = datetime.datetime.now(datetime.timezone.utc).isoformat()
    _write_result_exclusive(result_output, result)
    return result


def _write_json_exclusive(path: pathlib.Path, document: dict[str, Any]) -> None:
    _publish_json_exclusive(path, document)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo-root", type=pathlib.Path)
    parser.add_argument("--capsule-actions", type=pathlib.Path)
    parser.add_argument("--coverage", type=pathlib.Path)
    parser.add_argument("--candidate-timeline", type=pathlib.Path)
    parser.add_argument("--native-result", type=pathlib.Path)
    parser.add_argument("--bridge-terminal", type=pathlib.Path)
    parser.add_argument("--stdout", type=pathlib.Path)
    parser.add_argument("--session-manifest", type=pathlib.Path)
    parser.add_argument("--output", type=pathlib.Path)
    parser.add_argument(
        "--protected-ctest", action="store_true",
        help="revalidate only AUTOMATIA_PHASE3E_SESSION_MANIFEST for protected CTest")
    args = parser.parse_args()

    if args.protected_ctest:
        repo_root = (args.repo_root or pathlib.Path(__file__).resolve().parents[1]).resolve()
        manifest_value = os.environ.get("AUTOMATIA_PHASE3E_SESSION_MANIFEST")
        output_value = os.environ.get("AUTOMATIA_PHASE3E_RESULT_OUTPUT")
        if manifest_value and not output_value:
            result = {
                "format": "barony-phase3e-acceptance", "version": 1,
                "status": "BLOCKED", "acceptance_evaluator_status": "INCOMPLETE",
                "reasons": [{
                    "code": "ACCEPTANCE_RESULT_PATH_MISSING",
                    "detail": "set AUTOMATIA_PHASE3E_RESULT_OUTPUT to a new absolute path for the revalidated verdict",
                }],
                "required_event_sequences": [], "reference_coverage_count": 0,
                "phase_comparisons": [],
            }
        else:
            result = evaluate_protected_session(
                repo_root,
                pathlib.Path(manifest_value) if manifest_value else None,
            )

        if output_value:
            output_path = pathlib.Path(output_value)
            if not output_path.is_absolute():
                result["status"] = "BLOCKED"
                result.setdefault("reasons", []).append({
                    "code": "ACCEPTANCE_RESULT_PATH_INVALID",
                    "detail": "AUTOMATIA_PHASE3E_RESULT_OUTPUT must be an explicit absolute path",
                })
            else:
                try:
                    _write_result_exclusive(output_path, result)
                except OSError as exc:
                    result["status"] = "BLOCKED"
                    result.setdefault("reasons", []).append({
                        "code": "ACCEPTANCE_RESULT_NOT_PERSISTED",
                        "detail": f"{type(exc).__name__}: {exc}; existing result files are never replaced",
                    })
        print(json.dumps(result, sort_keys=True))
        return 0 if result.get("status") == "PASS" else 2 if result.get("status") == "BLOCKED" else 1

    required_paths = (
        args.repo_root, args.capsule_actions, args.coverage, args.candidate_timeline,
        args.native_result, args.bridge_terminal, args.stdout,
        args.session_manifest, args.output,
    )
    if any(path is None for path in required_paths):
        parser.error("standard evaluation requires --repo-root, all evidence paths, --session-manifest, and --output")
    result = evaluate_paths(args.repo_root, args.capsule_actions, args.coverage,
                            args.candidate_timeline, args.native_result,
                            args.bridge_terminal, args.stdout, args.session_manifest)
    # Preserve every prior result/evidence file. The evaluator never replaces
    # an existing output, even when the computed result is FAIL or INCOMPLETE.
    _write_result_exclusive(args.output, result)
    print(json.dumps(result, sort_keys=True))
    return 0 if result["status"] == "PASS" else 1


def _write_result_exclusive(path: pathlib.Path, result: dict[str, Any]) -> None:
    """Create a result only if absent. Never replace prior evidence."""
    _publish_json_exclusive(path, result)


def _publish_json_exclusive(path: pathlib.Path, document: dict[str, Any]) -> None:
    """Publish a complete fsynced JSON file atomically without replacing evidence."""
    temporary = path.with_name(path.name + ".partial-" + uuid.uuid4().hex)
    try:
        with temporary.open("x", encoding="utf-8", newline="\n") as output:
            output.write(json.dumps(document, indent=2, sort_keys=True, allow_nan=False) + "\n")
            output.flush()
            import os
            os.fsync(output.fileno())
        # Hard-link creation is atomic and fails if the final name already exists.
        # Therefore readers see either no verdict or one complete verdict, never a
        # partially written file or a replacement of earlier evidence.
        os.link(temporary, path)
    finally:
        try:
            temporary.unlink(missing_ok=True)
        except OSError:
            pass


if __name__ == "__main__":
    raise SystemExit(main())
