# Automatia unattended test runner

Last verified against `HEAD` `17d226ce` on 2026-10-13.

`tools/automatia_test.py` is a standard-library Python process runner. It
loads versioned definitions and suites, launches only explicitly requested
commands, records structured artifacts, validates result consistency, and
returns a suite exit code.

## Commands

```powershell
python tools/automatia_test.py self-test --repo-root .
python tools/automatia_test.py list --repo-root . `
  --build-dir build-codex-master --config Release
python tools/automatia_test.py suite smoke `
  --build-dir build-codex-master --config Release `
  --data-dir build/BaronyAutomatia-Windows-x64
```

Definitions are under `automatia-tests/definitions/`; suites are under
`automatia-tests/suites/`. Current runner, startup, definition, suite, result,
Steam descriptor/result, and network descriptor/result versions are all `1`.

## Status semantics

`PASS` is a completed required success. `EXPECTED_FAIL` is a declared negative
fixture whose observed status matches its expectation. `TIMEOUT`, `CRASH`, and
the multiplayer-specific crash/startup/join/session/shutdown statuses remain
distinct. `REQUIREMENT_NOT_AVAILABLE` is an environment gate, not a hidden
pass or a product failure. A required child failure makes the suite fail.

For `process_exit` definitions, exit code zero is `PASS`. A nonzero exit is
`FAIL` only when the definition declares `failure_markers` and captured stdout or
stderr contains one of those exact strings. The Playable-Z characterization
uses its test harness's `FAILED:` diagnostic as that explicit contract. OS
signal exits and recognized Windows exception exit codes are `CRASH`, including
when an earlier assertion marker was emitted. An unmarked ordinary nonzero exit is
`ERROR`, not an assumed assertion failure or confirmed crash. Timeouts retain
`TIMEOUT` precedence. Definitions without `failure_markers` are not guessed to
have reported an assertion failure.

The self-test intentionally exercises malformed definitions, expected failures,
timeouts, crashes, missing artifacts, invalid/future progress, and unavailable
Steam/assets. Its final status is PASS when the runner classifies those fixtures
as designed.

## Artifact validation

Each run creates a collision-safe directory under
`automatia-tests/results/`. Native children may write startup reports,
`runner_result.json`, logs, evidence, timelines, replay/capsule manifests, and
session-specific directories. `command.json` records the resolved argv,
repository cwd, build directory, configuration, shell usage, and timeout. The
runner checks:

- process exit code against result status;
- required child presence and expected status;
- required final progress and shutdown events;
- timeline ordering and final hashes where the definition requires them;
- replay/capsule/evidence paths and version metadata;
- multiplayer participant, slot, and network artifacts;
- suite aggregation rather than trusting a single child summary.

## Lifecycle behavior

stdout/stderr are redirected to per-process files and drained without relying
on a pipe that can deadlock. Timeout cleanup is graceful first and uses the
Windows process-tree termination path when needed. Reserved ports are released
after each session. PASS, FAIL, ERROR, TIMEOUT, and CRASH all use the same
cleanup/finalization path.

## Classification inventory

The definitions use the applicable classes `UNIT`, `CHARACTERIZATION`,
`HEADLESS_AUTOMATED`, `GRAPHICAL_AUTOMATED`, `INTERACTIVE`, `VR_SYNTHETIC`,
`VR_RUNTIME`, `VR_HEADSET_REQUIRED`, `MULTIPLAYER_LOCAL`,
`MULTIPLAYER_EXTERNAL`, `MULTIPLAYER_STEAM`, `SLOW`, and `MANUAL`.

The Windows graphical Playable-Z runtime definition is visible but disabled by
CTest unless `BARONY_ENABLE_GRAPHICAL_RUNTIME_CTEST=ON`; display/audio and
controlled-exit support are required. VR runtime and headset checks are
requirement-gated. External and Steam definitions are explicitly opt-in.

## Multiplayer terminology

`multiplayer_14_clients` means fourteen remote clients in the dedicated
server topology, with slot 14 exercised. It does not mean fifteen active
characters in a listen server. Crash fixtures are expected-negative definitions
and must remain labeled as such.

## Safety

The runner does not log in to Steam, change accounts, handle credentials or
Steam Guard, modify firewall/router state, expose a public control service, or
enable an external listener without the explicit network allow option.
