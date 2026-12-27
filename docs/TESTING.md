# Testing guide

Historical baseline verified against `HEAD` `17d226ce` on 2026-10-13. The current dirty-worktree verification below is scoped to Automatia MCP/gameplay controls and is not a replacement for the full baseline.

Automatia is layered so each result states what it proves:

```text
CTest
  -> characterization and format tests
  -> logical replay
  -> Bug Capsules and evidence/hashes
  -> runner process/result validation
  -> local multiplayer replay and fault orchestration
  -> Steam/external/VR acceptance gates
```

## Required baseline

```powershell
cmake --build build-codex-master --config Release --parallel 6
ctest --test-dir build-codex-master -C Release --output-on-failure
python tools/automatia_test.py self-test --repo-root .
python tools/automatia_test.py list --repo-root . `
  --build-dir build-codex-master --config Release
```

At that historical baseline, CTest had 33 registered, 32 runnable, 32 passed, and
`playable_z_runtime_characterization` disabled. The disabled test launches the
full graphical runtime and requires a display, audio device, and explicit exit
control; it is not silently treated as a pass.

## Current Automatia MCP and gameplay-control checks

Verification on 2026-11-02 in the intentionally dirty worktree. These focused
checks do not establish live gameplay, actual SDL queue behavior, telemetry value
correspondence, or deterministic same-build gameplay replay.

Release build and native tests:

```powershell
cmake --build build-codex-master-steam-p3b --config Release `
  --target barony automatia_ui_tests --parallel 4
ctest --test-dir build-codex-master-steam-p3b -C Release `
  -R "automatia_(ui|replay|bug_capsule)" --output-on-failure
cmake --build build-codex-master-steam-p3b --config Release `
  --target automatia_replay_tests --parallel 4
ctest --test-dir build-codex-master-steam-p3b -C Release `
  -R "^automatia_replay$" --output-on-failure
```

Observed results: the Release `barony` and UI test targets built; focused CTest
passed `automatia_ui`, `automatia_replay`, and `automatia_bug_capsule` (3/3), and
the enhanced replay CTest passed (1/1). Native coverage includes an offline
record → serialize → deserialize → cursor-equivalence case, plus a mocked
rejected-push policy and cleanup-retry behavior. The replay test also checks the
shared event-to-dispatch-plan mapping for key down/up, mouse motion and button
edges. These are cursor/policy/plan tests, not actual SDL keycode/queue dispatch
or a gameplay acceptance run.

Python bridge and runner validation:

```powershell
python -B tests/automatia_game_control_tests.py
python -B tests/automatia_mcp_tests.py
python -B tests/automatia_mcp_execution_tests.py
python -B tools/automatia_test.py self-test --repo-root .
```

Observed results: 48 gameplay-control contract tests passed; MCP bridge tests
passed 28 with one Windows symlink test skipped for missing privilege
(`WinError 1314`); MCP execution lifecycle tests passed 11; runner self-test
passed and retained its distinct outcome classifications, including
`EXPECTED_FAIL`, `TIMEOUT`, `CRASH`, and `REQUIREMENT_NOT_AVAILABLE`. The runner
self-test uses temporary fixtures and is not Barony gameplay acceptance.

No game was launched, no test suite was run through MCP, and no graphical,
Steam, external LAN, multiplayer, or VR test was executed. See
[`AUTOMATIA_JCODE_OPERATOR_GUIDE.md`](AUTOMATIA_JCODE_OPERATOR_GUIDE.md) for the
separate owner-approval gate and supervised operator workflow.

## Runner suites

Run a suite with:

```powershell
python tools/automatia_test.py suite <name> `
  --build-dir build-codex-master `
  --config Release `
  --data-dir build/BaronyAutomatia-Windows-x64
```

Current definitions and suite membership are listed by `list`. The major
suite inventory is:

| Suite | Scope | Classification |
| --- | --- | --- |
| `smoke` | foundation and logical replay | headless automated |
| `regression` | stable native/runtime regression definitions | automated/slow where applicable |
| `replay` | logical record/repeat/playback | deterministic automated |
| `capsules` | application-level checkpoint/capsule validation | deterministic automated |
| `evidence` | result files, hashes, and first-divergence behavior | deterministic automated |
| `playable-z` | Playable-Z characterization | characterization/slow |
| `vr-synthetic` | synthetic pose record/replay | VR_SYNTHETIC |
| `multiplayer-smoke` | local server/client connection | MULTIPLAYER_LOCAL |
| `multiplayer-scale` | 2/4/8/14 remote-client scale definitions | MULTIPLAYER_LOCAL/slow |
| `multiplayer-soak` | long deterministic local sessions and fault soak | MULTIPLAYER_LOCAL/slow |
| `multiplayer-recovery` | late join/catch-up/capsule | MULTIPLAYER_LOCAL |
| `multiplayer-faults` | latency, jitter, and loss | MULTIPLAYER_LOCAL |
| `multiplayer-crash` | controlled crash fixtures | expected-negative automated |
| `steam-smoke` | capability and lifecycle gating | MULTIPLAYER_STEAM/requirement-gated |

The final cycle passed smoke, replay, capsules, evidence, Playable-Z,
VR-synthetic, regression, multiplayer smoke/recovery/crash/fault/soak, and
the accepted local 2/4/8/14-client scale evidence. A later interrupted scale
attempt produced only a partial artifact and is not counted as a complete
suite pass.

## Result truthfulness

Every runner child writes a result and artifacts under
`automatia-tests/results/`. A suite can pass only when required children pass
or are explicitly expected failures. The runner rejects missing required
artifacts, incomplete timelines, missing final hashes, contradictory exit/result
states, and malformed versioned inputs. `EXPECTED_FAIL`, `TIMEOUT`, `CRASH`,
and `REQUIREMENT_NOT_AVAILABLE` are explicit statuses.

The controlled server/client crash suite is a successful suite because its
negative fixtures observed the expected crash classifications. That is not a
claim that the game crashes during a normal run.

## Evidence locations

Native suite artifacts are written under `automatia-tests/results/`. Each run
may contain `runner_result.json`, process logs, network timelines, replay or
capsule files, manifests, evidence `result.json`, and child directories. Do
not commit secrets, account identifiers, or proprietary data into artifacts.

## Live/manual matrix

| Check | Current status |
| --- | --- |
| Graphical Playable-Z runtime | Disabled by default; pending interactive environment |
| GUI-assisted pointer/spatial workflows | Manual pending |
| Physical OpenXR headset | Pending |
| Steam two-party gameplay | `BLOCKED — LIVE SECOND STEAM PARTICIPANT REQUIRED` |
| Two-machine LAN | `BLOCKED — SECOND NETWORK MACHINE REQUIRED` |
| WAN/NAT/IPv6/discovery | Pending real network environment |
| 15-active-player listen-server | Pending |

Synthetic or local deterministic evidence must remain labeled separately from
these live checks.

## Safety

Ordinary launches do not start Automatia capture, replay, evidence, UI control,
VR recording, capsule loading, or network listeners. External transports need
an explicit allow flag. Steam tests do not log in, switch accounts, persist
auth tickets, or automate Steam Guard.
