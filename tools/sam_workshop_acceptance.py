#!/usr/bin/env python3
"""Run downloaded SAM Workshop mods one at a time in isolated Barony profiles."""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--workshop-root", type=Path, required=True)
    parser.add_argument("--barony", type=Path, required=True)
    parser.add_argument("--datadir", type=Path, required=True)
    parser.add_argument("--results", type=Path, required=True)
    parser.add_argument("--watchdog-seconds", type=int, default=20)
    parser.add_argument("--process-timeout", type=int, default=60)
    parser.add_argument("--limit", type=int, default=0,
                        help="run only the first N mods (0 means all)")
    parser.add_argument("--walk-delay-seconds", type=int, default=0,
                        help="enable Automatia keyboard/evidence control and hold W after this delay")
    parser.add_argument("--walk-duration-seconds", type=int, default=3,
                        help="duration of the optional live W hold")
    return parser.parse_args()


def discover(root: Path) -> list[tuple[Path, dict]]:
    mods = []
    for folder in sorted(root.iterdir()):
        manifest_path = folder / "mod.json"
        if not folder.is_dir() or not manifest_path.is_file():
            continue
        try:
            manifest = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
        except (OSError, UnicodeError, json.JSONDecodeError) as exc:
            manifest = {"name": folder.name, "_manifest_error": str(exc)}
        mods.append((folder, manifest))
    return mods


def first_custom_class(source: Path, manifest: dict) -> str:
    for relative in manifest.get("classes", []):
        try:
            definition = json.loads((source / relative).read_text(encoding="utf-8-sig"))
        except (OSError, UnicodeError, json.JSONDecodeError, TypeError):
            continue
        class_id = definition.get("id")
        if isinstance(class_id, str) and ":" in class_id:
            return class_id
    return ""


def first_custom_race(source: Path, manifest: dict) -> str:
    for relative in manifest.get("races", []):
        try:
            definition = json.loads((source / relative).read_text(encoding="utf-8-sig"))
        except (OSError, UnicodeError, json.JSONDecodeError, TypeError):
            continue
        race_id = definition.get("id")
        if isinstance(race_id, str) and ":" in race_id:
            return race_id
    return ""


def run_one(source: Path, manifest: dict, args: argparse.Namespace) -> dict:
    mod_id = source.name
    # Reuse one disposable profile across mods. Besides preserving a clean
    # separation from the installed game, this lets Barony reuse its generated
    # model cache instead of rebuilding hundreds of megabytes for every mod.
    run_dir = args.results / "profile"
    mods_dir = run_dir / "mods"
    destination = mods_dir / mod_id
    destination.parent.mkdir(parents=True, exist_ok=True)
    # This profile belongs to this acceptance run. Remove only the previous
    # Workshop copies so each launch tests exactly one mod; otherwise stale
    # manifests remain mounted and can make a later mod fail for an earlier
    # mod's declaration errors.
    for stale_mod in mods_dir.iterdir():
        if stale_mod.is_dir() and stale_mod.name.isdigit():
            shutil.rmtree(stale_mod)
    shutil.copytree(source, destination)

    # Isolate writes from both Workshop originals and the user's game profile.
    for relative in (Path("lang/en.txt"), Path("data/lights.json")):
        source_data = args.datadir / relative
        if source_data.is_file():
            target = run_dir / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source_data, target)

    evidence_dir = (run_dir / "automatia-evidence").resolve()
    evidence_before = set()
    if args.walk_delay_seconds > 0 and evidence_dir.is_dir():
        evidence_before = set(evidence_dir.glob("run-*/screenshots/tick_*_computer_use.png"))

    command = [
        str(args.barony), f"-samtest={mod_id}",
        f"-samtesttimeout={args.watchdog_seconds}",
        "-samtestseed=1515000001", "-windowed", "-size=1280x720",
        "--nosteam", "-nosound", f"-datadir={args.datadir}",
    ]
    if args.walk_delay_seconds > 0:
        command.extend([
            "--automatia-debug-ui", "--automatia-debug-keyboard",
            "--automatia-results", str(evidence_dir), "--automatia-screenshots",
        ])
    class_id = first_custom_class(source, manifest)
    if class_id:
        command.append(f"-samtestclass={class_id}")
    race_id = first_custom_race(source, manifest) if not class_id else ""
    if race_id:
        command.append(f"-samtestrace={race_id}")
    log_path = args.results / f"{mod_id}.process.log"
    start = time.monotonic()
    status = "PROCESS_ERROR"
    return_code = None
    error = ""
    try:
        with log_path.open("w", encoding="utf-8", errors="replace") as log:
            if args.walk_delay_seconds > 0:
                proc = subprocess.Popen(
                    command, cwd=run_dir, stdin=subprocess.PIPE,
                    stdout=log, stderr=subprocess.STDOUT,
                )
                try:
                    # The engine may spend a long time loading models on its first
                    # run. Wait for the SAM test hook to confirm that the mod was
                    # mounted before sending gameplay input; a fixed post-launch
                    # sleep can otherwise send W to the splash screen and report a
                    # false input failure.
                    startup_deadline = start + max(
                        1, args.process_timeout - args.walk_duration_seconds - 10
                    )
                    ready_marker = f"Mounted mods/{mod_id} for this test run."
                    mounted_ready = False
                    while time.monotonic() < startup_deadline:
                        if proc.poll() is not None:
                            return_code = proc.returncode
                            break
                        try:
                            mounted_ready = ready_marker in log_path.read_text(
                                encoding="utf-8", errors="replace"
                            )
                        except OSError:
                            mounted_ready = False
                        if mounted_ready:
                            break
                        time.sleep(0.25)

                    if not mounted_ready and proc.poll() is None:
                        proc.kill()
                        return_code = proc.wait()
                        status = "GAME_START_TIMEOUT"
                        error = "game did not finish startup and mount the mod before the process timeout"
                    elif mounted_ready:
                        time.sleep(args.walk_delay_seconds)
                        for line in (
                            "get_automation_state",
                            "capture_evidence",
                            "key_down W",
                        ):
                            proc.stdin.write((line + "\n").encode("utf-8"))
                            proc.stdin.flush()
                        time.sleep(args.walk_duration_seconds)
                        for line in (
                            "get_automation_state",
                            "capture_evidence",
                            "key_up W",
                            "key_release_all",
                            "capture_evidence",
                            "quit",
                        ):
                            proc.stdin.write((line + "\n").encode("utf-8"))
                            proc.stdin.flush()
                        proc.stdin.close()
                        return_code = proc.wait(timeout=max(1, start + args.process_timeout - time.monotonic()))
                except (BrokenPipeError, OSError) as exc:
                    if proc.poll() is None:
                        try:
                            return_code = proc.wait(timeout=10)
                        except subprocess.TimeoutExpired:
                            proc.kill()
                            return_code = proc.wait()
                    else:
                        return_code = proc.returncode
                    status = "INTERACTIVE_CONTROL_FAILURE"
                    error = f"game closed or rejected the Automatia input pipe: {exc}"
                except subprocess.TimeoutExpired:
                    proc.kill()
                    return_code = proc.wait()
                    status = "PROCESS_TIMEOUT"
                    error = "interactive process did not exit after controlled quit"
                finally:
                    if proc.stdin and not proc.stdin.closed:
                        proc.stdin.close()
            else:
                proc = subprocess.run(
                    command, cwd=run_dir, stdin=subprocess.DEVNULL,
                    stdout=log, stderr=subprocess.STDOUT,
                    timeout=args.process_timeout, check=False,
                )
                return_code = proc.returncode
    except subprocess.TimeoutExpired:
        status = "PROCESS_TIMEOUT"
        error = f"process exceeded {args.process_timeout}s outer timeout"
    except OSError as exc:
        status = "LAUNCH_ERROR"
        error = str(exc)

    text = log_path.read_text(encoding="utf-8", errors="replace") if log_path.exists() else ""
    sam_log_source = run_dir / "sam_log.txt"
    sam_log_copy = args.results / f"{mod_id}.sam_log.txt"
    sam_text = ""
    if sam_log_source.is_file():
        shutil.copy2(sam_log_source, sam_log_copy)
        sam_text = sam_log_copy.read_text(encoding="utf-8", errors="replace")
    mounted = f"Mounted mods/{mod_id} for this test run." in text
    sam_declaration_errors = [
        line.strip() for line in sam_text.splitlines()
        if "!!! [" in line or " ERROR [" in line
    ]
    script_failure_lines = [
        line.strip() for line in text.splitlines()
        if "script(s) failed to load" in line or "failed to load" in line.lower()
        and ("lua" in line.lower() or "javascript" in line.lower() or "script" in line.lower())
    ]
    ui_responses = []
    for line in text.splitlines():
        marker = "AUTOMATIA_UI "
        if line.startswith(marker):
            try:
                ui_responses.append(json.loads(line[len(marker):]))
            except json.JSONDecodeError:
                pass
    held_w_observed = any(
        response.get("command") == "get_automation_state"
        and any(key.get("key", "").upper() == "W" and key.get("automatia_down")
                for key in response.get("keyboard", {}).get("held", []))
        for response in ui_responses
    )
    quit_accepted = any(response.get("command") == "quit" and response.get("accepted")
                        for response in ui_responses)
    evidence_files = []
    position_before = None
    position_during = None
    position_after = None
    if args.walk_delay_seconds > 0:
        evidence_files = [
            path for path in evidence_dir.glob("run-*/screenshots/tick_*_computer_use.png")
            if path.is_file() and path.stat().st_size > 1024 and path not in evidence_before
        ]
        if evidence_files:
            run_evidence_dir = evidence_files[0].parents[1]
            snapshots = []
            for path in sorted(evidence_files):
                try:
                    tick = int(path.stem.split("_")[1])
                    state_path = run_evidence_dir / "state" / f"tick_{tick:012d}.json"
                    snapshot = json.loads(state_path.read_text(encoding="utf-8"))
                    snapshots.append(snapshot.get("player", {}).get("position"))
                except (ValueError, OSError, UnicodeError, json.JSONDecodeError):
                    snapshots.append(None)
            if snapshots:
                position_before = snapshots[0]
            if len(snapshots) > 1:
                position_during = snapshots[1]
            if len(snapshots) > 2:
                position_after = snapshots[2]
    position_changed = bool(position_before is not None and position_during is not None
                            and position_before != position_during)
    interactive_failure = ""
    if args.walk_delay_seconds > 0:
        if not held_w_observed:
            interactive_failure = "Automatia did not report W held in live gameplay state"
        elif len(evidence_files) < 2:
            interactive_failure = "fewer than two valid interactive gameplay screenshots were saved"
        elif not position_changed:
            interactive_failure = "player position did not change between pre-walk and held-W evidence"
        elif not quit_accepted:
            interactive_failure = "Automatia did not acknowledge controlled quit"

    if status not in {"PROCESS_TIMEOUT", "LAUNCH_ERROR", "GAME_START_TIMEOUT", "INTERACTIVE_CONTROL_FAILURE"}:
        if return_code == 3 or script_failure_lines or sam_declaration_errors:
            status = "LOAD_OR_SCRIPT_FAILURE"
        elif args.walk_delay_seconds > 0 and interactive_failure:
            status = "INTERACTIVE_ACCEPTANCE_FAILURE"
            error = interactive_failure
        elif args.walk_delay_seconds > 0 and quit_accepted and mounted:
            status = "INTERACTIVE_CONTROLLED_EXIT"
        elif mounted and "No mod called sam_test_done" in text and return_code == 2:
            status = "LOADED_NO_SELF_TEST_CALLBACK"
        elif mounted and return_code == 0 and args.walk_delay_seconds > 0:
            status = "INTERACTIVE_CONTROLLED_EXIT"
        elif mounted and return_code == 0:
            status = "PASS"
        elif return_code == 2:
            status = "WATCHDOG_NO_COMPLETION"
        elif return_code is not None and return_code < 0:
            status = "CRASH"
        else:
            status = "UNEXPECTED_EXIT"

    return {
        "workshop_id": mod_id,
        "name": manifest.get("name", mod_id),
        "namespace": manifest.get("namespace", ""),
        "version": manifest.get("version", ""),
        "framework_min_version": manifest.get("framework_min_version", ""),
        "custom_class_tested": class_id,
        "custom_race_tested": race_id,
        "status": status,
        "return_code": return_code,
        "mounted": mounted,
        "elapsed_seconds": round(time.monotonic() - start, 2),
        "process_log": str(log_path),
        "sam_log": str(sam_log_copy) if sam_log_copy.is_file() else "",
        "script_failure_lines": script_failure_lines,
        "sam_declaration_errors": sam_declaration_errors,
        "interactive_walk": {
            "enabled": args.walk_delay_seconds > 0,
            "delay_seconds": args.walk_delay_seconds,
            "duration_seconds": args.walk_duration_seconds if args.walk_delay_seconds > 0 else 0,
            "gameplay_state_reported_w_held": held_w_observed,
            "player_position_before": position_before,
            "player_position_during_walk": position_during,
            "player_position_after_release": position_after,
            "player_position_changed": position_changed,
            "controlled_quit_acknowledged": quit_accepted,
            "screenshot_count": len(evidence_files),
            "screenshots": [str(path) for path in evidence_files],
        },
        "error": error,
    }


def main() -> int:
    args = parse_args()
    for path in (args.workshop_root, args.barony, args.datadir):
        if not path.exists():
            print(f"required path does not exist: {path}", file=sys.stderr)
            return 2
    if args.watchdog_seconds < 1 or args.process_timeout <= args.watchdog_seconds:
        print("process-timeout must exceed a positive watchdog-seconds", file=sys.stderr)
        return 2
    if args.walk_delay_seconds < 0 or args.walk_duration_seconds < 1:
        print("walk delay must be non-negative and walk duration must be positive", file=sys.stderr)
        return 2
    mods = discover(args.workshop_root)
    if args.limit > 0:
        mods = mods[:args.limit]
    if not mods:
        print(f"no SAM mod.json manifests found in {args.workshop_root}", file=sys.stderr)
        return 2
    args.results.mkdir(parents=True, exist_ok=False)
    results = []
    for index, (source, manifest) in enumerate(mods, 1):
        print(f"[{index}/{len(mods)}] {manifest.get('name', source.name)} ({source.name})",
              flush=True)
        try:
            result = run_one(source, manifest, args)
        except Exception as exc:  # preserve per-mod progress and report the setup failure
            result = {"workshop_id": source.name, "name": manifest.get("name", source.name),
                      "status": "SETUP_ERROR", "error": str(exc)}
        results.append(result)
        print(f"  {result['status']} exit={result.get('return_code')} "
              f"mounted={result.get('mounted')} elapsed={result.get('elapsed_seconds')}s",
              flush=True)
    report = {
        "tool": "sam_workshop_acceptance",
        "workshop_root": str(args.workshop_root),
        "barony_executable": str(args.barony),
        "datadir": str(args.datadir),
        "watchdog_seconds": args.watchdog_seconds,
        "mods_tested": len(results),
        "results": results,
    }
    report_path = args.results / "acceptance.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"report: {report_path}")
    failures = {"LOAD_OR_SCRIPT_FAILURE", "PROCESS_TIMEOUT", "LAUNCH_ERROR", "CRASH",
                "UNEXPECTED_EXIT", "SETUP_ERROR", "INTERACTIVE_ACCEPTANCE_FAILURE"}
    return 1 if any(item.get("status") in failures for item in results) else 0


if __name__ == "__main__":
    raise SystemExit(main())
