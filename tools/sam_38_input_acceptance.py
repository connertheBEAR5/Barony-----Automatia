#!/usr/bin/env python3
"""Run the disposable SAM 3.8 Lua input-control fixture in isolated profiles."""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "automatia-tests" / "sam-3.8-input-fixture"
MOD_ID = "sam-3.8-input-fixture"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--barony", required=True, type=Path, help="Automatia barony.exe")
    parser.add_argument("--datadir", required=True, type=Path, help="game asset directory")
    parser.add_argument("--results", required=True, type=Path, help="new, dedicated result directory")
    parser.add_argument("--timeout", type=int, default=90)
    parser.add_argument("--watchdog", type=int, default=45)
    args = parser.parse_args()
    if not args.barony.is_file() or not args.datadir.is_dir():
        parser.error("--barony must be a file and --datadir must be a directory")
    if args.timeout <= args.watchdog or args.watchdog < 1:
        parser.error("--timeout must exceed a positive --watchdog")
    if args.results.exists():
        parser.error(f"results path already exists; choose a new path: {args.results}")
    args.results.mkdir(parents=True)
    profile = args.results / "profile"
    mods = profile / "mods"
    mods.mkdir(parents=True)
    shutil.copytree(FIXTURE, mods / MOD_ID)
    command = [
        str(args.barony), f"-samtest={MOD_ID}", f"-samtesttimeout={args.watchdog}",
        "-samtestseed=1515000001", "-windowed", "-size=1280x720", "--nosteam",
        "-nosound", f"-datadir={args.datadir}",
    ]
    process_log = args.results / "process.log"
    sam_log = profile / "sam_log.txt"
    started = time.monotonic()
    error = ""
    return_code = None
    status = "LAUNCH_ERROR"
    try:
        with process_log.open("w", encoding="utf-8", errors="replace") as log:
            proc = subprocess.run(command, cwd=profile, stdin=subprocess.DEVNULL,
                                  stdout=log, stderr=subprocess.STDOUT,
                                  timeout=args.timeout, check=False)
            return_code = proc.returncode
        status = "PASS" if return_code == 0 else ("CRASH" if return_code is not None and return_code < 0 else "FAIL")
    except subprocess.TimeoutExpired:
        status, error = "PROCESS_TIMEOUT", f"process exceeded {args.timeout} seconds"
    except OSError as exc:
        error = str(exc)

    process_text = process_log.read_text(encoding="utf-8", errors="replace") if process_log.exists() else ""
    sam_text = sam_log.read_text(encoding="utf-8", errors="replace") if sam_log.exists() else ""
    if "SAM 3.8 INPUT FIXTURE:" not in sam_text:
        status = "NO_FIXTURE_COMPLETION" if status == "PASS" else status
        if not error:
            error = "SAM fixture did not write its completion marker"
    checks = [line.strip() for line in sam_text.splitlines()
              if "3.8 input:" in line or "SAM 3.8 INPUT FIXTURE:" in line]
    failed_checks = [line for line in checks if "FAIL  3.8 input:" in line]
    movement_pass = any("held input moves player through game controls" in line and "FAIL" not in line for line in checks)
    evidence = {
        "tool": "sam_38_input_acceptance", "barony": str(args.barony.resolve()),
        "datadir": str(args.datadir.resolve()), "fixture": str(FIXTURE),
        "command": command, "status": status, "return_code": return_code,
        "elapsed_seconds": round(time.monotonic() - started, 2),
        "runtime_checks": checks, "failed_checks": failed_checks,
        "movement_claim": "PASS" if movement_pass else "FAIL_OR_UNPROVEN",
        "process_log": str(process_log), "sam_log": str(sam_log) if sam_log.exists() else "",
        "error": error,
        "interpretation": "A successful exit proves the SAM test callback completed; movement is reported independently from runtime callback status.",
        "process_errors": [line for line in process_text.splitlines() if "error" in line.lower() or "exception" in line.lower()],
    }
    report = args.results / "acceptance.json"
    report.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    print(f"{status}: SAM scripted input acceptance (exit={return_code})")
    for line in checks:
        print(f"  {line}")
    if error:
        print(f"ERROR: {error}", file=sys.stderr)
    print(f"report: {report}")
    return 0 if status == "PASS" and not failed_checks else 1


if __name__ == "__main__":
    raise SystemExit(main())
