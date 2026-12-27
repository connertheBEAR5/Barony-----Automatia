#!/usr/bin/env python3
"""Windows-first command-line runner for unattended Automatia tests.

The runner deliberately stays small and dependency-free.  It launches already
defined test processes with argv lists (never a shell command), preserves their
logs/evidence, and translates process/evidence outcomes into stable exit codes.
It does not emulate Barony or provide GUI input.
"""

from __future__ import annotations

import argparse
import datetime as _datetime
import json
import math
import os
import socket
import ctypes
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import uuid
from typing import Any, Dict, Iterable, List, Optional, Sequence, Tuple


RUNNER_VERSION = 1
STARTUP_REPORT_VERSION = 1
STARTUP_PHASES = (
    "PROCESS_LAUNCHED", "GAME_INITIALIZED", "NETWORK_INITIALIZED", "CONNECT_STARTED",
    "CONNECTED", "IDENTITY_ASSIGNED", "PLAYER_SLOT_ASSIGNED", "MAP_LOAD_STARTED",
    "MAP_LOADED", "SNAPSHOT_RECEIVED", "MAP_READY", "REPLAY_READY",
)
DEFINITION_VERSION = 1
SUITE_VERSION = 1
RESULT_VERSION = 1
STEAM_SESSION_DESCRIPTOR_VERSION = 1
STEAM_SESSION_RESULT_VERSION = 1
NETWORK_SESSION_DESCRIPTOR_VERSION = 1
NETWORK_SESSION_RESULT_VERSION = 1
AUTOMATIA_MAX_PLAYER_SLOTS = 15
AUTOMATIA_MAX_REMOTE_CLIENTS = AUTOMATIA_MAX_PLAYER_SLOTS - 1
STEAM_SAFE_TOKEN_CHARACTERS = frozenset(
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._:-"
)
STEAM_SESSION_ALIASES = {"HOST": "STEAM_HOST", "CLIENT": "STEAM_CLIENT_1"}
NETWORK_SESSION_ALIASES = {"HOST": "LAN_HOST", "CLIENT": "LAN_CLIENT_1"}

STATUS_PASS = "PASS"
STATUS_EXPECTED_FAIL = "EXPECTED_FAIL"
STATUS_SKIPPED = "SKIPPED"
STATUS_FAIL = "FAIL"
STATUS_ERROR = "ERROR"
STATUS_RUNNER_INTERNAL_ERROR = "RUNNER_INTERNAL_ERROR"
STATUS_INCOMPATIBLE = "INCOMPATIBLE"
STATUS_TIMEOUT = "TIMEOUT"
STATUS_ABORTED = "ABORTED"
STATUS_CRASH = "CRASH"
STATUS_REQUIREMENT_NOT_AVAILABLE = "REQUIREMENT_NOT_AVAILABLE"

EXIT_PASS = 0
EXIT_FAIL = 1
EXIT_CONFIG = 2
EXIT_CRASH = 3
EXIT_TIMEOUT = 4
EXIT_INCOMPATIBLE = 5
EXIT_ERROR = 6
EXIT_REQUIREMENT_NOT_AVAILABLE = 7

ALLOWED_TYPES = {"replay", "capsule", "automation", "native", "multiplayer"}
ALLOWED_CLASSIFICATIONS = {
    "HEADLESS", "GRAPHICAL", "INTERACTIVE", "VR", "VR_SYNTHETIC",
    "VR_RUNTIME", "VR_HEADSET_REQUIRED",
    "MULTIPLAYER_LOCAL", "MULTIPLAYER_HEADLESS", "MULTIPLAYER_STEAM", "MULTIPLAYER_SCALE",
    "MULTIPLAYER_LAN", "MULTIPLAYER_WAN",
}
ALLOWED_RESULT_MODES = {"process_exit", "evidence"}
MAX_FAILURE_MARKERS = 16
MAX_FAILURE_MARKER_LENGTH = 256
WINDOWS_EXCEPTION_EXIT_CODES = frozenset({
    0xC0000005,  # access violation
    0xC0000006,  # in-page error
    0xC000001D,  # illegal instruction
    0xC000008C,  # array bounds exceeded
    0xC0000094,  # integer divide by zero
    0xC0000095,  # integer overflow
    0xC0000096,  # privileged instruction
    0xC00000FD,  # stack overflow
    0xC0000374,  # heap corruption
    0xC0000409,  # fail-fast / stack buffer overrun
    0xC0000602,  # fail-fast exception
})
ALLOWED_GAME_STATUSES = {
    STATUS_PASS,
    STATUS_FAIL,
    STATUS_ERROR,
    STATUS_INCOMPATIBLE,
    STATUS_TIMEOUT,
    STATUS_ABORTED,
    STATUS_REQUIREMENT_NOT_AVAILABLE,
}

ALLOWED_EXPECTED_STATUSES = (ALLOWED_GAME_STATUSES - {STATUS_PASS}) | {
    "SERVER_CRASH", "CLIENT_CRASH",
}
KNOWN_RUNNER_STATUSES = ALLOWED_GAME_STATUSES | {
    STATUS_PASS, STATUS_EXPECTED_FAIL, STATUS_SKIPPED, STATUS_CRASH, STATUS_RUNNER_INTERNAL_ERROR,
    "SERVER_CRASH", "CLIENT_CRASH", "SERVER_STARTUP_TIMEOUT", "CONNECTION_TIMEOUT",
    "JOIN_TIMEOUT", "LATE_JOIN_READINESS_TIMEOUT", "SESSION_TIMEOUT", "SHUTDOWN_TIMEOUT",
}


class RunnerConfigError(Exception):
    """A definition, suite, or command-line configuration error."""


class RunnerIntegrityError(Exception):
    """A generated result contradicted its process/console contract."""


class SteamSessionEvidenceUnavailable(Exception):
    """A future live Steam participant has not supplied required evidence."""


def utc_now() -> _datetime.datetime:
    return _datetime.datetime.now(_datetime.timezone.utc)


def iso_now() -> str:
    return utc_now().isoformat(timespec="milliseconds").replace("+00:00", "Z")


def process_resource_sample(process: subprocess.Popen) -> Dict[str, Any]:
    """Return best-effort Windows process metrics without adding a dependency."""
    if os.name != "nt" or process.poll() is not None:
        return {}


    try:
        class _FileTime(ctypes.Structure):
            _fields_ = [("low", ctypes.c_uint32), ("high", ctypes.c_uint32)]

        class _MemoryCounters(ctypes.Structure):
            _fields_ = [
                ("cb", ctypes.c_uint32), ("page_fault_count", ctypes.c_uint32),
                ("peak_working_set_size", ctypes.c_size_t),
                ("working_set_size", ctypes.c_size_t),
                ("quota_peak_paged_pool_usage", ctypes.c_size_t),
                ("quota_paged_pool_usage", ctypes.c_size_t),
                ("quota_peak_non_paged_pool_usage", ctypes.c_size_t),
                ("quota_non_paged_pool_usage", ctypes.c_size_t),
                ("pagefile_usage", ctypes.c_size_t),
                ("peak_pagefile_usage", ctypes.c_size_t),
            ]

        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        psapi = ctypes.WinDLL("psapi", use_last_error=True)
        access = 0x0400 | 0x0010  # PROCESS_QUERY_INFORMATION | PROCESS_VM_READ
        handle = kernel32.OpenProcess(access, False, process.pid)
        if not handle:
            return {}
        try:
            counters = _MemoryCounters()
            counters.cb = ctypes.sizeof(counters)
            if not psapi.GetProcessMemoryInfo(
                    handle, ctypes.byref(counters), ctypes.sizeof(counters)):
                return {}
            created, exited, kernel_time, user_time = (_FileTime(), _FileTime(), _FileTime(), _FileTime())
            cpu_seconds = None
            if kernel32.GetProcessTimes(handle, ctypes.byref(created), ctypes.byref(exited),
                                       ctypes.byref(kernel_time), ctypes.byref(user_time)):
                kernel_ticks = (kernel_time.high << 32) | kernel_time.low
                user_ticks = (user_time.high << 32) | user_time.low
                cpu_seconds = round((kernel_ticks + user_ticks) / 10_000_000.0, 3)
            sample = {
                "pid": process.pid,
                "working_set_bytes": int(counters.working_set_size),
            }
            if cpu_seconds is not None:
                sample["cpu_seconds"] = cpu_seconds
            return sample
        finally:
            kernel32.CloseHandle(handle)
    except (AttributeError, OSError, TypeError, ValueError):
        return {}


def startup_report_for_state(state: Dict[str, Any]) -> Dict[str, Any]:
    events = state.get("phase_events", {})
    samples = state.get("resource_samples", [])
    working_sets = [item["working_set_bytes"] for item in samples
                    if isinstance(item.get("working_set_bytes"), int)]
    cpu_values = [item["cpu_seconds"] for item in samples
                  if isinstance(item.get("cpu_seconds"), (int, float))]
    report = {
        "startup_report_version": STARTUP_REPORT_VERSION,
        "runner_version": RUNNER_VERSION,
        "role": state.get("role"),
        "participant": state.get("participant"),
        "pid": state["process"].pid if state.get("process") is not None else None,
        "command": state.get("command") or [],
        "started_at": state.get("launched_at"),
        "finished_at": state.get("finished_at"),
        "phase_timestamps": {
            phase: events.get(phase, {}).get("observed_at") for phase in STARTUP_PHASES
        },
        "phase_observations": events,
        "unobserved_phases": [phase for phase in STARTUP_PHASES if phase not in events],
        "resource": {
            "sample_count": len(samples),
            "samples": samples,
            "peak_working_set_bytes": max(working_sets) if working_sets else None,
            "peak_working_set_mb": round(max(working_sets) / (1024 * 1024), 1)
            if working_sets else None,
            "last_cpu_seconds": cpu_values[-1] if cpu_values else None,
        },
    }
    if state.get("started_monotonic") is not None and state.get("finished_monotonic") is not None:
        report["elapsed_seconds"] = round(
            state["finished_monotonic"] - state["started_monotonic"], 3)
    else:
        report["elapsed_seconds"] = None
    return report


def read_json(path: Path) -> Dict[str, Any]:
    try:
        with path.open("r", encoding="utf-8") as stream:
            value = json.load(stream)
    except (OSError, ValueError) as exc:
        raise RunnerConfigError(f"cannot read JSON {path}: {exc}") from exc
    if not isinstance(value, dict):
        raise RunnerConfigError(f"JSON root must be an object: {path}")
    return value


def write_json(path: Path, value: Dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    with temporary.open("w", encoding="utf-8", newline="\n") as stream:
        json.dump(value, stream, indent=2, sort_keys=True)
        stream.write("\n")
    temporary.replace(path)


def validate_steam_safe_token(value: Any, field: str, source: str) -> str:
    if not isinstance(value, str) or not value or len(value) > 128:
        raise RunnerConfigError(f"{field} must be a non-empty string of at most 128 characters in {source}")
    if any(character not in STEAM_SAFE_TOKEN_CHARACTERS for character in value):
        raise RunnerConfigError(f"{field} contains unsupported characters in {source}")
    return value


def validate_steam_session_descriptor(value: Dict[str, Any], source: str) -> Dict[str, Any]:
    if not isinstance(value, dict):
        raise RunnerConfigError(f"Steam session descriptor must be an object in {source}")
    if value.get("steam_test_session_version") != STEAM_SESSION_DESCRIPTOR_VERSION:
        raise RunnerConfigError(
            f"unsupported or missing steam_test_session_version in {source}; "
            f"supported version is {STEAM_SESSION_DESCRIPTOR_VERSION}"
        )
    normalized = dict(value)
    for field in ("test_id", "session_id", "build_revision", "scenario"):
        normalized[field] = validate_steam_safe_token(value.get(field), field, source)
    role = value.get("role")
    if role not in STEAM_SESSION_ALIASES:
        raise RunnerConfigError(f"role must be HOST or CLIENT in {source}")
    normalized["role"] = role
    expected_alias = STEAM_SESSION_ALIASES[role]
    if value.get("participant_alias") != expected_alias:
        raise RunnerConfigError(
            f"participant_alias must be {expected_alias!r} for role {role!r} in {source}"
        )
    normalized["participant_alias"] = expected_alias
    if value.get("expected_remote_participants") != 1:
        raise RunnerConfigError(f"expected_remote_participants must be exactly 1 in {source}")
    normalized["expected_remote_participants"] = 1
    for field, expected in (
        ("transport", "STEAM"),
        ("privacy", "INVISIBLE"),
        ("automation_protocol_version", 1),
        ("network_replay_version", 1),
        ("bug_capsule_version", 1),
    ):
        if value.get(field) != expected:
            raise RunnerConfigError(f"{field} must be {expected!r} in {source}")
        normalized[field] = expected
    if "created_at" in value:
        normalized["created_at"] = validate_steam_safe_token(value["created_at"], "created_at", source)
    return normalized


def create_steam_session_descriptor(options: argparse.Namespace) -> int:
    role = options.role
    descriptor = {
        "steam_test_session_version": STEAM_SESSION_DESCRIPTOR_VERSION,
        "test_id": options.test_id,
        "session_id": options.session_id or "steam-session-" + uuid.uuid4().hex[:12],
        "build_revision": options.build_revision,
        "scenario": options.scenario,
        "role": role,
        "participant_alias": options.participant_alias or STEAM_SESSION_ALIASES[role],
        "expected_remote_participants": 1,
        "transport": "STEAM",
        "privacy": "INVISIBLE",
        "automation_protocol_version": 1,
        "network_replay_version": 1,
        "bug_capsule_version": 1,
        "created_at": iso_now(),
    }
    descriptor = validate_steam_session_descriptor(descriptor, "command line")
    output = Path(options.output).resolve()
    write_json(output, descriptor)
    print(f"steam-session descriptor: PASS ({output})")
    print(json.dumps({
        "steam_test_session_version": descriptor["steam_test_session_version"],
        "test_id": descriptor["test_id"],
        "session_id": descriptor["session_id"],
        "build_revision": descriptor["build_revision"],
        "scenario": descriptor["scenario"],
        "role": descriptor["role"],
        "participant_alias": descriptor["participant_alias"],
        "expected_remote_participants": descriptor["expected_remote_participants"],
        "transport": descriptor["transport"],
        "privacy": descriptor["privacy"],
    }, indent=2, sort_keys=True))
    return EXIT_PASS


def validate_steam_relative_evidence(value: Any, field: str, source: str) -> str:
    if not isinstance(value, str) or not value or "\\" in value or value.startswith("/"):
        raise RunnerConfigError(f"{field} must be a relative slash-separated path in {source}")
    parts = value.split("/")
    if any(part in {"", ".", ".."} for part in parts):
        raise RunnerConfigError(f"{field} contains an unsafe path in {source}")
    if any(character not in STEAM_SAFE_TOKEN_CHARACTERS and character != "/"
           for character in value):
        raise RunnerConfigError(f"{field} contains unsupported path characters in {source}")
    return value


def load_steam_session_artifact(directory: Path, expected_role: str) -> Dict[str, Any]:
    directory = directory.resolve()
    artifact_path = directory / "steam_session_result.json"
    if not artifact_path.is_file():
        raise SteamSessionEvidenceUnavailable(f"missing steam_session_result.json for {expected_role}")
    artifact = read_json(artifact_path)
    source = str(artifact_path)
    if artifact.get("steam_session_result_version") != STEAM_SESSION_RESULT_VERSION:
        raise RunnerConfigError(
            f"unsupported or missing steam_session_result_version in {source}; "
            f"supported version is {STEAM_SESSION_RESULT_VERSION}"
        )
    session = validate_steam_session_descriptor(artifact.get("session"), source)
    if session["role"] != expected_role:
        raise RunnerConfigError(f"Steam artifact role does not match {expected_role} in {source}")
    participant = artifact.get("participant")
    if not isinstance(participant, dict):
        raise RunnerConfigError(f"participant must be an object in {source}")
    if participant.get("role") != expected_role or participant.get("participant_alias") != STEAM_SESSION_ALIASES[expected_role]:
        raise RunnerConfigError(f"participant identity does not match {expected_role} in {source}")
    if artifact.get("transport") != "STEAM" or artifact.get("privacy") != "INVISIBLE":
        raise RunnerConfigError(f"Steam artifact transport/privacy boundary is invalid in {source}")
    evidence = artifact.get("evidence")
    if not isinstance(evidence, dict):
        raise SteamSessionEvidenceUnavailable(f"missing evidence map for {expected_role}")
    evidence_paths = {}
    for field in ("result", "metadata", "timeline"):
        relative = validate_steam_relative_evidence(evidence.get(field), f"evidence.{field}", source)
        candidate = (directory / Path(relative)).resolve()
        try:
            candidate.relative_to(directory)
        except ValueError as exc:
            raise RunnerConfigError(f"evidence.{field} escapes its result directory in {source}") from exc
        if not candidate.is_file():
            raise SteamSessionEvidenceUnavailable(f"missing {field} evidence for {expected_role}")
        evidence_paths[field] = relative
    status = artifact.get("status")
    if status not in KNOWN_RUNNER_STATUSES:
        raise RunnerConfigError(f"unsupported Steam artifact status {status!r} in {source}")
    return {
        "status": status,
        "session": session,
        "role": expected_role,
        "participant_alias": STEAM_SESSION_ALIASES[expected_role],
        "evidence": evidence_paths,
    }


def verify_steam_session(options: argparse.Namespace) -> int:
    try:
        host = load_steam_session_artifact(Path(options.host_results), "HOST")
        client = load_steam_session_artifact(Path(options.client_results), "CLIENT")
    except SteamSessionEvidenceUnavailable as exc:
        verification = {
            "steam_session_verification_version": STEAM_SESSION_RESULT_VERSION,
            "status": STATUS_REQUIREMENT_NOT_AVAILABLE,
            "message": str(exc),
        }
        if options.output:
            write_json(Path(options.output).resolve(), verification)
        print(json.dumps(verification, indent=2, sort_keys=True))
        return EXIT_REQUIREMENT_NOT_AVAILABLE

    core_fields = ("test_id", "session_id", "build_revision", "scenario", "transport", "privacy")
    mismatches = []
    for field in core_fields:
        if host["session"][field] != client["session"][field]:
            mismatches.append(field)
    if options.session_descriptor:
        descriptor = validate_steam_session_descriptor(
            read_json(Path(options.session_descriptor).resolve()), options.session_descriptor
        )
        for field in core_fields:
            if descriptor[field] != host["session"][field]:
                mismatches.append("descriptor." + field)

    status = STATUS_PASS
    message = "two-party Steam artifacts match the private session contract"
    if mismatches:
        status = STATUS_INCOMPATIBLE
        message = "Steam artifacts disagree on: " + ", ".join(sorted(set(mismatches)))
    elif host["status"] != STATUS_PASS or client["status"] != STATUS_PASS:
        status = host["status"] if host["status"] != STATUS_PASS else client["status"]
        message = "both Steam participant artifacts must be PASS before M11 gameplay acceptance"
    verification = {
        "steam_session_verification_version": STEAM_SESSION_RESULT_VERSION,
        "status": status,
        "message": message,
        "test_id": host["session"]["test_id"],
        "session_id": host["session"]["session_id"],
        "build_revision": host["session"]["build_revision"],
        "scenario": host["session"]["scenario"],
        "expected_remote_participants": 1,
        "transport": "STEAM",
        "privacy": "INVISIBLE",
        "participants": [
            {"role": host["role"], "participant_alias": host["participant_alias"], "status": host["status"]},
            {"role": client["role"], "participant_alias": client["participant_alias"], "status": client["status"]},
        ],
        "evidence_checks": {"host": host["evidence"], "client": client["evidence"]},
    }
    if options.output:
        write_json(Path(options.output).resolve(), verification)
    print(json.dumps(verification, indent=2, sort_keys=True))
    return status_exit_code(status)


def validate_network_session_descriptor(value: Dict[str, Any], source: str) -> Dict[str, Any]:
    if not isinstance(value, dict):
        raise RunnerConfigError(f"network session descriptor must be an object in {source}")
    if value.get("network_test_session_version") != NETWORK_SESSION_DESCRIPTOR_VERSION:
        raise RunnerConfigError(
            f"unsupported or missing network_test_session_version in {source}; "
            f"supported version is {NETWORK_SESSION_DESCRIPTOR_VERSION}"
        )
    normalized = dict(value)
    for field in ("test_id", "session_id", "build_revision", "scenario", "build_config"):
        normalized[field] = validate_steam_safe_token(value.get(field), field, source)
    role = value.get("role")
    if role not in NETWORK_SESSION_ALIASES:
        raise RunnerConfigError(f"role must be HOST or CLIENT in {source}")
    normalized["role"] = role
    expected_alias = NETWORK_SESSION_ALIASES[role]
    if value.get("participant_alias") != expected_alias:
        raise RunnerConfigError(
            f"participant_alias must be {expected_alias!r} for role {role!r} in {source}"
        )
    normalized["participant_alias"] = expected_alias
    if value.get("expected_clients") != 1:
        raise RunnerConfigError(f"expected_clients must be exactly 1 in {source}")
    normalized["expected_clients"] = 1
    transport = value.get("transport")
    if transport not in {"LAN", "WAN"}:
        raise RunnerConfigError(f"transport must be LAN or WAN in {source}")
    normalized["transport"] = transport
    port = value.get("port")
    if not isinstance(port, int) or isinstance(port, bool) or not 1024 <= port <= 65535:
        raise RunnerConfigError(f"port must be an integer in 1024..65535 in {source}")
    normalized["port"] = port
    for field, expected in (
        ("privacy", "DIRECT"),
        ("automation_protocol_version", 1),
        ("network_replay_version", 1),
        ("bug_capsule_version", 1),
    ):
        if value.get(field) != expected:
            raise RunnerConfigError(f"{field} must be {expected!r} in {source}")
        normalized[field] = expected
    if "created_at" in value:
        normalized["created_at"] = validate_steam_safe_token(value["created_at"], "created_at", source)
    return normalized


def _network_descriptor_from_options(options: argparse.Namespace, repo_root: Path,
                                    role: str, port: int) -> Dict[str, Any]:
    test_id = validate_steam_safe_token(options.test_id, "test_id", "command line")
    build_config = validate_steam_safe_token(options.config, "build_config", "command line")
    revision = options.build_revision or build_revision(repo_root)
    descriptor = {
        "network_test_session_version": NETWORK_SESSION_DESCRIPTOR_VERSION,
        "test_id": test_id,
        "session_id": options.session_id or "network-session-" + uuid.uuid4().hex[:12],
        "build_revision": revision,
        "build_config": build_config,
        "scenario": options.scenario,
        "role": role,
        "participant_alias": NETWORK_SESSION_ALIASES[role],
        "expected_clients": 1,
        "transport": options.transport.upper(),
        "privacy": "DIRECT",
        "port": port,
        "automation_protocol_version": 1,
        "network_replay_version": 1,
        "bug_capsule_version": 1,
        "created_at": iso_now(),
    }
    return validate_network_session_descriptor(descriptor, "command line")


def _network_relative_path(value: Any, field: str, source: str) -> str:
    return validate_steam_relative_evidence(value, field, source)


def load_network_session_artifact(directory: Path, expected_role: str) -> Dict[str, Any]:
    directory = directory.resolve()
    artifact_path = directory / "network_session_result.json"
    if not artifact_path.is_file():
        raise RunnerConfigError(f"missing network_session_result.json for {expected_role}: {directory}")
    artifact = read_json(artifact_path)
    source = str(artifact_path)
    if artifact.get("network_session_result_version") != NETWORK_SESSION_RESULT_VERSION:
        raise RunnerConfigError(
            f"unsupported or missing network_session_result_version in {source}; "
            f"supported version is {NETWORK_SESSION_RESULT_VERSION}"
        )
    session = validate_network_session_descriptor(artifact.get("session"), source)
    if session["role"] != expected_role:
        raise RunnerConfigError(f"network artifact role does not match {expected_role} in {source}")
    participant = artifact.get("participant")
    if not isinstance(participant, dict):
        raise RunnerConfigError(f"participant must be an object in {source}")
    expected_alias = NETWORK_SESSION_ALIASES[expected_role]
    if participant.get("role") != expected_role or participant.get("participant_alias") != expected_alias:
        raise RunnerConfigError(f"participant identity does not match {expected_role} in {source}")
    if artifact.get("transport") != session["transport"] or artifact.get("privacy") != "DIRECT":
        raise RunnerConfigError(f"network artifact transport/privacy boundary is invalid in {source}")
    endpoint = artifact.get("endpoint")
    if not isinstance(endpoint, dict) or endpoint.get("port") != session["port"]:
        raise RunnerConfigError(f"network artifact endpoint does not match the descriptor in {source}")
    evidence = artifact.get("evidence")
    if not isinstance(evidence, dict):
        raise RunnerConfigError(f"missing evidence map for {expected_role} in {source}")
    evidence_paths = {}
    required_evidence = (
        "result", "metadata", "progress", "timeline", "network_timeline",
        "network_replay", "logical_replay",
    )
    for field in required_evidence:
        relative = _network_relative_path(evidence.get(field), f"evidence.{field}", source)
        candidate = (directory / Path(relative)).resolve()
        try:
            candidate.relative_to(directory)
        except ValueError as exc:
            raise RunnerConfigError(f"evidence.{field} escapes its result directory in {source}") from exc
        if not candidate.is_file():
            raise RunnerConfigError(f"missing {field} evidence for {expected_role} in {source}")
        evidence_paths[field] = relative
    if evidence.get("bug_capsule") is not None:
        relative = _network_relative_path(evidence["bug_capsule"], "evidence.bug_capsule", source)
        candidate = (directory / Path(relative)).resolve()
        try:
            candidate.relative_to(directory)
        except ValueError as exc:
            raise RunnerConfigError(f"evidence.bug_capsule escapes its result directory in {source}") from exc
        if not candidate.is_file():
            raise RunnerConfigError(f"missing bug capsule evidence for {expected_role} in {source}")
        evidence_paths["bug_capsule"] = relative
    status = artifact.get("status")
    if status not in KNOWN_RUNNER_STATUSES:
        raise RunnerConfigError(f"unsupported network artifact status {status!r} in {source}")
    return {
        "status": status,
        "session": session,
        "role": expected_role,
        "participant_alias": expected_alias,
        "player_slot": participant.get("player_slot"),
        "evidence": evidence_paths,
    }


def _network_result(directory: Path, descriptor: Dict[str, Any], role: str,
                    status: str, evidence: Dict[str, str], message: str,
                    player_slot: Optional[int] = None, **fields: Any) -> Dict[str, Any]:
    result = {
        "network_session_result_version": NETWORK_SESSION_RESULT_VERSION,
        "status": status,
        "message": message,
        "session": descriptor,
        "participant": {
            "role": role,
            "participant_alias": NETWORK_SESSION_ALIASES[role],
            "player_slot": player_slot,
        },
        "transport": descriptor["transport"],
        "privacy": "DIRECT",
        "endpoint": {"port": descriptor["port"]},
        "evidence": evidence,
    }
    result.update(fields)
    return result


def _network_existing_evidence(directory: Path) -> Dict[str, str]:
    names = {
        "result": "result.json", "metadata": "metadata.json", "progress": "progress.jsonl",
        "timeline": "timeline.jsonl", "network_timeline": "network_timeline.jsonl",
        "network_replay": "network_replay.json", "logical_replay": "logical_replay.json",
    }
    evidence = {key: name for key, name in names.items() if (directory / name).is_file()}
    capsule = directory / "bug-capsule" / "manifest.json"
    if capsule.is_file():
        evidence["bug_capsule"] = "bug-capsule/manifest.json"
    return evidence


def run_external_network_participant(options: argparse.Namespace, role: str) -> int:
    repo_root = Path(options.repo_root or Path(__file__).resolve().parents[1]).resolve()
    results_root = Path(options.results_dir or (repo_root / "automatia-tests" / "results"))
    if not results_root.is_absolute():
        results_root = (repo_root / results_root).resolve()
    test_id = validate_steam_safe_token(options.test_id, "test_id", "command line")
    preflight_directory = unique_run_directory(results_root, f"network-{role.lower()}-{test_id}")
    if not options.allow_external_network:
        result = {
            "network_session_result_version": NETWORK_SESSION_RESULT_VERSION,
            "status": STATUS_REQUIREMENT_NOT_AVAILABLE,
            "message": "external network requires explicit --allow-external-network; no process or listener was started",
            "role": role,
            "participant_alias": NETWORK_SESSION_ALIASES[role],
            "requires_second_machine": True,
            "requires_external_network": True,
            "process_started": False,
        }
        write_json(preflight_directory / "network_preflight_result.json", result)
        print(json.dumps(result, indent=2, sort_keys=True))
        return EXIT_REQUIREMENT_NOT_AVAILABLE

    if role == "CLIENT" and not options.session_descriptor:
        raise RunnerConfigError("network-client requires --session-descriptor from the host")
    if options.transport not in {"lan", "wan"}:
        raise RunnerConfigError("--transport must be lan or wan")
    if not isinstance(options.port, int) or not 1024 <= options.port <= 65535:
        raise RunnerConfigError("--port must be an integer in 1024..65535")
    if options.timeout <= 0 or not math.isfinite(options.timeout):
        raise RunnerConfigError("--timeout must be finite and positive")
    if role == "CLIENT" and options.server_port is not None and not 1024 <= options.server_port <= 65535:
        raise RunnerConfigError("--server-port must be an integer in 1024..65535")

    run_directory = preflight_directory
    descriptor_path = Path(options.session_descriptor).resolve() if options.session_descriptor else None
    if role == "HOST":
        descriptor = _network_descriptor_from_options(options, repo_root, role, options.port)
        descriptor_path = Path(options.session_descriptor_out).resolve() if options.session_descriptor_out else (
            run_directory / "network_session_descriptor.json"
        )
        write_json(descriptor_path, descriptor)
    else:
        descriptor = validate_network_session_descriptor(read_json(descriptor_path), str(descriptor_path))
        if descriptor["role"] != "HOST":
            raise RunnerConfigError("network-client descriptor must be a HOST descriptor")
        if descriptor["test_id"] != test_id:
            raise RunnerConfigError("network-client test ID does not match the host descriptor")
        if descriptor["transport"] != options.transport.upper():
            raise RunnerConfigError("network-client transport does not match the host descriptor")
        if options.server_port is not None and options.server_port != descriptor["port"]:
            raise RunnerConfigError("network-client server port does not match the host descriptor")
        local_revision = build_revision(repo_root)
        if local_revision != descriptor["build_revision"]:
            incompatible = _network_result(
                run_directory,
                dict(descriptor, role="CLIENT", participant_alias=NETWORK_SESSION_ALIASES["CLIENT"]),
                role,
                STATUS_INCOMPATIBLE,
                {},
                "client build revision does not match the host descriptor",
                player_slot=1,
                local_build_revision=local_revision,
            )
            write_json(run_directory / "network_session_result.json", incompatible)
            print(json.dumps({"status": STATUS_INCOMPATIBLE, "message": incompatible["message"]}, indent=2))
            return EXIT_INCOMPATIBLE
        descriptor = dict(descriptor, role="CLIENT", participant_alias=NETWORK_SESSION_ALIASES["CLIENT"])
        write_json(run_directory / "network_session_descriptor.json", descriptor)

    data_dir = Path(options.data_dir or repo_root).resolve()
    build_dir = Path(options.build_dir or "build-codex-master")
    if not build_dir.is_absolute():
        build_dir = (repo_root / build_dir).resolve()
    if not data_dir.is_dir():
        raise RunnerConfigError(f"data directory is unavailable: {data_dir}")
    replacements = {
        "repo_root": str(repo_root), "build_dir": str(build_dir), "config": options.config,
        "run_root": str(run_directory), "session_root": str(run_directory),
        "data_dir": str(data_dir), "python": sys.executable,
    }
    executable = Path(resolve_executable({"executable": options.executable}, replacements, repo_root)[0])
    port = descriptor["port"]
    bind_address = options.bind_address
    if not isinstance(bind_address, str) or not bind_address.strip():
        raise RunnerConfigError("--bind-address must be non-empty")
    command = [str(executable), "--headless", "--LAN", "--nosteam"]
    if role == "HOST":
        command.append("--autostart")
    command.extend([
        f"--bind={bind_address}", f"--port={port}", f"-datadir={data_dir}",
        "--automatia-network-role=" + ("server" if role == "HOST" else "client"),
        f"--automatia-network-port={port}", "--automatia-network-clients=1",
        f"--automatia-network-scenario={options.scenario}",
        f"--automatia-network-output={run_directory}",
        f"--automatia-network-timeout-ms={max(100, int(options.timeout * 1000))}",
        f"--automatia-network-transport={options.transport}",
        "--automatia-network-allow-external",
        f"--automatia-network-bind-address={bind_address}",
    ])
    if role == "CLIENT":
        command.extend([
            "--automatia-network-client-index=1",
            f"--automatia-network-server-address={options.server_address}",
        ])
    write_json(run_directory / "command.json", {
        "runner_version": RUNNER_VERSION, "argv": command, "cwd": str(data_dir), "shell": False,
        "role": role, "participant_alias": NETWORK_SESSION_ALIASES[role],
        "transport": descriptor["transport"], "port": port,
        "requires_second_machine": True, "requires_external_network": True,
        "allow_external_network": True, "timeout_seconds": options.timeout,
    })
    stdout_path, stderr_path = run_directory / "stdout.log", run_directory / "stderr.log"
    environment = os.environ.copy()
    environment.update(AUTOMATIA_RUN_ID=run_directory.name,
                       AUTOMATIA_RESULTS_DIRECTORY=str(run_directory),
                       AUTOMATIA_SESSION_DIRECTORY=str(run_directory),
                       AUTOMATIA_PARTICIPANT=NETWORK_SESSION_ALIASES[role])
    process: Optional[subprocess.Popen[str]] = None
    process_exit: Optional[int] = None
    timed_out = False
    started_at = iso_now()
    started_monotonic = time.monotonic()
    observed_progress = 0
    process_error: Optional[str] = None
    with stdout_path.open("w", encoding="utf-8", errors="replace", newline="") as stdout_stream, \
            stderr_path.open("w", encoding="utf-8", errors="replace", newline="") as stderr_stream:
        try:
            process = subprocess.Popen(command, cwd=str(data_dir), env=environment, shell=False,
                                       stdout=stdout_stream, stderr=stderr_stream, text=True)
            deadline = time.monotonic() + options.timeout
            while process.poll() is None and time.monotonic() < deadline:
                records = progress_records(run_directory / "progress.jsonl", NETWORK_SESSION_ALIASES[role])
                for record in records[observed_progress:]:
                    print(json.dumps({"event": record.get("event"), "participant": record.get("participant"),
                                      "server_tick": record.get("server_tick"), "player_slot": record.get("assigned_player_slot")},
                                     sort_keys=True))
                observed_progress = len(records)
                time.sleep(0.2)
            if process.poll() is None:
                timed_out = True
                terminate_process(process)
            process_exit = process.poll()
        except (OSError, ValueError) as exc:
            process_error = str(exc)
    evidence = _network_existing_evidence(run_directory)
    native_result, native_error = load_evidence_result(run_directory / "result.json")
    if process_error:
        status, message = STATUS_ERROR, f"network participant could not start: {process_error}"
    elif timed_out:
        status, message = STATUS_TIMEOUT, "network participant exceeded its timeout"
    elif native_error:
        status, message = STATUS_ERROR, native_error
    elif native_result and native_result.get("status") != STATUS_PASS:
        status, message = native_result["status"], native_result.get("reason", native_result["status"])
    elif process_exit != 0:
        status, message = STATUS_CRASH, f"network participant exited with code {process_exit}"
    else:
        status, message = STATUS_PASS, "network participant completed with PASS evidence"
    result = _network_result(run_directory, descriptor, role, status, evidence, message,
                             player_slot=None if role == "HOST" else 1,
                             process_started=process is not None, process_exit_code=process_exit,
                             timed_out=timed_out, command=command, stdout="stdout.log", stderr="stderr.log",
                             started_at=started_at, finished_at=iso_now(),
                             elapsed_seconds=round(time.monotonic() - started_monotonic, 3))
    write_json(run_directory / "network_session_result.json", result)
    write_json(run_directory / "runner_result.json", {
        "runner_result_version": RUNNER_VERSION, "test": descriptor["test_id"],
        "classification": "MULTIPLAYER_" + descriptor["transport"], "status": status,
        "run_directory": str(run_directory), "process_started": process is not None,
        "process_exit_code": process_exit, "message": message,
        "network_session_result": str(run_directory / "network_session_result.json"),
    })
    print(json.dumps({"status": status, "role": role, "participant_alias": NETWORK_SESSION_ALIASES[role],
                      "session_id": descriptor["session_id"], "transport": descriptor["transport"],
                      "result_directory": str(run_directory)}, indent=2, sort_keys=True))
    return status_exit_code(status)


def verify_network_session(options: argparse.Namespace) -> int:
    try:
        host = load_network_session_artifact(Path(options.host_results), "HOST")
        client = load_network_session_artifact(Path(options.client_results), "CLIENT")
    except RunnerConfigError as exc:
        verification = {
            "network_session_verification_version": NETWORK_SESSION_RESULT_VERSION,
            "status": STATUS_REQUIREMENT_NOT_AVAILABLE,
            "message": str(exc),
        }
        if options.output:
            write_json(Path(options.output).resolve(), verification)
        print(json.dumps(verification, indent=2, sort_keys=True))
        return EXIT_REQUIREMENT_NOT_AVAILABLE
    core_fields = ("test_id", "session_id", "build_revision", "build_config", "scenario", "transport", "port")
    mismatches = []
    for field in core_fields:
        if host["session"][field] != client["session"][field]:
            mismatches.append(field)
    if options.session_descriptor:
        descriptor = validate_network_session_descriptor(
            read_json(Path(options.session_descriptor).resolve()), options.session_descriptor
        )
        if descriptor["role"] != "HOST":
            mismatches.append("descriptor.role")
        for field in core_fields:
            if descriptor[field] != host["session"][field]:
                mismatches.append("descriptor." + field)
    status = STATUS_PASS
    message = "two-party external network artifacts match the direct transport contract"
    if mismatches:
        status = STATUS_INCOMPATIBLE
        message = "network artifacts disagree on: " + ", ".join(sorted(set(mismatches)))
    elif host["status"] != STATUS_PASS or client["status"] != STATUS_PASS:
        status = host["status"] if host["status"] != STATUS_PASS else client["status"]
        message = "both network participant artifacts must be PASS before LAN/WAN acceptance"
    verification = {
        "network_session_verification_version": NETWORK_SESSION_RESULT_VERSION,
        "status": status,
        "message": message,
        "test_id": host["session"]["test_id"], "session_id": host["session"]["session_id"],
        "build_revision": host["session"]["build_revision"], "build_config": host["session"]["build_config"],
        "scenario": host["session"]["scenario"], "expected_clients": 1,
        "transport": host["session"]["transport"], "privacy": "DIRECT", "port": host["session"]["port"],
        "participants": [
            {"role": host["role"], "participant_alias": host["participant_alias"],
             "player_slot": host["player_slot"], "status": host["status"]},
            {"role": client["role"], "participant_alias": client["participant_alias"],
             "player_slot": client["player_slot"], "status": client["status"]},
        ],
        "evidence_checks": {"host": host["evidence"], "client": client["evidence"]},
    }
    if options.output:
        write_json(Path(options.output).resolve(), verification)
    print(json.dumps(verification, indent=2, sort_keys=True))
    return status_exit_code(status)


def safe_name(value: str) -> str:
    result = "".join(character if character.isalnum() or character in "-_ ." else "_" for character in value)
    result = result.strip().replace(" ", "_")
    return result or "unnamed"


def unique_run_directory(root: Path, name: str) -> Path:
    root.mkdir(parents=True, exist_ok=True)
    stamp = utc_now().strftime("%Y%m%dT%H%M%SZ")
    for _ in range(10):
        candidate = root / f"{safe_name(name)}-{stamp}-{uuid.uuid4().hex[:10]}"
        try:
            candidate.mkdir()
            return candidate
        except FileExistsError:
            continue
    raise RunnerConfigError(f"could not allocate a unique run directory below {root}")


def expand(value: str, replacements: Dict[str, str]) -> str:
    expanded = value
    for key, replacement in replacements.items():
        expanded = expanded.replace("{" + key + "}", replacement)
    return expanded


def validate_definition(value: Dict[str, Any], source: Path) -> Dict[str, Any]:
    if value.get("automatia_test_version") != DEFINITION_VERSION:
        raise RunnerConfigError(
            f"unsupported or missing automatia_test_version in {source}; "
            f"supported version is {DEFINITION_VERSION}"
        )
    name = value.get("name")
    if not isinstance(name, str) or not name.strip():
        raise RunnerConfigError(f"test definition has no usable name: {source}")
    test_type = value.get("type", "automation")
    if test_type not in ALLOWED_TYPES:
        raise RunnerConfigError(f"unsupported test type {test_type!r} in {source}")
    classification = value.get("classification", "HEADLESS")
    if classification not in ALLOWED_CLASSIFICATIONS:
        raise RunnerConfigError(f"unsupported classification {classification!r} in {source}")
    result_mode = value.get("result_mode", "evidence" if not value.get("executable") else "process_exit")
    if result_mode not in ALLOWED_RESULT_MODES:
        raise RunnerConfigError(f"unsupported result_mode {result_mode!r} in {source}")
    arguments = value.get("arguments", [])
    if not isinstance(arguments, list) or not all(isinstance(argument, str) for argument in arguments):
        raise RunnerConfigError(f"arguments must be a string array in {source}")
    timeout = value.get("timeout_seconds", 60)
    if not isinstance(timeout, (int, float)) or isinstance(timeout, bool) or timeout <= 0:
        raise RunnerConfigError(f"timeout_seconds must be positive in {source}")
    expected_status = value.get("expected_status", STATUS_PASS)
    if expected_status not in ALLOWED_EXPECTED_STATUSES | {STATUS_PASS}:
        raise RunnerConfigError(f"unsupported expected_status {expected_status!r} in {source}")
    required = value.get("required", True)
    if not isinstance(required, bool):
        raise RunnerConfigError(f"required must be boolean in {source}")
    failure_markers = value.get("failure_markers", [])
    if (not isinstance(failure_markers, list) or len(failure_markers) > MAX_FAILURE_MARKERS
            or not all(isinstance(marker, str) and marker.strip()
                       and len(marker) <= MAX_FAILURE_MARKER_LENGTH
                       and "\n" not in marker and "\r" not in marker
                       for marker in failure_markers)
            or len(set(failure_markers)) != len(failure_markers)):
        raise RunnerConfigError(
            f"failure_markers must be a unique array of 0..{MAX_FAILURE_MARKER_LENGTH}-character strings in {source}"
        )
    normalized = dict(value, type=test_type, classification=classification, result_mode=result_mode, arguments=arguments,
                      timeout_seconds=float(timeout), expected_status=expected_status, required=required,
                      failure_markers=failure_markers)
    if classification == "MULTIPLAYER_STEAM":
        steam_probe = value.get("steam_probe", "session_lifecycle")
        if steam_probe not in {"init", "session_lifecycle"}:
            raise RunnerConfigError(f"unsupported Steam probe {steam_probe!r} in {source}")
        normalized["steam_probe"] = steam_probe
    if test_type == "multiplayer":
        normalized["session"] = validate_session(value.get("session"), source)
    return normalized


def validate_suite(value: Dict[str, Any], source: Path) -> Dict[str, Any]:
    if value.get("automatia_suite_version") != SUITE_VERSION:
        raise RunnerConfigError(
            f"unsupported or missing automatia_suite_version in {source}; supported version is {SUITE_VERSION}"
        )
    name = value.get("name")
    tests = value.get("tests")
    if not isinstance(name, str) or not name.strip() or not isinstance(tests, list) or not tests:
        raise RunnerConfigError(f"suite requires a name and non-empty tests array: {source}")
    if not all(isinstance(test, str) and test.strip() for test in tests):
        raise RunnerConfigError(f"suite tests must be non-empty strings: {source}")
    stop_on_failure = value.get("stop_on_failure", False)
    if not isinstance(stop_on_failure, bool):
        raise RunnerConfigError(f"stop_on_failure must be boolean in {source}")
    return dict(value, tests=tests, stop_on_failure=stop_on_failure)


def locate_named_file(root: Path, name: str, kind: str) -> Path:
    candidate = Path(name)
    if candidate.suffix.lower() == ".json" or candidate.parent != Path("."):
        if not candidate.is_absolute():
            candidate = (root / candidate).resolve()
    else:
        candidate = (root / (name + ".json")).resolve()
    if not candidate.is_file():
        raise RunnerConfigError(f"{kind} not found: {candidate}")
    return candidate


def resolve_executable(definition: Dict[str, Any], replacements: Dict[str, str], repo_root: Path,
                       override: Optional[str] = None) -> List[str]:
    executable = override or definition.get("executable")
    if executable is None:
        candidates = [
            Path(replacements["build_dir"]) / replacements["config"] / "barony.exe",
            Path(replacements["build_dir"]) / "barony.exe",
            repo_root / "barony.exe",
            Path(replacements["build_dir"]) / replacements["config"] / "barony",
            Path(replacements["build_dir"]) / "barony",
        ]
        for candidate in candidates:
            if candidate.is_file():
                executable = str(candidate)
                break
        if executable is None:
            raise RunnerConfigError("no Barony executable found; set executable or use --executable")
    if not isinstance(executable, str) or not executable:
        raise RunnerConfigError("executable must be a non-empty string")
    expanded = expand(executable, replacements)
    path = Path(expanded)
    if not path.is_absolute():
        path = (repo_root / path).resolve()
    if not path.is_file():
        raise RunnerConfigError(f"executable not found: {path}")
    return [str(path)]


def build_command(definition: Dict[str, Any], replacements: Dict[str, str], repo_root: Path,
                  evidence_directory: Path, executable_override: Optional[str] = None) -> List[str]:
    command = resolve_executable(definition, replacements, repo_root, executable_override)
    command.extend(expand(argument, replacements) for argument in definition.get("arguments", []))
    if definition.get("result_mode") == "evidence" and definition.get("evidence_mode") != "native":
        command.extend(["--automatia-results", str(evidence_directory)])
        if definition.get("capsule"):
            command.extend(["--automatia-capsule", expand(str(definition["capsule"]), replacements)])
        if definition.get("reference"):
            command.extend(["--automatia-reference", expand(str(definition["reference"]), replacements)])
        if definition.get("hash_interval") is not None:
            command.extend(["--automatia-hash-interval", str(definition["hash_interval"])])
        if definition.get("screenshots"):
            command.append("--automatia-screenshots")
        for assertion in definition.get("assertions", []):
            if not isinstance(assertion, str):
                raise RunnerConfigError("assertions must be a string array")
            command.extend(["--automatia-assert", expand(assertion, replacements)])
    return command


def terminate_process(process: subprocess.Popen[str]) -> None:
    if process.poll() is not None:
        return
    try:
        process.terminate()
        process.wait(timeout=2)
        return
    except (OSError, subprocess.TimeoutExpired):
        pass
    if os.name == "nt":
        try:
            subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                           check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5)
        except (OSError, subprocess.TimeoutExpired):
            pass
    else:
        try:
            process.kill()
        except OSError:
            pass
    try:
        process.wait(timeout=2)
    except subprocess.TimeoutExpired:
        pass


def status_exit_code(status: str) -> int:
    if status in {"SERVER_CRASH", "CLIENT_CRASH"}:
        return EXIT_CRASH
    if status.endswith("_TIMEOUT"):
        return EXIT_TIMEOUT
    return {
        STATUS_PASS: EXIT_PASS,
        STATUS_EXPECTED_FAIL: EXIT_PASS,
        STATUS_SKIPPED: EXIT_PASS,
        STATUS_FAIL: EXIT_FAIL,
        STATUS_INCOMPATIBLE: EXIT_INCOMPATIBLE,
        STATUS_TIMEOUT: EXIT_TIMEOUT,
        STATUS_ABORTED: EXIT_TIMEOUT,
        STATUS_CRASH: EXIT_CRASH,
        STATUS_ERROR: EXIT_ERROR,
        STATUS_REQUIREMENT_NOT_AVAILABLE: EXIT_REQUIREMENT_NOT_AVAILABLE,
        STATUS_RUNNER_INTERNAL_ERROR: EXIT_ERROR,
    }.get(status, EXIT_ERROR)


def runner_result(definition: Dict[str, Any], status: str, run_directory: Path, **fields: Any) -> Dict[str, Any]:
    result = {
        "runner_result_version": RUNNER_VERSION,
        "test": definition.get("name"),
        "type": definition.get("type"),
        "classification": definition.get("classification"),
        "required": definition.get("required", True),
        "expected_status": definition.get("expected_status", STATUS_PASS),
        "status": status,
        "run_directory": str(run_directory),
        "started_at": fields.pop("started_at", None),
        "finished_at": fields.pop("finished_at", None),
    }
    result.update(fields)
    result.setdefault("exit_code", status_exit_code(status))
    return result


def apply_expected_status(definition: Dict[str, Any], observed_status: str,
                          message: str) -> Tuple[str, str, Optional[str]]:
    """Turn an explicitly expected non-PASS result into an explicit outcome."""
    expected_status = definition.get("expected_status", STATUS_PASS)
    if expected_status == STATUS_PASS:
        return observed_status, message, None
    if observed_status == expected_status:
        return (STATUS_EXPECTED_FAIL,
                f"expected outcome {expected_status} observed: {message}",
                expected_status)
    if observed_status == STATUS_PASS:
        return (STATUS_FAIL,
                f"expected_status {expected_status} did not match actual PASS",
                expected_status)
    return (observed_status,
            f"expected_status {expected_status} did not match actual {observed_status}: {message}",
            expected_status)


def validate_result_consistency(result: Dict[str, Any], process_exit_code: Optional[int] = None) -> None:
    status = result.get("status")
    if status not in KNOWN_RUNNER_STATUSES:
        raise RunnerIntegrityError(f"result has unknown status {status!r}")
    expected_code = status_exit_code(str(status))
    recorded_code = result.get("exit_code")
    if recorded_code != expected_code:
        raise RunnerIntegrityError(
            f"status {status} requires exit code {expected_code}, result recorded {recorded_code}"
        )
    if process_exit_code is not None and result.get("process_exit_code") != process_exit_code:
        raise RunnerIntegrityError(
            f"process exit code mismatch: result={result.get('process_exit_code')} actual={process_exit_code}"
        )


def verify_result_file(result: Dict[str, Any], process_exit_code: Optional[int] = None) -> None:
    run_directory = result.get("run_directory")
    if not isinstance(run_directory, str) or not run_directory:
        raise RunnerIntegrityError("result has no run_directory")
    path = Path(run_directory) / "runner_result.json"
    if not path.is_file():
        raise RunnerIntegrityError(f"runner result artifact is missing: {path}")
    written = read_json(path)
    if written.get("runner_result_version") != RUNNER_VERSION:
        raise RunnerIntegrityError(
            f"runner result has unsupported runner_result_version: {path}"
        )
    if written.get("status") != result.get("status"):
        raise RunnerIntegrityError(
            f"console/result status mismatch: returned {result.get('status')}, file has {written.get('status')}"
        )
    validate_result_consistency(written, process_exit_code)


def validate_multiplayer_artifacts(run_directory: Path, result: Dict[str, Any],
                                   processes: Dict[str, Dict[str, Any]]) -> None:
    """Validate the session index and every participant result before PASS."""
    manifest_path = run_directory / "session_manifest.json"
    session_path = run_directory / "session_result.json"
    if not manifest_path.is_file() or not session_path.is_file():
        raise RunnerIntegrityError("multiplayer session manifest/result is missing")
    startup_report_path = run_directory / "startup_report.json"
    if not startup_report_path.is_file():
        raise RunnerIntegrityError("multiplayer startup_report.json is missing")
    startup_report = read_json(startup_report_path)
    if startup_report.get("startup_report_version") != STARTUP_REPORT_VERSION:
        raise RunnerIntegrityError("unsupported startup_report_version")
    try:
        manifest = read_json(manifest_path)
        session_result = read_json(session_path)
    except RunnerConfigError as exc:
        raise RunnerIntegrityError(str(exc)) from exc
    if manifest.get("session_manifest_version") != 1:
        raise RunnerIntegrityError("unsupported multiplayer session_manifest_version")
    if session_result.get("status") != result.get("status"):
        raise RunnerIntegrityError("session_result.json disagrees with runner_result.json")
    if manifest.get("status") != result.get("status"):
        raise RunnerIntegrityError("session_manifest.json disagrees with runner_result.json")
    if manifest.get("remote_clients") != result.get("remote_clients"):
        raise RunnerIntegrityError("session manifest remote client count disagrees")

    stages = result.get("stages")
    if isinstance(stages, list):
        if not stages:
            raise RunnerIntegrityError("verification result has no stages")
        manifest_stages = manifest.get("stages")
        if not isinstance(manifest_stages, list) or len(manifest_stages) != len(stages):
            raise RunnerIntegrityError("verification manifest does not index every stage")
        for stage in stages:
            stage_directory = Path(str(stage.get("run_directory", "")))
            if not stage_directory.is_dir():
                raise RunnerIntegrityError(f"verification stage directory is missing: {stage_directory}")
            if not (stage_directory / "runner_result.json").is_file():
                raise RunnerIntegrityError(f"verification stage result is missing: {stage_directory}")
        return

    server_ref = manifest.get("server", {}).get("runner_result")
    if result.get("status") == STATUS_PASS and (not server_ref or not Path(server_ref).is_file()):
        raise RunnerIntegrityError("successful multiplayer manifest does not reference server result")
    expected_clients = int(result.get("remote_clients", 0))
    manifest_clients = manifest.get("clients")
    if not isinstance(manifest_clients, list):
        raise RunnerIntegrityError("multiplayer manifest clients is not an array")
    if result.get("status") == STATUS_PASS and len(manifest_clients) != expected_clients:
        raise RunnerIntegrityError("successful multiplayer manifest has incomplete client references")
    if result.get("status") == STATUS_PASS:
        slots = sorted(item.get("player_slot") for item in manifest_clients)
        if slots != list(range(1, expected_clients + 1)):
            raise RunnerIntegrityError("successful multiplayer manifest has invalid client slots")

    for role, record in processes.items():
        directory = Path(str(record.get("evidence_directory", "")))
        startup_report = directory / "startup_report.json"
        if not startup_report.is_file():
            raise RunnerIntegrityError(f"participant startup report is missing: {startup_report}")
        child_result = directory / "runner_result.json"
        if not child_result.is_file():
            raise RunnerIntegrityError(f"participant runner result is missing: {child_result}")
        try:
            written = read_json(child_result)
        except RunnerConfigError as exc:
            raise RunnerIntegrityError(str(exc)) from exc
        if written.get("status") != record.get("status"):
            raise RunnerIntegrityError(f"participant {role} result status disagrees")
        validate_result_consistency(written, record.get("process_exit_code"))
        if record.get("started") and record.get("process_exit_code") is None:
            raise RunnerIntegrityError(f"participant {role} process was not reaped")
        required = ["command.json", "logs/stdout.log", "logs/stderr.log",
                    "progress.jsonl", "metadata.json"]
        if (result.get("status") == STATUS_PASS and
                (record.get("evidence_mode") == "barony" or
                 any(str(argument).startswith("--automatia-network-role=")
                     for argument in record.get("command", [])))):
            required.extend(["result.json", "timeline.jsonl", "network_timeline.jsonl",
                             "network_replay.json", "logical_replay.json", "fault_schedule.jsonl"])
        missing = [str(directory / item) for item in required if not (directory / item).is_file()]
        if missing and result.get("status") == STATUS_PASS:
            raise RunnerIntegrityError(f"participant {role} is missing artifacts: {', '.join(missing)}")


def load_evidence_result(path: Path) -> Tuple[Optional[Dict[str, Any]], Optional[str]]:
    if not path.is_file():
        return None, f"expected evidence result is missing: {path}"
    try:
        value = read_json(path)
    except RunnerConfigError as exc:
        return None, str(exc)
    if value.get("result_version") != RESULT_VERSION:
        return None, f"unsupported evidence result_version in {path}"
    status = value.get("status")
    if status not in ALLOWED_GAME_STATUSES:
        return None, f"evidence result has unsupported status {status!r}: {path}"
    return value, None


def run_definition(definition: Dict[str, Any], options: argparse.Namespace,
                   parent_directory: Optional[Path] = None) -> Tuple[int, Dict[str, Any]]:
    if definition["classification"] == "MULTIPLAYER_STEAM":
        return run_steam_definition(definition, options, parent_directory)
    if definition["type"] == "multiplayer":
        if definition["session"].get("verification") in ("record_repeat_playback", "record_repeat_capsule"):
            return run_multiplayer_verification(definition, options, parent_directory)
        return run_multiplayer_definition(definition, options, parent_directory)
    classification = definition["classification"]
    if classification == "INTERACTIVE":
        raise RunnerConfigError(
            f"{definition['name']} is classified INTERACTIVE and cannot run unattended"
        )
    repo_root = Path(options.repo_root).resolve()
    build_dir = Path(options.build_dir)
    if not build_dir.is_absolute():
        build_dir = (repo_root / build_dir).resolve()
    results_root = Path(options.results_root)
    if not results_root.is_absolute():
        results_root = (repo_root / results_root).resolve()
    base = parent_directory if parent_directory is not None else results_root
    run_directory = unique_run_directory(base, str(definition["name"]))
    if classification in {"VR", "VR_RUNTIME", "VR_HEADSET_REQUIRED"} \
            and not getattr(options, "allow_vr_runtime", False):
        started_at = iso_now()
        result = runner_result(
            definition,
            STATUS_REQUIREMENT_NOT_AVAILABLE,
            run_directory,
            started_at=started_at,
            finished_at=iso_now(),
            availability="VR runtime/headset access was not enabled for this run",
            requirement="OpenXR runtime and, for VR_HEADSET_REQUIRED, a physical HMD",
            message="VR test was not run; use --allow-vr-runtime on a machine with the required VR capability",
        )
        write_json(run_directory / "runner_result.json", result)
        verify_result_file(result)
        print(f"{definition['name']}: {STATUS_REQUIREMENT_NOT_AVAILABLE} ({run_directory})")
        return EXIT_REQUIREMENT_NOT_AVAILABLE, result
    evidence_directory = run_directory / "evidence"
    evidence_directory.mkdir()
    replacements = {
        "repo_root": str(repo_root),
        "build_dir": str(build_dir),
        "config": str(options.config),
        "run_root": str(run_directory),
        "evidence_root": str(evidence_directory),
        "python": sys.executable,
    }
    started_at = iso_now()
    started_monotonic = time.monotonic()
    timeout = float(options.timeout) if options.timeout is not None else float(definition["timeout_seconds"])
    if timeout <= 0:
        raise RunnerConfigError("--timeout must be positive")
    command = build_command(definition, replacements, repo_root, evidence_directory,
                            getattr(options, "executable", None))
    write_json(run_directory / "command.json", {
        "runner_version": RUNNER_VERSION,
        "test": definition["name"],
        "argv": command,
        "cwd": str(repo_root),
        "build_dir": str(build_dir),
        "config": str(options.config),
        "shell": False,
        "timeout_seconds": timeout,
    })
    environment = os.environ.copy()
    environment["AUTOMATIA_RUN_ID"] = run_directory.name
    environment["AUTOMATIA_RESULTS_DIRECTORY"] = str(evidence_directory)
    stdout_path = run_directory / "stdout.log"
    stderr_path = run_directory / "stderr.log"
    process_exit: Optional[int] = None
    timed_out = False
    process_error: Optional[str] = None
    try:
        with stdout_path.open("w", encoding="utf-8", errors="replace", newline="") as stdout_stream, \
                stderr_path.open("w", encoding="utf-8", errors="replace", newline="") as stderr_stream:
            process = subprocess.Popen(command, cwd=str(repo_root), env=environment, shell=False,
                                       stdout=stdout_stream, stderr=stderr_stream, text=True)
            try:
                process_exit = process.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                timed_out = True
                terminate_process(process)
                process_exit = process.poll()
    except (OSError, ValueError) as exc:
        process_error = str(exc)

    finished_at = iso_now()
    elapsed = time.monotonic() - started_monotonic
    evidence_path = evidence_directory / "result.json"
    evidence, evidence_error = load_evidence_result(evidence_path) if definition["result_mode"] == "evidence" else (None, None)
    status = STATUS_PASS
    message = "process completed successfully"
    if process_error:
        status = STATUS_ERROR
        message = f"could not start test process: {process_error}"
    elif timed_out:
        status = STATUS_TIMEOUT
        message = f"test exceeded timeout of {timeout:g} seconds"
    elif is_abnormal_process_exit(process_exit):
        status = STATUS_CRASH
        message = f"test process terminated abnormally with code {process_exit}"
    elif definition.get("failure_markers") and logs_contain_any_marker(
            (stdout_path, stderr_path), definition["failure_markers"]):
        status = STATUS_FAIL
        message = f"test reported failure output and exited with code {process_exit}"
    elif definition["result_mode"] == "evidence":
        if evidence_error:
            # Evidence-mode children are required to write a versioned result.
            # A nonzero exit without that contract remains a crash, matching the
            # existing runner self-test and M0-M12 artifact expectations.
            status = STATUS_CRASH
            message = evidence_error
        elif process_exit != 0 and evidence["status"] == STATUS_PASS:
            status = STATUS_ERROR
            message = f"test exited with code {process_exit} despite PASS evidence"
        else:
            status = str(evidence["status"])
            message = f"evidence result status is {status}"
    elif process_exit != 0:
        status = STATUS_ERROR
        message = f"test exited with code {process_exit} without a confirmed failure marker or abnormal-termination code"
    observed_status = status
    status, message, expected_observed_status = apply_expected_status(definition, observed_status, message)
    latest_tick = evidence.get("end_tick") if evidence else None
    result = runner_result(
        definition,
        status,
        run_directory,
        process_exit_code=process_exit,
        timed_out=timed_out,
        timeout_seconds=timeout,
        elapsed_seconds=round(elapsed, 3),
        started_at=started_at,
        finished_at=finished_at,
        result_path=str(evidence_path) if definition["result_mode"] == "evidence" else None,
        evidence_directory=str(evidence_directory),
        latest_tick=latest_tick,
        message=message,
        observed_status=observed_status,
        expected_observed_status=expected_observed_status,
    )
    write_json(run_directory / "runner_result.json", result)
    verify_result_file(result, process_exit)
    print(f"{definition['name']}: {status} ({run_directory})")
    return status_exit_code(status), result


def is_abnormal_process_exit(process_exit: Optional[int], platform_name: Optional[str] = None) -> bool:
    """Recognize OS-signaled exits while leaving ordinary exit codes to the test contract."""
    if process_exit is None:
        return False
    if process_exit < 0:
        return True  # POSIX signal termination.
    # Recognized Windows exception exits, not arbitrary nonzero NTSTATUS values.
    platform_name = os.name if platform_name is None else platform_name
    return platform_name == "nt" and process_exit in WINDOWS_EXCEPTION_EXIT_CODES


def logs_contain_any_marker(paths: Sequence[Path], markers: Sequence[str]) -> bool:
    """Search full captured logs in bounded memory for definition-declared markers."""
    if not markers:
        return False
    overlap_size = max(len(marker) for marker in markers) - 1
    for path in paths:
        try:
            with path.open("r", encoding="utf-8", errors="replace") as stream:
                overlap = ""
                while True:
                    chunk = stream.read(8192)
                    if not chunk:
                        break
                    combined = overlap + chunk
                    if any(marker in combined for marker in markers):
                        return True
                    overlap = combined[-overlap_size:] if overlap_size else ""
        except OSError:
            continue
    return False


def resolve_definition(name: str, options: argparse.Namespace) -> Tuple[Dict[str, Any], Path]:
    path = locate_named_file(Path(options.definitions_root).resolve(), name, "test definition")
    return validate_definition(read_json(path), path), path


def resolve_suite(name: str, options: argparse.Namespace) -> Tuple[Dict[str, Any], Path]:
    path = locate_named_file(Path(options.suites_root).resolve(), name, "suite")
    return validate_suite(read_json(path), path), path


def make_options(args: argparse.Namespace) -> argparse.Namespace:
    if not args.repo_root:
        args.repo_root = str(Path(__file__).resolve().parents[1])
    repo_root = Path(args.repo_root).resolve()
    if not args.definitions_root:
        args.definitions_root = str(repo_root / "automatia-tests" / "definitions")
    if not args.suites_root:
        args.suites_root = str(repo_root / "automatia-tests" / "suites")
    if not args.results_root:
        args.results_root = str(repo_root / "automatia-tests" / "results")
    if not args.build_dir:
        args.build_dir = str(repo_root / "build-codex-master")
    return args


def list_config(options: argparse.Namespace) -> int:
    definitions_root = Path(options.definitions_root).resolve()
    suites_root = Path(options.suites_root).resolve()
    print("Tests:")
    if definitions_root.is_dir():
        for path in sorted(definitions_root.glob("*.json")):
            try:
                definition = validate_definition(read_json(path), path)
                print(f"  {definition['name']} [{definition['type']}/{definition['classification']}]")
            except RunnerConfigError as exc:
                print(f"  {path.name}: INVALID ({exc})")
    print("Suites:")
    if suites_root.is_dir():
        for path in sorted(suites_root.glob("*.json")):
            try:
                suite = validate_suite(read_json(path), path)
                print(f"  {suite['name']} ({len(suite['tests'])} tests)")
            except RunnerConfigError as exc:
                print(f"  {path.name}: INVALID ({exc})")
    return EXIT_PASS


def aggregate_status(statuses: Iterable[str]) -> str:
    values = [STATUS_TIMEOUT if value.endswith("_TIMEOUT") else STATUS_CRASH
              if value in {"SERVER_CRASH", "CLIENT_CRASH"} else value for value in statuses]
    for status in (STATUS_RUNNER_INTERNAL_ERROR, STATUS_TIMEOUT, STATUS_CRASH,
                   STATUS_INCOMPATIBLE, STATUS_ERROR, STATUS_FAIL,
                   STATUS_REQUIREMENT_NOT_AVAILABLE):
        if status in values:
            return status
    return STATUS_PASS


def aggregate_child_results(child_results: Iterable[Dict[str, Any]]) -> str:
    unexpected: List[str] = []
    for child in child_results:
        status = str(child.get("status", STATUS_RUNNER_INTERNAL_ERROR))
        if status in {STATUS_EXPECTED_FAIL, STATUS_SKIPPED}:
            continue
        if status == STATUS_REQUIREMENT_NOT_AVAILABLE and not child.get("required", True):
            continue
        unexpected.append(status)
    return aggregate_status(unexpected)


def run_suite(suite: Dict[str, Any], options: argparse.Namespace) -> int:
    results_root = Path(options.results_root)
    if not results_root.is_absolute():
        results_root = (Path(options.repo_root).resolve() / results_root).resolve()
    suite_root = unique_run_directory(results_root, f"suite-{suite['name']}")
    suite_started_at = iso_now()
    child_results: List[Dict[str, Any]] = []
    child_exit_codes: List[int] = []
    for test_name in suite["tests"]:
        try:
            definition, _ = resolve_definition(test_name, options)
            code, result = run_definition(definition, options, parent_directory=suite_root)
        except RunnerConfigError as exc:
            code = EXIT_CONFIG
            result = {
                "runner_result_version": RUNNER_VERSION,
                "test": test_name,
                "status": STATUS_ERROR,
                "message": str(exc),
                "run_directory": str(suite_root),
            }
            print(f"{test_name}: CONFIG ERROR ({exc})", file=sys.stderr)
        child_results.append(result)
        child_exit_codes.append(code)
        try:
            validate_result_consistency(result, result.get("process_exit_code"))
            verify_result_file(result, result.get("process_exit_code"))
        except (RunnerIntegrityError, RunnerConfigError) as exc:
            result = {
                "runner_result_version": RUNNER_VERSION,
                "test": test_name,
                "required": True,
                "status": STATUS_RUNNER_INTERNAL_ERROR,
                "exit_code": EXIT_ERROR,
                "message": str(exc),
                "run_directory": str(result.get("run_directory", suite_root)),
            }
            child_results[-1] = result
            child_exit_codes[-1] = EXIT_ERROR
            print(f"{test_name}: RUNNER_INTERNAL_ERROR ({exc})", file=sys.stderr)
        if suite["stop_on_failure"] and child_exit_codes[-1] != EXIT_PASS:
            break
    statuses = [str(result.get("status", STATUS_RUNNER_INTERNAL_ERROR)) for result in child_results]
    status = aggregate_child_results(child_results)
    counts = {value.lower(): statuses.count(value) for value in
              (STATUS_PASS, STATUS_EXPECTED_FAIL, STATUS_SKIPPED, STATUS_FAIL, STATUS_ERROR,
               STATUS_RUNNER_INTERNAL_ERROR, STATUS_TIMEOUT, STATUS_CRASH,
               STATUS_INCOMPATIBLE, STATUS_REQUIREMENT_NOT_AVAILABLE)}
    unexpected_failures = sum(
        1 for child in child_results
        if child.get("status") not in {STATUS_PASS, STATUS_EXPECTED_FAIL, STATUS_SKIPPED}
        and not (child.get("status") == STATUS_REQUIREMENT_NOT_AVAILABLE and not child.get("required", True))
    )
    suite_result = {
        "suite_result_version": SUITE_VERSION,
        "suite": suite["name"],
        "status": status,
        "started_at": suite_started_at,
        "finished_at": iso_now(),
        "exit_code": status_exit_code(status),
        "run_directory": str(suite_root),
        "counts": counts,
        "unexpected_failures": unexpected_failures,
        "child_exit_codes": child_exit_codes,
        "tests": child_results,
        "stop_on_failure": suite["stop_on_failure"],
    }
    if (status == STATUS_PASS and unexpected_failures != 0) or (status != STATUS_PASS and unexpected_failures == 0):
        status = STATUS_RUNNER_INTERNAL_ERROR
        suite_result["status"] = status
        suite_result["message"] = "aggregate status/count contradiction"
        suite_result["exit_code"] = EXIT_ERROR
    else:
        suite_result["status"] = status
        suite_result["exit_code"] = status_exit_code(status)
    write_json(suite_root / "suite_result.json", suite_result)
    written_suite = read_json(suite_root / "suite_result.json")
    if written_suite.get("status") != status or written_suite.get("exit_code") != status_exit_code(status):
        raise RunnerIntegrityError("suite console summary disagrees with suite_result.json")
    print(f"suite {suite['name']}: {status} ({suite_root})")
    return status_exit_code(status)


def add_common_arguments(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("--repo-root", help="repository root; defaults to the parent of tools/")
    parser.add_argument("--definitions-root", help="test definition directory")
    parser.add_argument("--suites-root", help="suite definition directory")
    parser.add_argument("--results-root", help="result directory root")
    parser.add_argument("--build-dir", help="build directory used by {build_dir}")
    parser.add_argument("--executable", help="override the executable in a test definition")
    parser.add_argument("--config", default="Release", help="build configuration, default Release")
    parser.add_argument("--timeout", type=float, help="override each test timeout in seconds")
    parser.add_argument("--data-dir", help="explicit licensed Barony data directory; defaults to repository root")
    parser.add_argument("--network-capsule", help="initial authoritative multiplayer Bug Capsule supplied to both participants")
    parser.add_argument("--network-replay", help="validated local application replay supplied to both Barony participants")
    parser.add_argument("--reference-server-timeline", help="exact authoritative timeline to compare after the session")
    parser.add_argument("--cross-build-dir", help="adjacent build used for playback in a verification workflow")
    parser.add_argument("--port", type=int, help="local multiplayer UDP port; default dynamically selects a free loopback port")
    parser.add_argument("--allow-steam-runtime", action="store_true", help="allow MULTIPLAYER_STEAM tests on a prepared Steam machine")
    parser.add_argument(
        "--allow-vr-runtime", action="store_true",
        help="allow VR_RUNTIME/VR_HEADSET_REQUIRED definitions to launch; default is unavailable",
    )


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="Run unattended Barony Automatia test definitions and suites.")
    subparsers = parser.add_subparsers(dest="command", required=True)
    descriptor_parser = subparsers.add_parser(
        "create-steam-session",
        help="create a safe two-party Steam session descriptor; does not contact Steam",
    )
    descriptor_parser.add_argument("--output", required=True, help="descriptor JSON output path")
    descriptor_parser.add_argument("--test-id", required=True)
    descriptor_parser.add_argument("--build-revision", required=True)
    descriptor_parser.add_argument("--scenario", required=True)
    descriptor_parser.add_argument("--role", choices=tuple(STEAM_SESSION_ALIASES), default="HOST")
    descriptor_parser.add_argument("--session-id")
    descriptor_parser.add_argument("--participant-alias")
    verify_parser = subparsers.add_parser(
        "verify-steam-session",
        help="verify matching host/client Steam result artifacts; does not contact Steam",
    )
    verify_parser.add_argument("--host-results", required=True, help="host result directory")
    verify_parser.add_argument("--client-results", required=True, help="client result directory")
    verify_parser.add_argument("--session-descriptor", help="optional shared descriptor JSON")
    verify_parser.add_argument("--output", help="optional verification JSON output path")
    def add_network_participant_arguments(network_parser: argparse.ArgumentParser, role: str) -> None:
        network_parser.add_argument("test_id", help="safe shared network test identifier")
        network_parser.add_argument("--repo-root", help="repository root; defaults to the parent of tools/")
        network_parser.add_argument("--build-dir", default="build-codex-master")
        network_parser.add_argument("--config", default="Release")
        network_parser.add_argument("--executable", help="override the Barony executable")
        network_parser.add_argument("--data-dir", help="licensed Barony data directory; defaults to repo root")
        network_parser.add_argument("--results-dir", help="result directory root")
        network_parser.add_argument("--scenario", choices=("connection", "movement"), default="connection")
        network_parser.add_argument("--transport", choices=("lan", "wan"), default="lan")
        network_parser.add_argument("--allow-external-network", action="store_true",
                                    help="explicitly permit a real non-loopback network listener/client")
        network_parser.add_argument("--port", type=int, default=57165,
                                    help="host UDP port; runtime-only and never committed")
        network_parser.add_argument("--bind-address", default="0.0.0.0",
                                    help="runtime bind address, commonly 0.0.0.0 on the host")
        network_parser.add_argument("--timeout", type=float, default=120.0)
        network_parser.add_argument("--session-id")
        network_parser.add_argument("--build-revision",
                                    help="override the descriptor build revision when preparing a host")
        network_parser.add_argument("--session-descriptor",
                                    help="host descriptor JSON copied to the client machine")
        network_parser.add_argument("--session-descriptor-out",
                                    help="host descriptor handoff path; defaults inside the result directory")
        if role == "CLIENT":
            network_parser.add_argument("--server-address", required=True,
                                        help="runtime host address; never stored in a committed fixture")
            network_parser.add_argument("--server-port", type=int,
                                        help="runtime host port; must match the descriptor when supplied")

    host_parser = subparsers.add_parser(
        "network-host",
        help="prepare/run one explicit external LAN/WAN host participant; opt-in required",
    )
    add_network_participant_arguments(host_parser, "HOST")
    client_parser = subparsers.add_parser(
        "network-client",
        help="prepare/run one explicit external LAN/WAN client participant; opt-in and host descriptor required",
    )
    add_network_participant_arguments(client_parser, "CLIENT")
    network_verify_parser = subparsers.add_parser(
        "verify-network-session",
        help="verify matching external LAN/WAN host and client artifacts; does not contact the network",
    )
    network_verify_parser.add_argument("--host-results", required=True, help="host result directory")
    network_verify_parser.add_argument("--client-results", required=True, help="client result directory")
    network_verify_parser.add_argument("--session-descriptor", help="optional shared host descriptor JSON")
    network_verify_parser.add_argument("--output", help="optional verification JSON output path")
    list_parser = subparsers.add_parser("list", help="list available definitions and suites")
    add_common_arguments(list_parser)
    run_parser = subparsers.add_parser("run", help="run one test definition")
    run_parser.add_argument("test")
    add_common_arguments(run_parser)
    suite_parser = subparsers.add_parser("suite", help="run a sequential suite")
    suite_parser.add_argument("suite")
    add_common_arguments(suite_parser)
    compare_parser = subparsers.add_parser("compare", help="compare exact authoritative server hash timelines")
    compare_parser.add_argument("reference")
    compare_parser.add_argument("candidate")
    compare_parser.add_argument("--output", help="optional comparison JSON output")
    self_parser = subparsers.add_parser("self-test", help="exercise runner pass/fail/timeout/crash paths")
    self_parser.add_argument("--repo-root", help="repository root; defaults to the parent of tools/")
    return parser


def self_test(options: argparse.Namespace) -> int:
    fixture = Path(options.repo_root).resolve() / "tests" / "automatia_runner_fixture.py"
    if not fixture.is_file():
        print(f"self-test fixture is missing: {fixture}", file=sys.stderr)
        return EXIT_CONFIG
    with tempfile.TemporaryDirectory(prefix="automatia-runner-") as temporary:
        root = Path(temporary)
        definitions = root / "definitions"
        suites = root / "suites"
        results = root / "results"
        definitions.mkdir()
        suites.mkdir()
        common = {
            "automatia_test_version": DEFINITION_VERSION,
            "type": "automation",
            "classification": "HEADLESS",
            "executable": sys.executable,
            "result_mode": "evidence",
            "timeout_seconds": 2,
        }
        for name, scenario, timeout in (("runner_pass", "pass", 2), ("runner_fail", "fail", 2),
                                        ("runner_timeout", "timeout", 0.25), ("runner_crash", "crash", 2)):
            definition = dict(common, name=name, timeout_seconds=timeout,
                              arguments=[str(fixture), scenario, "{evidence_root}"])
            if name == "runner_fail":
                definition["expected_status"] = STATUS_FAIL
            write_json(definitions / f"{name}.json", definition)
        unexpected_failure = dict(common, name="runner_fail_unexpected", timeout_seconds=2,
                                  arguments=[str(fixture), "fail", "{evidence_root}"])
        write_json(definitions / "runner_fail_unexpected.json", unexpected_failure)
        write_json(definitions / "runner_vr_synthetic.json", dict(
            common,
            name="runner_vr_synthetic",
            classification="VR_SYNTHETIC",
            arguments=[str(fixture), "pass", "{evidence_root}"],
        ))
        write_json(definitions / "runner_vr_runtime.json", dict(
            common,
            name="runner_vr_runtime",
            classification="VR_HEADSET_REQUIRED",
            arguments=[str(fixture), "pass", "{evidence_root}"],
        ))
        write_json(suites / "runner_paths.json", {
            "automatia_suite_version": SUITE_VERSION,
            "name": "runner_paths",
            "tests": ["runner_pass", "runner_fail"],
        })
        write_json(suites / "runner_paths_required_failure.json", {
            "automatia_suite_version": SUITE_VERSION,
            "name": "runner_paths_required_failure",
            "tests": ["runner_pass", "runner_fail_unexpected"],
            "stop_on_failure": True,
        })
        base = argparse.Namespace(repo_root=str(options.repo_root), definitions_root=str(definitions),
                                  suites_root=str(suites), results_root=str(results),
                                  build_dir=str(root), config="Release", timeout=None,
                                  allow_vr_runtime=False)
        expected = {
            "runner_pass": EXIT_PASS,
            "runner_fail": EXIT_PASS,
            "runner_timeout": EXIT_TIMEOUT,
            "runner_crash": EXIT_CRASH,
        }
        for name, expected_code in expected.items():
            definition, _ = resolve_definition(name, base)
            actual_code, result = run_definition(definition, base)
            expected_status = STATUS_EXPECTED_FAIL if name == "runner_fail" else (
                STATUS_PASS if name == "runner_pass" else
                STATUS_TIMEOUT if name == "runner_timeout" else STATUS_CRASH)
            if actual_code != expected_code or result.get("status") != expected_status:
                print(f"self-test expected {name} {expected_status}/{expected_code}, got "
                      f"{result.get('status')}/{actual_code}", file=sys.stderr)
                return EXIT_ERROR
        synthetic, _ = resolve_definition("runner_vr_synthetic", base)
        synthetic_code, synthetic_result = run_definition(synthetic, base)
        if synthetic_code != EXIT_PASS or synthetic_result.get("status") != STATUS_PASS:
            print("self-test VR_SYNTHETIC did not run as a normal unattended test", file=sys.stderr)
            return EXIT_ERROR
        runtime, _ = resolve_definition("runner_vr_runtime", base)
        runtime_code, runtime_result = run_definition(runtime, base)
        if (runtime_code != EXIT_REQUIREMENT_NOT_AVAILABLE
                or runtime_result.get("status") != STATUS_REQUIREMENT_NOT_AVAILABLE):
            print("self-test VR_HEADSET_REQUIRED did not report requirement unavailability", file=sys.stderr)
            return EXIT_ERROR
        malformed = definitions / "malformed.json"
        write_json(malformed, {"automatia_test_version": 999, "name": "malformed"})
        try:
            resolve_definition("malformed", base)
        except RunnerConfigError:
            pass
        else:
            print("self-test malformed definition was accepted", file=sys.stderr)
            return EXIT_ERROR
        config_code = main([
            "run", "malformed", "--repo-root", str(options.repo_root),
            "--definitions-root", str(definitions), "--suites-root", str(suites),
            "--results-root", str(results), "--build-dir", str(root),
        ])
        if config_code != EXIT_CONFIG:
            print(f"self-test expected malformed definition exit {EXIT_CONFIG}, got {config_code}",
                  file=sys.stderr)
            return EXIT_ERROR
        suite, _ = resolve_suite("runner_paths", base)
        suite_code = run_suite(suite, base)
        if suite_code != EXIT_PASS:
            print(f"self-test expected explicit expected-failure suite exit {EXIT_PASS}, got {suite_code}", file=sys.stderr)
            return EXIT_ERROR
        required_failure_suite, _ = resolve_suite("runner_paths_required_failure", base)
        required_failure_code = run_suite(required_failure_suite, base)
        if required_failure_code != EXIT_FAIL:
            print(f"self-test expected unexpected required child failure exit {EXIT_FAIL}, got "
                  f"{required_failure_code}", file=sys.stderr)
            return EXIT_ERROR
        if multiplayer_self_test(base, fixture, definitions) != EXIT_PASS:
            return EXIT_ERROR
    print("runner self-test: PASS")
    return EXIT_PASS


def validate_session(value: Any, source: Path) -> Dict[str, Any]:
    """Optional v1 definition extension; one authoritative server/client."""
    if not isinstance(value, dict):
        raise RunnerConfigError(f"multiplayer definition requires a session object: {source}")
    normalized = dict(value)
    if value.get("host", "127.0.0.1") != "127.0.0.1":
        raise RunnerConfigError(f"automation multiplayer host must be 127.0.0.1: {source}")
    normalized["host"] = "127.0.0.1"
    port = value.get("port", 0)
    if not isinstance(port, int) or isinstance(port, bool) or not 0 <= port <= 65535:
        raise RunnerConfigError(f"session port must be an integer in 0..65535: {source}")
    normalized["port"] = port
    client_count = value.get("client_count", 1)
    if not isinstance(client_count, int) or isinstance(client_count, bool) or not 1 <= client_count <= AUTOMATIA_MAX_REMOTE_CLIENTS:
        raise RunnerConfigError(
            f"session client_count must be 1..{AUTOMATIA_MAX_REMOTE_CLIENTS} remote slots "
            f"(MAXPLAYERS={AUTOMATIA_MAX_PLAYER_SLOTS}, dedicated server has no player slot): {source}"
        )
    normalized["client_count"] = client_count
    expected_highest_slot = value.get("expected_highest_player_slot", client_count)
    if (not isinstance(expected_highest_slot, int) or isinstance(expected_highest_slot, bool)
            or expected_highest_slot != client_count):
        raise RunnerConfigError(
            f"expected_highest_player_slot must equal client_count for dedicated automation: {source}"
        )
    normalized["expected_highest_player_slot"] = expected_highest_slot
    server_mode = value.get("server_mode", "dedicated")
    if server_mode not in {"dedicated", "listen"}:
        raise RunnerConfigError(f"unsupported server_mode {server_mode!r}: {source}")
    if server_mode == "listen":
        raise RunnerConfigError("listen-server automation requires an explicit host-player process: " + str(source))
    normalized["server_mode"] = server_mode
    normalized["server_player_slot"] = None
    normalized["total_active_player_characters"] = client_count
    for key in ("test_exit_at_server_tick", "test_exit_at_client_tick"):
        tick = value.get(key)
        if tick is not None and (not isinstance(tick, int) or isinstance(tick, bool) or tick < 0):
            raise RunnerConfigError(f"{key} must be a nonnegative integer when present: {source}")
        normalized[key] = tick
    join_tick = value.get("late_join_tick", 0)
    if not isinstance(join_tick, int) or isinstance(join_tick, bool) or join_tick < 0 or (join_tick and client_count != 2):
        raise RunnerConfigError(f"late_join_tick requires a nonnegative tick and two clients: {source}")
    normalized["late_join_tick"] = join_tick
    minimum_drops = value.get("minimum_fault_drops", 0)
    if not isinstance(minimum_drops, int) or isinstance(minimum_drops, bool) or minimum_drops < 0:
        raise RunnerConfigError(f"minimum_fault_drops must be a nonnegative integer: {source}")
    normalized["minimum_fault_drops"] = minimum_drops
    for role in ("server", "client"):
        process = value.get(role)
        if not isinstance(process, dict):
            raise RunnerConfigError(f"session requires {role} process specification: {source}")
        arguments = process.get("arguments", [])
        if not isinstance(arguments, list) or not all(isinstance(item, str) for item in arguments):
            raise RunnerConfigError(f"session {role} arguments must be a string array: {source}")
        if process.get("evidence_mode", "native") not in {"native", "barony"}:
            raise RunnerConfigError(f"unsupported {role} evidence_mode: {source}")
        if process.get("result_mode", "evidence") != "evidence":
            raise RunnerConfigError(f"session {role} requires evidence result_mode: {source}")
        normalized[role] = dict(process, arguments=arguments, result_mode="evidence",
                                evidence_mode=process.get("evidence_mode", "native"))
    for key, default in (("startup_timeout_seconds", 15), ("connection_timeout_seconds", 15),
                         ("join_timeout_seconds", 15), ("session_timeout_seconds", 60),
                         ("shutdown_timeout_seconds", 5)):
        duration = value.get(key, default)
        if (not isinstance(duration, (int, float)) or isinstance(duration, bool)
                or not math.isfinite(duration) or duration <= 0):
            raise RunnerConfigError(f"session {key} must be a finite positive number: {source}")
        normalized[key] = float(duration)
    required = value.get("required_paths", [])
    if not isinstance(required, list) or not all(isinstance(item, str) for item in required):
        raise RunnerConfigError(f"session required_paths must be a string array: {source}")
    normalized["required_paths"] = required
    if value.get("verification") not in (None, "record_repeat_playback", "record_repeat_capsule"):
        raise RunnerConfigError(f"unsupported multiplayer verification workflow: {source}")
    return normalized


def timeline_path(value: Path) -> Path:
    value = value.resolve()
    if value.is_file():
        return value
    for candidate in (value / "server" / "timeline.jsonl", value / "timeline.jsonl"):
        if candidate.is_file():
            return candidate
    raise RunnerConfigError(f"authoritative server timeline not found: {value}")


def read_server_states(path: Path) -> List[Dict[str, Any]]:
    records: List[Dict[str, Any]] = []
    previous_tick = -1
    try:
        with path.open("r", encoding="utf-8") as stream:
            for number, line in enumerate(stream, 1):
                if not line.strip():
                    continue
                record = json.loads(line)
                if not isinstance(record, dict):
                    raise ValueError(f"line {number} must be an object")
                if record.get("record_type") != "state":
                    continue
                tick = record.get("server_tick", record.get("tick"))
                if not isinstance(tick, int) or isinstance(tick, bool) or tick < 0 or tick < previous_tick:
                    raise ValueError(f"line {number} has invalid or decreasing server tick")
                categories = record.get("categories")
                if not isinstance(categories, dict) or "root_hash" not in record:
                    raise ValueError(f"line {number} lacks root_hash/categories")
                previous_tick = tick
                records.append(dict(record, server_tick=tick))
    except (OSError, ValueError) as exc:
        raise RunnerConfigError(f"invalid server timeline {path}: {exc}") from exc
    if not records:
        raise RunnerConfigError(f"server timeline has no authoritative state records: {path}")
    return records


def latest_network_event(directory: Path, tick: Optional[int] = None) -> Optional[Dict[str, Any]]:
    latest: Optional[Dict[str, Any]] = None
    path = directory / "network_timeline.jsonl"
    if not path.is_file():
        return None
    try:
        with path.open("r", encoding="utf-8") as stream:
            for line in stream:
                if not line.strip():
                    continue
                record = json.loads(line)
                if not isinstance(record, dict):
                    continue
                event_tick = record.get("server_tick", record.get("serverTick", record.get("tick", 0)))
                if tick is not None and isinstance(event_tick, int) and event_tick > tick:
                    continue
                latest = record
    except (OSError, ValueError):
        # Partial crash tails are diagnostic; the state timeline remains strict.
        pass
    return latest


def canonical_fault_schedule(path: Path) -> List[str]:
    """Canonicalize same-tick delivery records whose process order is concurrent."""
    rows = []
    for line_number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        try:
            event = json.loads(line)
        except ValueError as exc:
            raise RunnerIntegrityError(f"invalid fault schedule line {line_number}: {path}") from exc
        if not isinstance(event, dict):
            raise RunnerIntegrityError(f"fault schedule line {line_number} is not an object: {path}")
        rows.append(json.dumps(event, sort_keys=True, separators=(",", ":")))
    return sorted(rows)


def compare_server_timelines(reference: Path, candidate: Path) -> Dict[str, Any]:
    reference_path = timeline_path(reference)
    candidate_path = timeline_path(candidate)
    expected = read_server_states(reference_path)
    actual = read_server_states(candidate_path)
    result: Dict[str, Any] = {
        "automatia_network_comparison_version": 1, "status": STATUS_PASS,
        "authority": "SERVER", "reference": str(reference_path), "candidate": str(candidate_path),
        "reference_samples": len(expected), "candidate_samples": len(actual),
        "first_known_divergence_tick": None, "failure_categories": [],
    }
    for index in range(max(len(expected), len(actual))):
        left = expected[index] if index < len(expected) else None
        right = actual[index] if index < len(actual) else None
        mismatches: List[str] = []
        if left is None or right is None:
            mismatches = ["SERVER_TIMELINE_SAMPLE_COUNT"]
        elif left["server_tick"] != right["server_tick"]:
            mismatches = ["SERVER_TIMELINE_TICK"]
        elif left["root_hash"] != right["root_hash"] or left["categories"] != right["categories"]:
            keys = sorted(set(left["categories"]) | set(right["categories"]))
            mismatches = [key for key in keys if left["categories"].get(key) != right["categories"].get(key)]
            if not mismatches:
                mismatches = ["SERVER_ROOT_HASH"]
        if mismatches:
            tick = min(item["server_tick"] for item in (left, right) if item is not None)
            event = latest_network_event(candidate_path.parent, tick)
            result.update(status=STATUS_FAIL, first_known_divergence_tick=tick,
                          failure_categories=mismatches, sample_index=index,
                          reference_state=left, candidate_state=right, latest_network_event=event,
                          participant=event.get("participant", event.get("sender")) if event else None,
                          direction=event.get("direction") if event else None)
            break
    return result


class SessionFailure(Exception):
    def __init__(self, status: str, message: str, phase: str) -> None:
        super().__init__(message)
        self.status = status
        self.phase = phase


def progress_records(path: Path, participant: str) -> List[Dict[str, Any]]:
    if not path.exists():
        return []
    try:
        text = path.read_text(encoding="utf-8")
        lines = text.splitlines() if text.endswith("\n") else text.splitlines()[:-1]
        records: List[Dict[str, Any]] = []
        for number, line in enumerate(lines, 1):
            if not line.strip():
                continue
            record = json.loads(line)
            if not isinstance(record, dict) or not isinstance(record.get("event"), str):
                raise ValueError(f"line {number} lacks an event")
            version = record.get("automatia_network_progress_version", 1)
            if version != 1:
                raise ValueError(f"line {number} has unsupported progress version {version}")
            if record.get("participant", participant) != participant:
                raise ValueError(f"line {number} has unexpected participant")
            records.append(record)
        return records
    except (OSError, ValueError) as exc:
        raise SessionFailure(STATUS_ERROR, f"invalid progress {path}: {exc}", "progress") from exc


def session_status_exit_code(status: str) -> int:
    if status in {"SERVER_CRASH", "CLIENT_CRASH"}:
        return EXIT_CRASH
    if status.endswith("_TIMEOUT"):
        return EXIT_TIMEOUT
    return status_exit_code(status)


def write_session_manifest(run_directory: Path, definition: Dict[str, Any], build_dir: Path,
                           data_dir: Path, result: Dict[str, Any],
                           processes: Dict[str, Dict[str, Any]]) -> None:
    """Write a bounded index of a multiplayer run; payloads stay in child artifacts."""
    process_refs = []
    for role, item in processes.items():
        if role == "server":
            continue
        participant = item.get("participant", "")
        try:
            player_slot = int(participant.replace("CLIENT_", ""))
        except ValueError:
            player_slot = None
        process_refs.append({
            "role": role,
            "participant": participant,
            "player_slot": player_slot,
            "status": item.get("status"),
            "runner_result": str(Path(item["evidence_directory"]) / "runner_result.json")
            if item.get("evidence_directory") else None,
        })
    manifest = {
        "session_manifest_version": 1,
        "test": definition.get("name"),
        "build": {
            "directory": str(build_dir),
            "config": result.get("config", definition.get("config", "Release")),
            "build_id": os.environ.get("AUTOMATIA_BUILD_ID", "unknown"),
        },
        "server": {
            "mode": result.get("server_mode", "dedicated"),
            "player_slot": result.get("server_player_slot"),
            "runner_result": str(run_directory / "server" / "runner_result.json")
            if (run_directory / "server").is_dir() else None,
        },
        "clients": process_refs,
        "remote_clients": result.get("remote_clients", result.get("client_count")),
        "total_active_player_characters": result.get("total_active_player_characters"),
        "capsules": [str(run_directory / "server" / "bug-capsule")]
        if (run_directory / "server" / "bug-capsule").is_dir() else [],
        "results": {
            "session": str(run_directory / "session_result.json"),
            "runner": str(run_directory / "runner_result.json"),
            "startup_report": str(run_directory / "startup_report.json")
            if (run_directory / "startup_report.json").is_file() else None,
            "network_timeline": str(run_directory / "network_timeline.jsonl")
            if (run_directory / "network_timeline.jsonl").is_file() else None,
        },
        "data_directory": str(data_dir),
        "status": result.get("status"),
    }
    if isinstance(result.get("stages"), list):
        manifest["stages"] = [
            {"phase": stage.get("phase"), "run_directory": stage.get("run_directory"),
             "status": stage.get("status")}
            for stage in result["stages"]
        ]
    write_json(run_directory / "session_manifest.json", manifest)


def build_revision(repo_root: Path) -> str:
    try:
        completed = subprocess.run(
            ["git", "-C", str(repo_root), "rev-parse", "HEAD"],
            check=False, capture_output=True, text=True, timeout=5,
        )
        revision = completed.stdout.strip()
        return revision if completed.returncode == 0 and revision else "unknown"
    except (OSError, subprocess.TimeoutExpired):
        return "unknown"


def artifact_versions(run_directory: Path) -> Dict[str, Any]:
    versions: Dict[str, Any] = {}
    server = run_directory / "server"
    for name, path, field in (
        ("metadata", server / "metadata.json", "automatia_network_session_version"),
        ("result", server / "result.json", "result_version"),
        ("network_replay", server / "network_replay.json", "automatia_network_replay_version"),
        ("capsule_manifest", server / "bug-capsule" / "manifest.json", "automatia_bug_capsule_version"),
    ):
        if path.is_file():
            try:
                document = read_json(path)
                versions[name] = document.get(field)
                if name == "result":
                    versions["hash_version"] = document.get("hash_version")
            except RunnerConfigError:
                versions[name] = "MALFORMED"
    return versions


def _steam_probe_values(stdout_path: Path, stderr_path: Path) -> Dict[str, str]:
    allowed_keys = {
        "STEAMWORKS_COMPILED", "STEAM_RUNTIME_AVAILABLE", "STEAM_INITIALIZED",
        "STEAM_LOGGED_IN", "STEAM_NETWORKING_AVAILABLE", "STEAM_MATCHMAKING_AVAILABLE",
        "STEAM_LOBBY_MAX_MEMBERS", "STEAM_TRANSPORT", "STEAM_PLAYER_SLOT_MAPPING",
        "STEAM_INIT_READY", "STEAM_SESSION_READY", "STEAM_UNAVAILABLE_REASON",
        "STEAM_SESSION_CREATED", "STEAM_SESSION_DESTROYED", "STEAM_SESSION_VISIBILITY",
        "STEAM_LOBBY_MEMBER_COUNT", "STEAM_LOBBY_MEMBER_LIMIT", "STEAM_MEMBER_LIMIT_SET",
        "STEAM_SESSION_ERROR",
    }
    values: Dict[str, str] = {}
    for path in (stdout_path, stderr_path):
        try:
            lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        except OSError:
            continue
        for line in lines:
            key, separator, value = line.partition("=")
            if separator and key in allowed_keys and value and "\n" not in value and "\r" not in value:
                values[key] = value.strip()
    return values


def _steam_cache_enabled(build_dir: Path) -> bool:
    cache = build_dir / "CMakeCache.txt"
    try:
        lines = cache.read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError:
        return False
    return any(line.strip() in {"STEAMWORKS:BOOL=ON", "STEAMWORKS=ON"} for line in lines)


def _steam_runtime_library(executable: Path, build_dir: Path, data_dir: Path) -> Optional[Path]:
    if os.name == "nt":
        names = ("steam_api64.dll", "steam_api.dll")
    elif sys.platform == "darwin":
        names = ("libsteam_api.dylib",)
    else:
        names = ("libsteam_api.so",)
    candidates = [executable.parent, build_dir, build_dir / "Release", data_dir]
    for directory in candidates:
        for name in names:
            candidate = directory / name
            if candidate.is_file():
                return candidate
    return None


def _steam_probe_process(command: List[str], data_dir: Path, run_directory: Path,
                         timeout: float) -> Tuple[Dict[str, Any], Dict[str, str], Optional[str]]:
    stdout_path = run_directory / "stdout.log"
    stderr_path = run_directory / "stderr.log"
    write_json(run_directory / "command.json", {
        "runner_version": RUNNER_VERSION,
        "argv": command,
        "cwd": str(data_dir),
        "shell": False,
        "timeout_seconds": timeout,
    })
    environment = os.environ.copy()
    environment["AUTOMATIA_RUN_ID"] = run_directory.name
    environment["AUTOMATIA_RESULTS_DIRECTORY"] = str(run_directory)
    process: Optional[subprocess.Popen[str]] = None
    process_exit: Optional[int] = None
    timed_out = False
    process_error: Optional[str] = None
    started_at = iso_now()
    started_monotonic = time.monotonic()
    try:
        with stdout_path.open("w", encoding="utf-8", errors="replace", newline="") as stdout_stream, \
                stderr_path.open("w", encoding="utf-8", errors="replace", newline="") as stderr_stream:
            process = subprocess.Popen(command, cwd=str(data_dir), env=environment, shell=False,
                                       stdout=stdout_stream, stderr=stderr_stream, text=True)
            try:
                process_exit = process.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                timed_out = True
                terminate_process(process)
                process_exit = process.poll()
    except (OSError, ValueError) as exc:
        process_error = str(exc)
    finished_at = iso_now()
    capability = _steam_probe_values(stdout_path, stderr_path)
    process_record = {
        "started": process is not None,
        "pid": process.pid if process is not None else None,
        "command": command,
        "cwd": str(data_dir),
        "process_exit_code": process_exit,
        "timed_out": timed_out,
        "started_at": started_at,
        "finished_at": finished_at,
        "elapsed_seconds": round(time.monotonic() - started_monotonic, 3),
        "stdout": str(stdout_path),
        "stderr": str(stderr_path),
    }
    if process_error:
        process_record["process_error"] = process_error
    return process_record, capability, process_error


def _steam_result(definition: Dict[str, Any], status: str, run_directory: Path,
                  started_at: str, message: str, **fields: Any) -> Tuple[int, Dict[str, Any]]:
    result = runner_result(definition, status, run_directory, started_at=started_at,
                           finished_at=iso_now(), message=message, **fields)
    write_json(run_directory / "runner_result.json", result)
    verify_result_file(result)
    print(f"{definition['name']}: {status} ({run_directory})")
    return status_exit_code(status), result


def run_steam_definition(definition: Dict[str, Any], options: argparse.Namespace,
                         parent_directory: Optional[Path] = None) -> Tuple[int, Dict[str, Any]]:
    repo_root = Path(options.repo_root).resolve()
    build_dir = Path(options.build_dir)
    if not build_dir.is_absolute():
        build_dir = (repo_root / build_dir).resolve()
    results_root = Path(options.results_root)
    if not results_root.is_absolute():
        results_root = (repo_root / results_root).resolve()
    run_directory = unique_run_directory(parent_directory or results_root, definition["name"])
    started_at = iso_now()
    data_dir = Path(getattr(options, "data_dir", None) or repo_root).resolve()
    probe_name = definition.get("steam_probe", "session_lifecycle")
    capability: Dict[str, Any] = {
        "steam_probe": probe_name,
        "allow_steam_runtime": bool(getattr(options, "allow_steam_runtime", False)),
        "build_dir": str(build_dir),
        "data_dir": str(data_dir),
        "steamworks_compiled": _steam_cache_enabled(build_dir),
    }

    def unavailable(message: str, category: str = "STEAM_REQUIREMENT_UNAVAILABLE") -> Tuple[int, Dict[str, Any]]:
        capability["steam_error_category"] = category
        write_json(run_directory / "capability.json", capability)
        return _steam_result(definition, STATUS_REQUIREMENT_NOT_AVAILABLE, run_directory, started_at,
                             message, capability=capability, processes={}, process_exit_code=None)

    if not getattr(options, "allow_steam_runtime", False):
        return unavailable(
            "Steam probe was not run; use --allow-steam-runtime on a prepared private-test machine"
        )
    if not capability["steamworks_compiled"]:
        return unavailable("selected build is not compiled with STEAMWORKS=ON")
    if not data_dir.is_dir():
        return unavailable(f"Steam data directory is unavailable: {data_dir}")
    app_id_path = data_dir / "steam_appid.txt"
    try:
        app_id_text = app_id_path.read_text(encoding="utf-8", errors="replace").strip()
    except OSError:
        app_id_text = ""
    if not app_id_text.isdigit():
        return unavailable("Steam data directory lacks a numeric steam_appid.txt")

    replacements = {
        "repo_root": str(repo_root), "build_dir": str(build_dir), "config": str(options.config),
        "run_root": str(run_directory), "data_dir": str(data_dir), "python": sys.executable,
    }
    try:
        executable = Path(resolve_executable(definition, replacements, repo_root,
                                             getattr(options, "executable", None))[0])
    except RunnerConfigError as exc:
        return unavailable(str(exc), "STEAM_INIT_ERROR")
    runtime_library = _steam_runtime_library(executable, build_dir, data_dir)
    capability["runtime_library_present"] = runtime_library is not None
    if runtime_library is None:
        return unavailable("Steam-enabled executable has no adjacent Steam runtime library")

    timeout = float(options.timeout) if options.timeout is not None else float(definition["timeout_seconds"])
    if timeout <= 0 or not math.isfinite(timeout):
        raise RunnerConfigError("--timeout must be a finite positive number")
    capability_command = [str(executable), "--automatia-steam-capability"]
    capability_process, capability_values, process_error = _steam_probe_process(
        capability_command, data_dir, run_directory, min(timeout, 30.0))
    capability["probe_values"] = capability_values
    capability["probe_process"] = capability_process
    write_json(run_directory / "capability.json", capability)
    if process_error:
        return _steam_result(definition, STATUS_ERROR, run_directory, started_at,
                             f"Steam capability probe could not start: {process_error}",
                             capability=capability, processes={"capability": capability_process},
                             process_exit_code=None, steam_error_category="STEAM_INIT_ERROR")
    if capability_process["timed_out"]:
        return _steam_result(definition, STATUS_TIMEOUT, run_directory, started_at,
                             "Steam capability probe timed out", capability=capability,
                             processes={"capability": capability_process},
                             process_exit_code=capability_process["process_exit_code"],
                             steam_error_category="STEAM_INIT_TIMEOUT")
    if capability_process["process_exit_code"] != 0:
        return _steam_result(definition, STATUS_CRASH, run_directory, started_at,
                             "Steam capability probe crashed", capability=capability,
                             processes={"capability": capability_process},
                             process_exit_code=capability_process["process_exit_code"],
                             steam_error_category="STEAM_INIT_ERROR")

    if capability_values.get("STEAM_INIT_READY") != "1":
        reason = capability_values.get("STEAM_UNAVAILABLE_REASON", "STEAM_API_INIT_FAILED")
        return _steam_result(definition, STATUS_REQUIREMENT_NOT_AVAILABLE, run_directory,
                             started_at, f"Steam initialization capability is unavailable: {reason}",
                             capability=capability, processes={"capability": capability_process},
                             process_exit_code=0, steam_error_category="STEAM_REQUIREMENT_UNAVAILABLE")
    if probe_name == "init":
        return _steam_result(definition, STATUS_PASS, run_directory, started_at,
                             "Steam API initialized successfully", capability=capability,
                             processes={"capability": capability_process}, process_exit_code=0)
    if capability_values.get("STEAM_SESSION_READY") != "1":
        reason = capability_values.get("STEAM_UNAVAILABLE_REASON", "STEAM_SESSION_CAPABILITY_UNAVAILABLE")
        return _steam_result(definition, STATUS_REQUIREMENT_NOT_AVAILABLE, run_directory,
                             started_at, f"Steam session capability is unavailable: {reason}",
                             capability=capability, processes={"capability": capability_process},
                             process_exit_code=0, steam_error_category="STEAM_REQUIREMENT_UNAVAILABLE")

    lifecycle_directory = run_directory / "lifecycle"
    lifecycle_directory.mkdir()
    lifecycle_command = [str(executable), "--automatia-steam-session-lifecycle"]
    lifecycle_process, lifecycle_values, process_error = _steam_probe_process(
        lifecycle_command, data_dir, lifecycle_directory, timeout)
    capability["lifecycle_values"] = lifecycle_values
    capability["lifecycle_process"] = lifecycle_process
    write_json(run_directory / "capability.json", capability)
    processes = {"capability": capability_process, "lifecycle": lifecycle_process}
    if process_error:
        return _steam_result(definition, STATUS_ERROR, run_directory, started_at,
                             f"Steam lifecycle probe could not start: {process_error}",
                             capability=capability, processes=processes, process_exit_code=None,
                             steam_error_category="STEAM_INIT_ERROR")
    if lifecycle_process["timed_out"]:
        return _steam_result(definition, STATUS_TIMEOUT, run_directory, started_at,
                             "Steam lobby lifecycle probe timed out", capability=capability,
                             processes=processes, process_exit_code=lifecycle_process["process_exit_code"],
                             steam_error_category="STEAM_SESSION_CREATE_TIMEOUT")
    if lifecycle_process["process_exit_code"] != 0:
        return _steam_result(definition, STATUS_CRASH, run_directory, started_at,
                             "Steam lobby lifecycle probe crashed", capability=capability,
                             processes=processes, process_exit_code=lifecycle_process["process_exit_code"],
                             steam_error_category="STEAM_INIT_ERROR")
    expected_limit = capability_values.get("STEAM_LOBBY_MAX_MEMBERS")
    if (lifecycle_values.get("STEAM_SESSION_CREATED") != "1"
            or lifecycle_values.get("STEAM_SESSION_DESTROYED") != "1"):
        category = lifecycle_values.get("STEAM_SESSION_ERROR", "STEAM_SESSION_CREATE_ERROR")
        return _steam_result(definition, STATUS_FAIL, run_directory, started_at,
                             "Steam invisible lobby lifecycle did not complete", capability=capability,
                             processes=processes, process_exit_code=0,
                             steam_error_category=category)
    if (lifecycle_values.get("STEAM_SESSION_VISIBILITY") != "INVISIBLE"
            or lifecycle_values.get("STEAM_MEMBER_LIMIT_SET") != "1"
            or lifecycle_values.get("STEAM_LOBBY_MEMBER_LIMIT") != expected_limit):
        return _steam_result(definition, STATUS_FAIL, run_directory, started_at,
                             "Steam lobby visibility or member-limit assertion failed", capability=capability,
                             processes=processes, process_exit_code=0,
                             steam_error_category="STEAM_SESSION_CREATE_ERROR")
    return _steam_result(definition, STATUS_PASS, run_directory, started_at,
                         "Steam invisible lobby created, capacity verified, and left cleanly",
                         capability=capability, processes=processes, process_exit_code=0)


def run_multiplayer_definition(definition: Dict[str, Any], options: argparse.Namespace,
                               parent_directory: Optional[Path] = None,
                               directory_label: Optional[str] = None) -> Tuple[int, Dict[str, Any]]:
    if definition["classification"] == "MULTIPLAYER_STEAM":
        return run_steam_definition(definition, options, parent_directory)
    session = definition["session"]
    repo_root = Path(options.repo_root).resolve()
    build_dir = Path(options.build_dir)
    if not build_dir.is_absolute():
        build_dir = (repo_root / build_dir).resolve()
    results_root = Path(options.results_root)
    if not results_root.is_absolute():
        results_root = (repo_root / results_root).resolve()
    run_directory = unique_run_directory(parent_directory or results_root, directory_label or definition["name"])
    started_at = iso_now()
    started = time.monotonic()
    data_dir = Path(getattr(options, "data_dir", None) or repo_root).resolve()
    replacements = {
        "repo_root": str(repo_root), "build_dir": str(build_dir), "config": options.config,
        "run_root": str(run_directory), "session_root": str(run_directory),
        "python": sys.executable, "data_dir": str(data_dir), "host": "127.0.0.1",
    }
    available = None
    if definition["classification"] == "MULTIPLAYER_STEAM" and not getattr(options, "allow_steam_runtime", False):
        available = "Steam runtime/login capability was not enabled; use --allow-steam-runtime on a prepared machine"
    missing = [expand(path, replacements) for path in session["required_paths"]
               if not Path(expand(path, replacements)).exists()]
    if missing:
        available = "required local data paths are unavailable: " + ", ".join(missing)
    if available:
        result = runner_result(definition, STATUS_REQUIREMENT_NOT_AVAILABLE, run_directory,
                               started_at=started_at, finished_at=iso_now(), message=available,
                               authority="SERVER", host="127.0.0.1", processes={},
                               server_mode=session["server_mode"], server_player_slot=None,
                               remote_clients=session["client_count"],
                               total_active_player_characters=session["total_active_player_characters"])
        write_json(run_directory / "session_result.json", result)
        write_json(run_directory / "runner_result.json", result)
        write_json(run_directory / "startup_report.json", {
            "startup_report_version": STARTUP_REPORT_VERSION,
            "runner_version": RUNNER_VERSION,
            "test": definition.get("name"),
            "run_directory": str(run_directory),
            "phase_semantics": "no process launched; capability was unavailable",
            "participants": [],
        })
        write_session_manifest(run_directory, definition, build_dir, data_dir, result, {})
        verify_result_file(result)
        print(f"{definition['name']}: {result['status']} ({run_directory})")
        return EXIT_REQUIREMENT_NOT_AVAILABLE, result
    selected_port = getattr(options, "port", None)
    selected_port = session["port"] if selected_port is None else selected_port
    if not isinstance(selected_port, int) or isinstance(selected_port, bool) or not 0 <= selected_port <= 65535:
        raise RunnerConfigError("--port must be an integer in 0..65535")
    reservation = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        reservation.bind(("127.0.0.1", selected_port))
        selected_port = reservation.getsockname()[1]
    except OSError as exc:
        reservation.close()
        result = runner_result(definition, STATUS_ERROR, run_directory, started_at=started_at,
                               finished_at=iso_now(), message=f"could not reserve local UDP port: {exc}",
                               authority="SERVER", host="127.0.0.1", port=selected_port, processes={},
                               server_mode=session["server_mode"], server_player_slot=None,
                               remote_clients=session["client_count"],
                               total_active_player_characters=session["total_active_player_characters"])
        write_json(run_directory / "session_result.json", result)
        write_json(run_directory / "runner_result.json", result)
        write_session_manifest(run_directory, definition, build_dir, data_dir, result, {})
        verify_result_file(result)
        return EXIT_ERROR, result
    replacements["port"] = str(selected_port)
    total_timeout = float(options.timeout) if options.timeout is not None else definition["timeout_seconds"]
    if not math.isfinite(total_timeout) or total_timeout <= 0:
        reservation.close()
        raise RunnerConfigError("--timeout must be finite and positive")
    processes: Dict[str, Dict[str, Any]] = {}
    participants = [("server", "SERVER", "server", 0)] + [
        ("client" if index == 1 else f"client-{index}", f"CLIENT_{index}", f"client-{index}", index)
        for index in range(1, session["client_count"] + 1)]
    for role, participant, directory_name, index in participants:
        directory = run_directory / directory_name
        (directory / "logs").mkdir(parents=True)
        processes[role] = {
            "role": role, "participant": participant, "index": index, "directory": directory,
            "process": None,
            "streams": [], "progress": [], "terminated_by_runner": False, "command": None,
            "evidence_mode": session["server" if role == "server" else "client"].get("evidence_mode", "native"),
            "launched_at": None, "finished_at": None, "started_monotonic": None,
            "finished_monotonic": None, "phase_events": {}, "resource_samples": [],
            "last_resource_sample": 0.0,
        }
    status = STATUS_PASS
    phase = "server_startup"
    message = "authoritative server and client session completed successfully"
    comparison: Optional[Dict[str, Any]] = None

    def launch(role: str) -> None:
        state = processes[role]
        local = dict(replacements, evidence_root=str(state["directory"]), participant=state["participant"],
                     client_index=str(state["index"]), client_count=str(session["client_count"]))
        specification = dict(session["server" if role == "server" else "client"], name=definition["name"], type="automation")
        if specification.get("executable") is None and definition.get("executable"):
            specification["executable"] = definition["executable"]
        working_directory = Path(expand(str(specification.get("working_directory", "{evidence_root}")), local)).resolve()
        working_directory.mkdir(parents=True, exist_ok=True)
        command = build_command(specification, local, repo_root, state["directory"],
                                getattr(options, "executable", None))
        if any(str(argument).startswith("--automatia-network-role=") for argument in command):
            command.append("--automatia-network-clients=" + str(session["client_count"]))
            # The native session has one bounded wait budget that covers
            # startup, admission, simulation, and shutdown. With readiness-
            # driven sequential admission, the runner's per-phase budget can
            # legitimately exceed the historical 300-second native default
            # before the last client is launched. Derive the native guard from
            # the largest declared phase budget so the runner can classify the
            # phase-specific timeout instead of the child preempting it.
            native_timeout_ms = max(
                int(math.ceil(float(session[key])) * 1000)
                for key in ("startup_timeout_seconds", "connection_timeout_seconds",
                            "join_timeout_seconds", "session_timeout_seconds",
                            "shutdown_timeout_seconds")
            )
            command.append("--automatia-network-timeout-ms=" + str(native_timeout_ms))
            if session["late_join_tick"]:
                command.append("--automatia-network-late-join-at=" + str(session["late_join_tick"]))
            if role != "server":
                command.append("--automatia-network-client-index=" + str(state["index"]))
            if session.get("test_exit_at_server_tick") is not None and role == "server":
                command.append("--automatia-test-exit-at-server-tick=" + str(session["test_exit_at_server_tick"]))
            if session.get("test_exit_at_client_tick") is not None and role != "server":
                command.append("--automatia-test-exit-at-client-tick=" + str(session["test_exit_at_client_tick"]))
        replay_file = getattr(options, "network_replay", None)
        if replay_file:
            replay_path = Path(replay_file)
            if not replay_path.is_absolute():
                replay_path = repo_root / replay_path
            command.append("--automatia-network-replay=" + str(replay_path.resolve()))
        capsule_file = getattr(options, "network_capsule", None)
        if capsule_file:
            capsule_path = Path(capsule_file)
            if not capsule_path.is_absolute():
                capsule_path = repo_root / capsule_path
            command.append("--automatia-network-capsule=" + str(capsule_path.resolve()))
        state["command"] = command
        write_json(state["directory"] / "command.json", {
            "runner_version": RUNNER_VERSION, "argv": command, "cwd": str(working_directory), "shell": False,
            "participant": state["participant"], "host": "127.0.0.1", "port": selected_port,
        })
        environment = os.environ.copy()
        environment.update(AUTOMATIA_RUN_ID=run_directory.name,
                           AUTOMATIA_RESULTS_DIRECTORY=str(state["directory"]),
                           AUTOMATIA_SESSION_DIRECTORY=str(run_directory),
                           AUTOMATIA_PARTICIPANT=state["participant"])
        for name in ("stdout", "stderr"):
            state["streams"].append((state["directory"] / "logs" / f"{name}.log").open(
                "w", encoding="utf-8", errors="replace", newline=""))
        try:
            state["process"] = subprocess.Popen(command, cwd=str(working_directory), env=environment, shell=False,
                                                stdout=state["streams"][0], stderr=state["streams"][1], text=True)
        except (OSError, ValueError) as exc:
            raise SessionFailure(STATUS_ERROR, f"could not launch {role}: {exc}", phase) from exc
        state["launched_at"] = iso_now()
        state["started_monotonic"] = time.monotonic()
        state["phase_events"]["PROCESS_LAUNCHED"] = {
            "observed_at": state["launched_at"], "source": "runner", "pid": state["process"].pid,
        }

    def sample_resources(state: Dict[str, Any], force: bool = False) -> None:
        process = state["process"]
        if process is None:
            return
        now = time.monotonic()
        if not force and now - state["last_resource_sample"] < 1.0:
            return
        sample = process_resource_sample(process)
        state["last_resource_sample"] = now
        if sample:
            sample["observed_at"] = iso_now()
            state["resource_samples"].append(sample)

    def observe_progress(state: Dict[str, Any], progress: List[Dict[str, Any]]) -> None:
        """Attach runner-observation timestamps to native progress events."""
        previous = state["progress"]
        state["progress"] = progress
        new_records = progress[len(previous):] if len(progress) >= len(previous) else progress
        for record in new_records:
            source_event = record["event"]
            observed_at = iso_now()
            phase_names = {
                "SERVER_READY": ("GAME_INITIALIZED", "NETWORK_INITIALIZED"),
                "CLIENT_CONNECTING": ("NETWORK_INITIALIZED", "CONNECT_STARTED"),
                "CLIENT_CONNECTED": ("CONNECTED",),
                "MAP_LOADED": ("MAP_LOADED",),
                "GAME_STARTED": ("MAP_READY",),
                "REPLAY_STARTED": ("REPLAY_READY",),
            }.get(source_event, ())
            if source_event == "CLIENT_CONNECTED" and isinstance(record.get("assigned_player_slot"), int):
                phase_names += ("IDENTITY_ASSIGNED", "PLAYER_SLOT_ASSIGNED")
            for phase_name in phase_names:
                state["phase_events"].setdefault(phase_name, {
                    "observed_at": observed_at, "source": "native_progress",
                    "source_event": source_event,
                    "server_tick": record.get("server_tick"),
                    "local_tick": record.get("local_tick"),
                    "player_slot": record.get("assigned_player_slot", record.get("player_slot")),
                })

    def refresh() -> None:
        for role, state in processes.items():
            process = state["process"]
            if process is None:
                continue
            observe_progress(state, progress_records(state["directory"] / "progress.jsonl", state["participant"]))
            sample_resources(state)
            code = process.poll()
            if code is None:
                continue
            if state["finished_at"] is None:
                state["finished_at"] = iso_now()
                state["finished_monotonic"] = time.monotonic()
                sample_resources(state, force=True)
            evidence, _ = load_evidence_result(state["directory"] / "result.json")
            if evidence and evidence.get("controlled_exit") is True:
                raise SessionFailure("SERVER_CRASH" if role == "server" else "CLIENT_CRASH",
                                      f"{role} performed a controlled test exit at tick "
                                      f"{evidence.get('controlled_exit_tick')}", phase)
            # Capability/compatibility outcomes are application results, even when
            # the runtime returns their corresponding nonzero command exit code.
            if evidence and evidence["status"] != STATUS_PASS:
                raise SessionFailure(evidence["status"], f"{role} evidence: {evidence.get('message', evidence['status'])}", phase)
            if code != 0:
                raise SessionFailure("SERVER_CRASH" if role == "server" else "CLIENT_CRASH", f"{role} exited with code {code}", phase)
            if not any(record["event"] == "SESSION_COMPLETE" for record in state["progress"]):
                raise SessionFailure(f"{role.upper()}_CRASH", f"{role} exited before SESSION_COMPLETE", phase)

    def has_event(role: str, event: str) -> bool:
        return any(record["event"] == event for record in processes[role]["progress"])

    def await_phase(name: str, timeout_key: str, predicate: Any, timeout_status: str) -> None:
        nonlocal phase
        phase = name
        deadline = min(time.monotonic() + session[timeout_key], started + total_timeout)
        while True:
            refresh()
            if predicate():
                return
            if time.monotonic() >= deadline:
                raise SessionFailure(timeout_status, f"{name} exceeded its deadline", name)
            # Polling only observes machine-readable progress, never starts a
            # client based on a fixed startup delay.
            time.sleep(0.02)

    try:
        # There is no portable socket handoff into the existing SDL_Net listener.
        # Release immediately before spawn; SERVER_READY proves the real bind.
        reservation.close()
        launch("server")
        await_phase("server_startup", "startup_timeout_seconds",
                    lambda: has_event("server", "SERVER_READY"), "SERVER_STARTUP_TIMEOUT")
        for role in processes:
            if role == "server":
                continue
            if state_index := processes[role]["index"]:
                if state_index > 1 and session["late_join_tick"]:
                    await_phase("late_join_ready", "session_timeout_seconds",
                                lambda: has_event("server", "LATE_JOIN_READY"), "LATE_JOIN_READINESS_TIMEOUT")
            phase = "client_connection"
            launch(role)
            await_phase("client_connection", "connection_timeout_seconds",
                        lambda: has_event(role, "CLIENT_CONNECTED"), "CONNECTION_TIMEOUT")
            await_phase("client_join", "join_timeout_seconds",
                        lambda: has_event(role, "CLIENT_JOINED"), "JOIN_TIMEOUT")
        await_phase("simulation", "session_timeout_seconds",
                    lambda: all(has_event(role, "SESSION_COMPLETE") for role in processes), "SESSION_TIMEOUT")
        await_phase("shutdown", "shutdown_timeout_seconds",
                    lambda: all(state["process"].poll() is not None for state in processes.values()), "SHUTDOWN_TIMEOUT")
        for role, state in processes.items():
            evidence, error = load_evidence_result(state["directory"] / "result.json")
            if error:
                raise SessionFailure(f"{role.upper()}_CRASH", error, "evidence")
            if evidence and evidence["status"] != STATUS_PASS:
                raise SessionFailure(evidence["status"], f"{role} evidence status is {evidence['status']}", "evidence")
            if any(str(argument).startswith("--automatia-network-role=")
                   for argument in (state["command"] or [])):
                required = ("connection_verified", "join_verified", "clean_disconnect", "shutdown_verified")
                if not evidence or any(evidence.get(field) is not True for field in required):
                    raise SessionFailure(STATUS_FAIL, f"{role} did not verify the full connection lifecycle", "evidence")
                if "--automatia-network-scenario=movement" in (state["command"] or []):
                    if any(evidence.get(field) is not True for field in ("movement_verified", "turn_verified")):
                        raise SessionFailure(STATUS_FAIL, f"{role} did not observe player movement and turning", "evidence")
                if role == "server" and session["late_join_tick"]:
                    if evidence.get("late_join_verified") is not True:
                        raise SessionFailure(STATUS_FAIL, "server did not verify late-join catch-up", "evidence")
                if role == "server" and getattr(options, "network_capsule", None):
                    if evidence.get("capsule_boundary_verified") is not True:
                        raise SessionFailure(STATUS_FAIL, "server did not verify capsule initial boundary", "evidence")
                required_events = {"CLIENT_CONNECTED", "CLIENT_JOINED", "CLIENT_DISCONNECTED", "SESSION_COMPLETE"}
                if role == "server":
                    required_events.add("SERVER_SHUTDOWN")
                observed = {record["event"] for record in state["progress"]}
                if not required_events <= observed:
                    raise SessionFailure(STATUS_FAIL, f"{role} is missing lifecycle progress events", "evidence")
        expected_slots = set(range(1, session["client_count"] + 1))
        observed_slots = set()
        for role, state in processes.items():
            if role == "server":
                continue
            for event in state["progress"]:
                if event.get("event") == "CLIENT_CONNECTED" and isinstance(event.get("assigned_player_slot"), int):
                    observed_slots.add(event["assigned_player_slot"])
        if observed_slots != expected_slots or session["expected_highest_player_slot"] not in observed_slots:
            raise SessionFailure(STATUS_FAIL,
                                 f"player slot assignment mismatch: expected {sorted(expected_slots)}, "
                                 f"observed {sorted(observed_slots)}", "slot_assignment")
        if session["minimum_fault_drops"]:
            fault_metadata = read_json(processes["server"]["directory"] / "metadata.json").get("faults", {})
            if fault_metadata.get("dropped_messages", 0) < session["minimum_fault_drops"]:
                raise SessionFailure(STATUS_FAIL, "requested packet loss was not exercised", "evidence")
        reference = getattr(options, "reference_server_timeline", None) or session.get("reference_server_timeline")
        if reference:
            comparison = compare_server_timelines(Path(expand(str(reference), replacements)), run_directory)
            write_json(run_directory / "comparison.json", comparison)
            if comparison["status"] != STATUS_PASS:
                raise SessionFailure(STATUS_FAIL, "authoritative server timeline diverged from reference", "comparison")
        phase = "complete"
    except SessionFailure as exc:
        status, phase, message = exc.status, exc.phase, str(exc)
    except RunnerConfigError as exc:
        status, message = STATUS_ERROR, str(exc)
    except (OSError, ValueError, TypeError) as exc:
        status, message = STATUS_ERROR, f"multiplayer runner error: {exc}"
    finally:
        reservation.close()
        for state in processes.values():
            process = state["process"]
            if process is not None and process.poll() is None:
                state["terminated_by_runner"] = True
                terminate_process(process)
            for stream in state["streams"]:
                stream.close()

    public_processes: Dict[str, Any] = {}
    startup_rows: List[Dict[str, Any]] = []
    for role, state in processes.items():
        try:
            observe_progress(state, progress_records(state["directory"] / "progress.jsonl", state["participant"]))
        except SessionFailure:
            pass
        if state["finished_at"] is None:
            state["finished_at"] = iso_now()
            state["finished_monotonic"] = time.monotonic()
        sample_resources(state, force=True)
        startup_report = startup_report_for_state(state)
        write_json(state["directory"] / "startup_report.json", startup_report)
        startup_rows.append({
            "role": role, "participant": state["participant"],
            "player_slot": state["index"], "pid": startup_report["pid"],
            "started_at": startup_report["started_at"],
            "finished_at": startup_report["finished_at"],
            "elapsed_seconds": startup_report["elapsed_seconds"],
            "phase_timestamps": startup_report["phase_timestamps"],
            "unobserved_phases": startup_report["unobserved_phases"],
            "resource": startup_report["resource"],
            "report": str(state["directory"] / "startup_report.json"),
        })
        process = state["process"]
        evidence, evidence_error = load_evidence_result(state["directory"] / "result.json")
        progress = state["progress"]
        latest = progress[-1] if progress else {}
        ticks = [record.get("server_tick", record.get("local_tick", record.get("client_tick")))
                 for record in progress]
        ticks = [tick for tick in ticks if isinstance(tick, int)]
        record = {
            "runner_result_version": RUNNER_VERSION,
            "required": True,
            "expected_status": STATUS_PASS,
            "run_directory": str(state["directory"]),
            "participant": state["participant"], "evidence_directory": str(state["directory"]),
            "evidence_mode": state["evidence_mode"], "command": state["command"] or [],
            "started": process is not None, "pid": process.pid if process is not None else None,
            "process_exit_code": process.poll() if process is not None else None,
            "terminated_by_runner": state["terminated_by_runner"],
            "latest_tick": max(ticks) if ticks else evidence.get("end_tick") if evidence else None,
            "latest_progress_event": latest.get("event"),
            "latest_network_event": latest_network_event(state["directory"]) or latest.get("last_network_event"),
            "result": evidence, "evidence_error": evidence_error,
            "progress_events": [item["event"] for item in progress],
            "startup_report": str(state["directory"] / "startup_report.json"),
            "phase_timestamps": startup_report["phase_timestamps"],
            "resource": startup_report["resource"],
        }
        crash_status = "SERVER_CRASH" if role == "server" else "CLIENT_CRASH"
        if status in {"SERVER_CRASH", "CLIENT_CRASH"} and (
                (evidence and evidence.get("controlled_exit") is True)
                or (process is not None and process.poll() not in (None, 0))
                or evidence_error):
            record["status"] = crash_status
        elif evidence and evidence.get("status") != STATUS_PASS:
            record["status"] = evidence.get("status")
        elif process is not None and process.poll() == 0 and any(item["event"] == "SESSION_COMPLETE" for item in progress):
            record["status"] = STATUS_PASS
        elif status in {"SERVER_CRASH", "CLIENT_CRASH"}:
            record["status"] = status
        elif status.endswith("_TIMEOUT"):
            record["status"] = status
        else:
            record["status"] = STATUS_ERROR if process is not None else STATUS_SKIPPED
        record["exit_code"] = status_exit_code(record["status"])
        public_processes[role] = record
        write_json(state["directory"] / "runner_result.json", record)
        validate_result_consistency(record, record.get("process_exit_code"))
    write_json(run_directory / "startup_report.json", {
        "startup_report_version": STARTUP_REPORT_VERSION,
        "runner_version": RUNNER_VERSION,
        "test": definition.get("name"),
        "run_directory": str(run_directory),
        "phase_semantics": "timestamps are runner observations of native progress; null means not emitted",
        "participants": startup_rows,
    })
    server_network_path = processes["server"]["directory"] / "network_timeline.jsonl"
    if server_network_path.is_file():
        # One authoritative copy for convenient session inspection; no giant log
        # concatenation or duplicate per-client world snapshots.
        (run_directory / "network_timeline.jsonl").write_bytes(server_network_path.read_bytes())
    observed_status = status
    status, message, expected_observed_status = apply_expected_status(definition, observed_status, message)
    result = runner_result(
        definition, status, run_directory, started_at=started_at, finished_at=iso_now(),
        elapsed_seconds=round(time.monotonic() - started, 3), phase=phase, message=message,
        authority="SERVER", host="127.0.0.1", port=selected_port, data_directory=str(data_dir),
        timeout_seconds=total_timeout, client_count=session["client_count"], processes=public_processes,
        server_mode=session["server_mode"], server_player_slot=None,
        remote_clients=session["client_count"],
        total_active_player_characters=session["total_active_player_characters"],
        build_revision=build_revision(repo_root),
        artifact_versions=artifact_versions(run_directory),
        latest_tick=public_processes["server"]["latest_tick"],
        latest_network_event=public_processes["server"]["latest_network_event"],
        observed_status=observed_status,
        expected_observed_status=expected_observed_status,
    )
    if comparison:
        result["comparison"] = comparison
        result["first_known_divergence_tick"] = comparison["first_known_divergence_tick"]
        result["failure_categories"] = comparison["failure_categories"]
    write_json(run_directory / "session_result.json", result)
    write_json(run_directory / "runner_result.json", result)
    write_session_manifest(run_directory, definition, build_dir, data_dir, result, public_processes)
    validate_multiplayer_artifacts(run_directory, result, public_processes)
    verify_result_file(result)
    print(f"{definition['name']}: {status} ({run_directory})")
    return session_status_exit_code(status), result


def run_multiplayer_verification(definition: Dict[str, Any], options: argparse.Namespace,
                                 parent_directory: Optional[Path] = None) -> Tuple[int, Dict[str, Any]]:
    """Require a fresh record, exact independent repeat, then handler playback."""
    repo_root = Path(options.repo_root).resolve()
    root = Path(options.results_root)
    if not root.is_absolute():
        root = repo_root / root
    # Verification runs can be nested below a suite directory and then below
    # record/repeat/playback participant directories. Keep this container label
    # short so capsule atomic-write paths stay below the Windows MAX_PATH
    # boundary even for the longest definition names.
    directory = unique_run_directory(parent_directory or root, "verification")
    started_at = iso_now()
    stages = []
    reference = None
    code = EXIT_PASS
    for phase in ("record", "repeat", "playback"):
        phase_definition = json.loads(json.dumps(definition))
        phase_definition["name"] = definition["name"] + "-" + phase
        phase_definition["session"].pop("verification", None)
        phase_options = argparse.Namespace(**vars(options))
        phase_options.network_replay = None
        phase_options.network_capsule = None
        phase_options.reference_server_timeline = reference if phase != "record" else None
        if phase == "playback":
            cross_build_dir = getattr(options, "cross_build_dir", None)
            if cross_build_dir:
                cross_build_path = Path(cross_build_dir)
                if not cross_build_path.is_absolute():
                    cross_build_path = repo_root / cross_build_path
                if not cross_build_path.is_dir():
                    raise RunnerConfigError(f"cross-build directory is unavailable: {cross_build_path}")
                phase_options.build_dir = str(cross_build_path.resolve())
            if definition["session"]["verification"] == "record_repeat_capsule":
                phase_options.network_capsule = str(Path(reference) / "server" / "bug-capsule")
            else:
                phase_options.network_replay = str(Path(reference) / "server" / "network_replay.json")
        code, result = run_multiplayer_definition(phase_definition, phase_options, directory, directory_label=phase)
        fault_comparison = None
        if code == EXIT_PASS and reference is not None:
            source_schedule = Path(reference) / "server" / "fault_schedule.jsonl"
            candidate_schedule = Path(result["run_directory"]) / "server" / "fault_schedule.jsonl"
            if source_schedule.is_file() and source_schedule.stat().st_size:
                source_rows = canonical_fault_schedule(source_schedule)
                candidate_rows = canonical_fault_schedule(candidate_schedule) if candidate_schedule.is_file() else []
                fault_comparison = dict(status=STATUS_PASS if source_rows == candidate_rows else STATUS_FAIL,
                                        reference_samples=len(source_rows), candidate_samples=len(candidate_rows))
                write_json(Path(result["run_directory"]) / "fault_comparison.json", fault_comparison)
                if fault_comparison["status"] != STATUS_PASS:
                    code = EXIT_FAIL
                    result["status"] = STATUS_FAIL
        stages.append(dict(phase=phase, status=result["status"], run_directory=result["run_directory"],
                           message=result.get("message"), latest_tick=result.get("latest_tick"),
                           comparison=result.get("comparison"), fault_comparison=fault_comparison))
        if code != EXIT_PASS:
            break
        if phase == "record":
            reference = result["run_directory"]
    overall = runner_result(definition, stages[-1]["status"], directory, started_at=started_at,
                            finished_at=iso_now(), authority="SERVER", phase=stages[-1]["phase"],
                            verification=definition["session"]["verification"], stages=stages,
                            message=stages[-1].get("message"), latest_tick=stages[-1].get("latest_tick"),
                            config=options.config,
                            server_mode=definition["session"]["server_mode"], server_player_slot=None,
                            remote_clients=definition["session"]["client_count"],
                            total_active_player_characters=definition["session"]["total_active_player_characters"],
                            build_a={"directory": str(options.build_dir), "revision": build_revision(repo_root)},
                            build_b={"directory": str(getattr(options, "cross_build_dir", "")),
                                     "revision": build_revision(repo_root)}
                            if getattr(options, "cross_build_dir", None) else None)
    write_json(directory / "session_result.json", overall)
    write_json(directory / "runner_result.json", overall)
    write_json(directory / "startup_report.json", {
        "startup_report_version": STARTUP_REPORT_VERSION,
        "runner_version": RUNNER_VERSION,
        "test": definition.get("name"),
        "run_directory": str(directory),
        "phase_semantics": "stage reports are indexed here; unavailable stages have no process participants",
        "participants": [],
        "stages": [
            {"phase": stage["phase"],
             "report": str(Path(stage["run_directory"]) / "startup_report.json")}
            for stage in stages
        ],
    })
    write_session_manifest(directory, definition, Path(options.build_dir).resolve(),
                           Path(getattr(options, "data_dir", None) or repo_root).resolve(), overall, {})
    validate_multiplayer_artifacts(directory, overall, {})
    verify_result_file(overall)
    print(f"{definition['name']} verification: {overall['status']} ({directory})")
    return code, overall


def multiplayer_self_test(options: argparse.Namespace, fixture: Path, definitions: Path) -> int:
    """Exercise supervision using fixtures; this is never gameplay acceptance."""
    common = {
        "automatia_test_version": DEFINITION_VERSION, "type": "multiplayer",
        "classification": "MULTIPLAYER_LOCAL", "timeout_seconds": 20,
        "result_mode": "evidence",
    }
    scenarios = {
        "pass": (EXIT_PASS, STATUS_PASS),
        "server_crash": (EXIT_CRASH, "SERVER_CRASH"),
        "client_crash": (EXIT_CRASH, "CLIENT_CRASH"),
        "controlled_server_exit": (EXIT_CRASH, "SERVER_CRASH"),
        "controlled_client_exit": (EXIT_CRASH, "CLIENT_CRASH"),
        "server_startup_timeout": (EXIT_TIMEOUT, "SERVER_STARTUP_TIMEOUT"),
        "connection_timeout": (EXIT_TIMEOUT, "CONNECTION_TIMEOUT"),
        "join_timeout": (EXIT_TIMEOUT, "JOIN_TIMEOUT"),
        "session_timeout": (EXIT_TIMEOUT, "SESSION_TIMEOUT"),
        "shutdown_timeout": (EXIT_TIMEOUT, "SHUTDOWN_TIMEOUT"),
        "invalid_progress": (EXIT_ERROR, STATUS_ERROR),
        "future_progress": (EXIT_ERROR, STATUS_ERROR),
        "missing_server_evidence": (EXIT_CRASH, "SERVER_CRASH"),
        "missing_client_evidence": (EXIT_CRASH, "CLIENT_CRASH"),
    }
    passing: List[Dict[str, Any]] = []
    for scenario, (expected_code, expected_status) in scenarios.items():
        name = "runner_multiplayer_fixture_" + scenario
        process = lambda role: {
            "executable": sys.executable, "evidence_mode": "native",
            "arguments": [str(fixture), "multiplayer", role, scenario, "{evidence_root}", "{port}"],
        }
        value = dict(common, name=name, session={
            "server": process("server"), "client": process("client"),
            # Keep the fixture deadlines bounded while allowing a cold Windows
            # Python child to create its startup evidence before a timeout path
            # terminates it.  These are runner self-test deadlines, not game
            # acceptance timings; the fixture sleeps longer than every phase
            # deadline below when it is meant to exercise a timeout.
            "startup_timeout_seconds": 8 if scenario == "server_startup_timeout" else 10,
            "connection_timeout_seconds": 8 if scenario == "connection_timeout" else 10,
            "join_timeout_seconds": 8 if scenario == "join_timeout" else 10,
            "session_timeout_seconds": 8 if scenario == "session_timeout" else 10,
            "shutdown_timeout_seconds": 8,
        })
        write_json(definitions / f"{name}.json", value)
        definition = validate_definition(value, definitions / f"{name}.json")
        code, result = run_multiplayer_definition(definition, options)
        if code != expected_code or result["status"] != expected_status:
            print(f"multiplayer fixture {scenario}: expected {expected_status}/{expected_code}, got {result['status']}/{code}", file=sys.stderr)
            return EXIT_ERROR
        if result.get("host") != "127.0.0.1" or not isinstance(result.get("port"), int) or result["port"] == 0:
            print("multiplayer fixture did not record a loopback port", file=sys.stderr)
            return EXIT_ERROR
        for role, process_result in result["processes"].items():
            if process_result["started"]:
                if process_result["process_exit_code"] is None:
                    print(f"multiplayer fixture leaked {role} process", file=sys.stderr)
                    return EXIT_ERROR
                directory = Path(process_result["evidence_directory"])
                if not (directory / "progress.jsonl").is_file() or not (directory / "metadata.json").is_file():
                    print(f"multiplayer fixture {scenario} lost {role} progress/metadata evidence", file=sys.stderr)
                    return EXIT_ERROR
                metadata = read_json(directory / "metadata.json")
                if Path(metadata["cwd"]).resolve() != directory.resolve():
                    print("multiplayer fixture process working directory was not isolated", file=sys.stderr)
                    return EXIT_ERROR
        if scenario == "server_startup_timeout" and result["processes"]["client"]["started"]:
            print("multiplayer fixture launched client before server readiness", file=sys.stderr)
            return EXIT_ERROR
        if scenario == "client_crash" and not result["processes"]["server"]["terminated_by_runner"]:
            print("multiplayer fixture failed to clean up server after client crash", file=sys.stderr)
            return EXIT_ERROR
        if scenario == "pass":
            passing.append(result)
            required_events = {"CLIENT_CONNECTED", "CLIENT_JOINED", "CLIENT_DISCONNECTED", "SESSION_COMPLETE"}
            if not required_events.issubset(result["processes"]["client"]["progress_events"]):
                print("multiplayer fixture did not observe full client lifecycle", file=sys.stderr)
                return EXIT_ERROR
            if result["processes"]["server"]["terminated_by_runner"] or result["processes"]["client"]["terminated_by_runner"]:
                print("multiplayer fixture successful shutdown was forced", file=sys.stderr)
                return EXIT_ERROR
    # A second actual UDP fixture run must produce the same exact server oracle.
    definition, _ = resolve_definition("runner_multiplayer_fixture_pass", options)
    code, repeated = run_multiplayer_definition(definition, options)
    if code != EXIT_PASS:
        return EXIT_ERROR
    reference_directory = Path(passing[0]["run_directory"])
    candidate_directory = Path(repeated["run_directory"])
    comparison = compare_server_timelines(reference_directory, candidate_directory)
    if comparison["status"] != STATUS_PASS or comparison["reference_samples"] != 5:
        print("multiplayer fixture authoritative timeline did not repeat exactly", file=sys.stderr)
        return EXIT_ERROR
    divergent = candidate_directory / "divergence-fixture"
    divergent.mkdir()
    records = (candidate_directory / "server" / "timeline.jsonl").read_text(encoding="utf-8").splitlines()
    state = json.loads(records[2])
    state["root_hash"] += 1
    state["categories"]["SERVER_PLAYERS"] += 1
    records[2] = json.dumps(state)
    (divergent / "timeline.jsonl").write_text("\n".join(records) + "\n", encoding="utf-8")
    (divergent / "network_timeline.jsonl").write_bytes(
        (candidate_directory / "server" / "network_timeline.jsonl").read_bytes())
    mismatch = compare_server_timelines(reference_directory, divergent)
    if (mismatch["status"] != STATUS_FAIL or mismatch["first_known_divergence_tick"] != 2
            or mismatch["failure_categories"] != ["SERVER_PLAYERS"]
            or mismatch["participant"] != "CLIENT_1"
            or mismatch["latest_network_event"]["message_type"] != "MOVE_FORWARD"):
        print("multiplayer fixture first-divergence report lost authoritative/event detail", file=sys.stderr)
        return EXIT_ERROR
    # Invalid/missing server evidence cannot silently compare as two empty runs.
    empty = divergent / "empty.jsonl"
    empty.write_text("", encoding="utf-8")
    for invalid in (empty, divergent / "missing.jsonl"):
        try:
            compare_server_timelines(reference_directory, invalid)
        except RunnerConfigError:
            pass
        else:
            print("multiplayer fixture comparison accepted missing/empty evidence", file=sys.stderr)
            return EXIT_ERROR
    unavailable = dict(common, name="runner_multiplayer_fixture_steam_unavailable",
                       classification="MULTIPLAYER_STEAM", session=definition["session"])
    validated = validate_definition(unavailable, definitions / "steam.json")
    code, result = run_multiplayer_definition(validated, options)
    if code != EXIT_REQUIREMENT_NOT_AVAILABLE or result["processes"]:
        print("multiplayer fixture Steam gate launched without capability", file=sys.stderr)
        return EXIT_ERROR
    missing_assets = dict(common, name="runner_multiplayer_fixture_assets_unavailable",
                          session=dict(definition["session"], required_paths=["{session_root}/absent-assets"]))
    code, result = run_multiplayer_definition(validate_definition(missing_assets, definitions / "assets.json"), options)
    if code != EXIT_REQUIREMENT_NOT_AVAILABLE or result["processes"]:
        print("multiplayer fixture missing assets did not report capability unavailability", file=sys.stderr)
        return EXIT_ERROR
    for invalid_session in (dict(definition["session"], host="0.0.0.0"),
                            dict(definition["session"], port=True),
                            dict(definition["session"], startup_timeout_seconds=float("nan"))):
        try:
            validate_definition(dict(common, name="invalid-session", session=invalid_session), definitions / "invalid.json")
        except RunnerConfigError:
            pass
        else:
            print("multiplayer fixture accepted unsafe/invalid session configuration", file=sys.stderr)
            return EXIT_ERROR
    if aggregate_status(["SERVER_CRASH"]) != STATUS_CRASH or aggregate_status(["JOIN_TIMEOUT"]) != STATUS_TIMEOUT:
        print("multiplayer fixture suite swallowed a process failure", file=sys.stderr)
        return EXIT_ERROR
    print("runner multiplayer fixture self-test: PASS (not Barony gameplay acceptance)")
    return EXIT_PASS


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.command == "create-steam-session":
        try:
            return create_steam_session_descriptor(args)
        except RunnerConfigError as exc:
            print(f"automatia Steam descriptor configuration error: {exc}", file=sys.stderr)
            return EXIT_CONFIG
    if args.command == "verify-steam-session":
        try:
            return verify_steam_session(args)
        except RunnerConfigError as exc:
            print(f"automatia Steam verification configuration error: {exc}", file=sys.stderr)
            return EXIT_CONFIG
    if args.command in {"network-host", "network-client"}:
        try:
            return run_external_network_participant(args, "HOST" if args.command == "network-host" else "CLIENT")
        except RunnerConfigError as exc:
            print(f"automatia network participant configuration error: {exc}", file=sys.stderr)
            return EXIT_CONFIG
    if args.command == "verify-network-session":
        try:
            return verify_network_session(args)
        except RunnerConfigError as exc:
            print(f"automatia network verification configuration error: {exc}", file=sys.stderr)
            return EXIT_CONFIG
    if args.command == "compare":
        try:
            comparison = compare_server_timelines(Path(args.reference), Path(args.candidate))
            if args.output:
                write_json(Path(args.output), comparison)
            print(json.dumps(comparison, indent=2, sort_keys=True))
            return status_exit_code(comparison["status"])
        except RunnerConfigError as exc:
            print(f"automatia comparison configuration error: {exc}", file=sys.stderr)
            return EXIT_CONFIG
    if args.command == "self-test":
        if not args.repo_root:
            args.repo_root = str(Path(__file__).resolve().parents[1])
        return self_test(args)
    options = make_options(args)
    try:
        if args.command == "list":
            return list_config(options)
        if args.command == "run":
            definition, _ = resolve_definition(args.test, options)
            code, _ = run_definition(definition, options)
            return code
        if args.command == "suite":
            suite, _ = resolve_suite(args.suite, options)
            return run_suite(suite, options)
        parser.error(f"unknown command: {args.command}")
    except RunnerConfigError as exc:
        print(f"automatia runner configuration error: {exc}", file=sys.stderr)
        return EXIT_CONFIG
    except RunnerIntegrityError as exc:
        print(f"automatia runner internal error: {exc}", file=sys.stderr)
        return EXIT_ERROR
    except (OSError, ValueError, TypeError) as exc:
        print(f"automatia runner error: {exc}", file=sys.stderr)
        return EXIT_ERROR
    return EXIT_ERROR


if __name__ == "__main__":
    raise SystemExit(main())
