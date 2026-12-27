# Automatia MCP bridge, Phases 2A-3C

## Game-session timeout arguments, 2026-11-07

`automatia_start_game_session` keeps startup readiness and active-session lifetime as separate bounded timeouts. Use `startup_timeout_seconds` for startup and either `active_session_timeout_seconds` or the legacy `timeout_seconds` alias for active lifetime, not both non-null. MCP clients that serialize an unused optional alias as JSON `null` are supported: null is normalized to omission. Invalid types/ranges and conflicting non-null aliases fail before process creation. This is an argument-compatibility fix only; it does not enable game control or authorize a launch.

## Recording safety update, 2026-11-05 UTC

Armed recording accepts the existing atomic `key_tap` only, not split down/up or wall-clock holds. Native release is bounded to two simulation ticks with two-frame/100ms fallbacks and focus/player safety checks. Actual consumed events identify request, session, key, tick and consumption path; queued acceptance is not consumption. Synchronous runtime release is explicitly distinguished from SDL event consumption. Capture rejection keeps diagnostic evidence with replay_ready=false and never creates a completed capsule.

The isolated test-level profile generates the fixed enclosed `automatia_recording_room_v1.lmp` in a new session working directory instead of loading start.lmp. No authored threats, floor holes, arbitrary path input, multiplayer or existing save modification. Native fixture initialization remains NOT TESTED. Both permissions remain disabled by default, and no launch is authorized by this documentation. See `AUTOMATIA_PHASE3E_RECORDING_FAILURE_20261105.md` for offline results and preserved historical live failures.

## Scope

`tools/automatia_mcp.py` is a local stdio MCP server. The six Phase 2A inspection
tools remain read-only. Phase 2B adds separately gated approved-suite execution.
Phase 3A adds supervised local sessions and keyboard input; Phase 3C adds game-window-scoped SDL mouse events and explicit coordinate mapping. The bridge reuses the existing runner, AutomatiaUI, AutomatiaEvidence screenshots and input telemetry. It does not replace deterministic replay or Bug Capsules, and does not accept arbitrary shell commands or global desktop input. For the Windows operator checklist, session authorization, cleanup and recovery procedure, see [`AUTOMATIA_JCODE_OPERATOR_GUIDE.md`](AUTOMATIA_JCODE_OPERATOR_GUIDE.md).

## Installation and exact Windows launch

Requires Python 3.10 or later on PATH. Validation used Windows x64, Python 3.13.1,
and Jcode v0.99.1. There are **no pip dependencies** and no dependency installation
or Steam/EOS/PlayFab reconfiguration is required.

From PowerShell:

```powershell
Set-Location 'C:\Users\conne\Barony-----Automatia'
python --version
python -B -u tools/automatia_mcp.py --repo-root .
```

The last command starts a server waiting for newline-delimited JSON-RPC on stdin.
It does not print a banner. A real MCP client normally launches and owns this
process. Closing stdin ends it. Stdout is protocol-only, diagnostics use stderr.
`-B` and the bridge's import settings prevent Python bytecode writes.

To inspect another explicitly trusted artifact directory, the operator can pass:

```powershell
python -B -u tools/automatia_mcp.py --repo-root . --artifact-root 'C:\path\to\approved-results'
```

`--artifact-root` is repeatable and **replaces** the default roots. Never configure
an account, home, credential, Steam install or broad drive root as an artifact
root. Only operator startup configuration may choose roots. MCP tool arguments
cannot add roots or change executable/definition directories.

## Jcode configuration and discovery

Files created by this phase:

- `.jcode/mcp.json`: requested project server declaration.
- `.mcp.json`: equivalent declaration at the project discovery location supported
  by this installed Jcode build. Bundled Jcode `docs/MCP_REMOTE.md` documents a
  project `.mcp.json`, not project `.jcode/mcp.json` alone.
- `AGENTS.md`: repository-specific agent safety/verification instructions.
- `.jcode/swarm-prompt.md`: coordination policy, not authorization to spawn agents.

The two server declarations intentionally match. Tests check this. Existing global
MCP configuration was not edited, and the pre-existing `node_repl` server remained
available. Launch from the project root because command arguments are relative:

```json
{
  "mcpServers": {
    "automatia": {
      "command": "python",
      "args": ["-B", "-u", "tools/automatia_mcp.py", "--repo-root", "."],
      "env": {"PYTHONDONTWRITEBYTECODE": "1"}
    }
  }
}
```

Windows verification commands:

```powershell
Set-Location 'C:\Users\conne\Barony-----Automatia'
jcode mcp list
jcode mcp test automatia
jcode
```

`list` verifies configured discovery only. `test` initializes, lists tools and
shuts down, but does not invoke tools. In the actual Jcode session ask it to:

1. Reload MCP configuration if this session predates the configuration files.
2. Discover tools for server `automatia`.
3. Call raw tool `automatia_status` with `{}`.
4. Call `automatia_list_tests` with `{"kind":"suites","limit":5}`.

Jcode may display proxy names such as `mcp__automatia__automatia_status`. The wire
protocol still uses the raw tool name. No Jcode-specific protocol extension is
needed. A configured name or successful handshake alone is not a successful
integration call.

## Tools and arguments

The nineteen tools reject unknown arguments and provide JSON text plus matching
`structuredContent` on successful calls. The six Phase 2A inspection tools remain
read-only. Run, cancel and gameplay-changing tools are marked non-read-only in MCP
hints.

| Tool | Arguments | Result |
| --- | --- | --- |
| `automatia_status` | none | Repository path, HEAD/branch, dirty-state count, selected cached build options, runner version/player limits and artifact-root availability. `NOT_EXECUTED_BY_BRIDGE` is not a test pass. |
| `automatia_list_tests` | `kind`: all/tests/suites, `offset`, `limit` | Existing validated test/suite IDs, classifications and relevant runner metadata. Malformed definitions are marked invalid, not executed. |
| `automatia_list_capsules` | `offset`, `limit` | Capsule manifest IDs and version support within approved roots. |
| `automatia_inspect_capsule` | required `path` | Allowlisted manifest metadata, required/optional component presence, and bounded MCP action-stream validity/tick/build/session summary. Always reports `native_restore_validated: false`. |
| `automatia_find_session_capsule` | required `session_id`, `capsule_name` | Resolves one exact artifact identifier under a session launched by this server. Bypasses bounded global scanning; does not accept paths or search arbitrary directories. |
| `automatia_create_bug_capsule_checkpoint` | required `session_id`, `capsule_name` | In an owned, running, focused, UI_READY single-player level with a fresh live player snapshot, invokes the existing checkpoint implementation and confirms session/name/tick plus active MCP action recording. |
| `automatia_capture_bug_capsule` | required `session_id`, `capsule_name` | Invokes existing capture only for the matching armed owned-session checkpoint. Verifies exact session directory, required manifest/checkpoint/character/replay/diagnostics/action-stream files, action-stream identity/build/ticks and event integrity; returns the exact manifest artifact ID and replay readiness. |
| `automatia_get_evidence` | required `path`, optional `offset`, `max_bytes` | Allowlisted JSON metadata, existing screenshot metadata (no image content), or redacted bounded log/JSONL text. Unknown JSON fields, raw checkpoints and full replay contents are not returned. |
| `automatia_list_artifacts` | `offset`, `limit` | Known result/log/replay/capsule and named evidence screenshot file IDs, names and sizes. |
| `automatia_run_test` | required `suite`, required `confirmation`, optional `timeout_seconds` | Starts an existing approved HEADLESS suite asynchronously. Exact confirmation is `RUN <suite-id>`. Returns a bridge-local `job_id`; poll with `automatia_test_result`. |
| `automatia_test_result` | required `job_id` | Returns runner-authored suite status, raw runner status/summary, exit code and evidence IDs. Unknown IDs return `NOT RUN`. |
| `automatia_cancel_test` | required `job_id`, required `confirmation` | Cancels only a bridge-owned running job. Exact confirmation is `CANCEL <job-id>`. A successful cancellation is `CANCELLED`. |
| `automatia_start_game_session` | required `confirmation`; optional `capsule_path`, `startup_timeout_seconds`, `active_session_timeout_seconds`, legacy `timeout_seconds` | Fixed local game executable only. Both dedicated flags required. Normal launch requires `START GAME SESSION`; capsule replay requires a discovered complete single-player capsule manifest with an action stream and exact `START CAPSULE REPLAY`. Startup defaults to 180 seconds; active lifetime defaults to 600 seconds after `UI_READY`. |
| `automatia_get_game_state` | required `session_id` | Returns existing UI/keyboard/mouse/focus telemetry and additive versioned game-thread `gameplay_state`. Fields unavailable in menus/loading are null with explicit reasons. |
| `automatia_capture_screen` | required `session_id` | Requests a screenshot via AutomatiaEvidence and returns its artifact ID plus a standard MCP PNG image block when the file is at most 4 MiB. Larger captures remain available as local artifacts and return metadata only. |
| `automatia_send_keyboard_input` | `session_id`, allowlisted `key`, `action` tap/down/up/hold, optional `duration_ms` | Session-bound only. Hold is 1-1500 ms. Key-down/tap requires game-window focus. |
| `automatia_send_mouse_input` | `session_id`, `action` move/down/up/click/release_all, optional `button`, `x`,`y`, coordinate mapping fields | SDL events target only the owned Barony window ID. New move/down/click actions require fresh UI_READY and all required SDL/native focus signals. Logical window coordinates are checked against current bounds. `click` schedules release after two game frames. `up` and release-all remain allowed without focus. No OS-level cursor injection. |
| `automatia_release_input` | required `session_id` | Releases only Automatia-owned keys and mouse buttons in that process. |
| `automatia_stop_game_session` | required `session_id` | Stops only the owned process tree, releases inputs and retains evidence. |

### Game-scoped mouse input

`automatia_send_mouse_input` injects SDL mouse motion/button events into the owned Barony process, tagged with that session's UUID and SDL window ID. It does not move the operating-system cursor and cannot target another application. `move`, `down`, and `click` re-query focus and require fresh UI_READY, SDL keyboard focus, SDL input focus, and the native foreground match on Windows. `up` and `release_all` are intentionally permitted after focus loss. The server and runtime track held buttons and attempt release on explicit release, stop, timeout, cancellation/disconnect, and runtime shutdown. `left` and `right` are the only exposed buttons. Mouse wheel is not exposed.

Coordinates in `coordinate_space=window` are integer SDL logical client-area coordinates with origin at the upper-left. The runtime rejects points outside `[0,width) × [0,height)`. The existing game event consumer scales logical coordinates to the current OpenGL drawable dimensions. State reports both logical and drawable sizes. For screenshot coordinates, supply screenshot dimensions and an explicit game-content viewport rectangle `[viewport_x,viewport_y,viewport_width,viewport_height]` in that screenshot. The bridge rejects points outside the viewport and maps pixel centers proportionally to current logical window coordinates. The caller must identify the actual game viewport, excluding letterbox bars, OS borders, or image crops. If that rectangle is uncertain, do not click. The mapping does not infer a viewport or claim visual target correctness.

Evidence records session-correlated consumed input and action-stream events. The independent version-1 MCP action stream records consumed allowlisted key/mouse events, a shared sequence and frame/tick geometry. The runtime has a guarded same-build capsule restore/replay path; this remains distinct from legacy logical `AutomatiaReplay` and does not imply deterministic gameplay equivalence until the live same-build acceptance produces matching observations. Queue acknowledgment is not consumption, and consumption is not proof of a UI callback or gameplay effect.

### Guarded MCP action-stream replay

A capsule can be replay-launched only by passing a `manifest.json` identifier returned by artifact discovery or the exact session-scoped `automatia_find_session_capsule` / `automatia_capture_bug_capsule` result as `capsule_path`, and using the exact confirmation `START CAPSULE REPLAY`. The bridge requires manifest, checkpoint, character, replay, diagnostics, and a nonempty valid MCP action stream; it verifies stream-to-manifest build/tick consistency and, during owned-session capture/discovery, originating session identity. It rejects network/VR capsules. Raw action-stream content is not exposed through evidence reads. The runtime launch is still fixed to the configured project executable and isolated per-session working directory. Runtime restore validates build/state and its normal owned-session, single-player, UI-ready, fresh-focus and cleanup gates. This is a replay request, not proof of successful replay; report consumed inputs, visible postconditions, and outcome comparison separately. Both MCP game-control authorization flags remain disabled by default.

For a 600-second active session, wait for genuine `UI_READY`, obtain fresh positive focus, and enter the single-player map. Immediately call `automatia_create_bug_capsule_checkpoint` before extended observation. Perform a short bounded action sequence with at least one consumed MCP input, then call `automatia_capture_bug_capsule` well before the active deadline, targeting the first few minutes rather than using the entire window. Confirm `captured=true`, `complete_replay_capsule=true`, `replay_ready=true`, and a positive action count before spending any session on replay. Exact capsule lookup is session/name scoped and does not depend on global scan pagination. Failure to verify capture is not a reason to auto-retry a live session.


`startup_timeout_seconds` is independently bounded (1-3600 seconds) and defaults to 180. It applies only until a valid `UI_READY` handshake. `active_session_timeout_seconds` is independently bounded (60-3600 seconds), defaults to 600, and starts when `UI_READY` is accepted. Startup expiry or active-session expiry terminates only the owned process tree; active-session expiry also queues best-effort release of owned keys and mouse buttons. Game-session lifetime is bounded and manual stop is available before and after readiness.

For backward compatibility, clients may continue sending `timeout_seconds`; it remains an alias for `active_session_timeout_seconds`, and startup retains its 180-second default unless `startup_timeout_seconds` is supplied. Do not send both `timeout_seconds` and `active_session_timeout_seconds`; that ambiguous request is rejected. If neither active timeout field is supplied, the new 600-second active default is used.

### Window focus and keyboard safety

`automatia_get_game_state` requests a fresh focus sample from the game thread on each call. In addition, AutomatiaUI samples focus once per UI frame and records matching Barony `SDL_WINDOWEVENT_FOCUS_LOST` / `SDL_WINDOWEVENT_FOCUS_GAINED` events as they are dispatched. A 32-entry bounded `focus_history` in telemetry therefore preserves transient focus changes between MCP queries; accepted changes are also written to the active `automation.jsonl` evidence as `window_focus_transition` events. Repeated identical per-frame samples are deduplicated. `game_window_id` is SDL's numeric window ID, **not** a Windows `HWND`. The telemetry separately reports whether SDL's keyboard-focus pointer matches the Barony window, whether SDL marks it with `SDL_WINDOW_INPUT_FOCUS`, whether the Windows foreground comparison was available, and whether that foreground window matched Barony. It returns only a match boolean, never an HWND or unrelated-window details. `game_window_focused` remains false unless the SDL checks pass and, on Windows, the native foreground HWND comparison is available and matches. `ui_ready` is independent and never implies focus.

Classify only observed telemetry: `FOCUS_CONFIRMED` means a fresh sample has `game_window_focused`, both SDL signals, and the required native match true. `FOCUS_LOST` means a focus-history event or fresh sample while `ui_ready` remains true reports a false focus component. `FOCUS_RESTORED` requires an observed lost transition followed by a later fresh confirmed transition. If an Alt+Tab/taskbar action is requested but history and samples remain unchanged, report `FOCUS_TRANSITION_NOT_OBSERVED`; a request or elapsed time is not evidence of a transition. Python preflight also rejects missing or stale focus age, missing SDL window identity/history, or disagreement in the latest history entry. New presses remain fail-closed; key-up/release-all remain available while unfocused.

For attended acceptance, open Notepad before launching one authorized local session. Wait for genuine UI readiness and a positive focus sample, then leave Barony in front. During the announced bounded observation period, switch physically to Notepad and keep it foreground for about 20 seconds while the bridge polls `automatia_get_game_state` every 1-2 seconds, then return physically to Barony. No chat response is needed during either switch. Review `focus_history` and the retained `automation.jsonl` events for actual loss and restoration. Only after verified fresh focus may a test press be sent. If no transition is recorded, stop safely and report `FOCUS_TRANSITION_NOT_OBSERVED`, without inferring the manual switch occurred.

Pagination defaults to 20 items, maximum 50. Offset is a nonnegative integer.
The maximum returned text slice is 8,192 UTF-8 bytes. Booleans are not accepted
as integers. JSON metadata does not accept a nonzero byte offset. `max_bytes`
controls text slices, not the structured metadata budget.

Example tool workflow:

```json
{"name":"automatia_list_artifacts","arguments":{"limit":5}}
{"name":"automatia_list_capsules","arguments":{"limit":5}}
{"name":"automatia_inspect_capsule","arguments":{"path":"root0/<discovered-capsule>/manifest.json"}}
{"name":"automatia_get_evidence","arguments":{"path":"root0/<discovered-run>/runner_result.json"}}
{"name":"automatia_get_evidence","arguments":{"path":"root0/<discovered-run>/stdout.log","max_bytes":4096}}
```

Replace placeholders with IDs actually returned by discovery. IDs use forward
slashes even on Windows. Default `root0` is `automatia-tests/results`, not the
repository root. Multiple configured roots become `root0`, `root1`, etc.

### Protocol contract

Minimal standard-library implementation, not a general-purpose MCP SDK. It
supports initialize/version negotiation, initialized notifications, ping,
tools/list, tools/call, unknown-notification tolerance, EOF shutdown, standard
JSON-RPC errors and tool execution errors. Supported protocol revisions are
2024-11-05, 2025-03-26 and 2025-06-18. Unknown versions negotiate to 2025-06-18.
Clients that cannot use that negotiated revision should disconnect. Messages
are individual UTF-8 JSON-RPC objects delimited by newlines, not HTTP or
Content-Length framing. This limited server advertises tools only, no resources,
prompts, subscriptions, sampling or server-initiated requests. JSON-RPC batch
arrays are rejected. Requests must use string/integer IDs, not booleans/null.

Tool errors use `isError: true` with a bounded `READ_ONLY_REQUEST_REJECTED`
structured error. Parser/OS exceptions do not expose arbitrary paths or content.
Invalid JSON produces -32700, invalid requests -32600, unknown methods -32601,
invalid protocol parameters -32602 and unexpected internal errors -32603.
Calls before initialize/initialized receive a not-ready error.

Specification references:
- https://modelcontextprotocol.io/specification/2025-06-18/basic/transports
- https://modelcontextprotocol.io/specification/2025-06-18/basic/lifecycle
- https://modelcontextprotocol.io/specification/2025-06-18/server/tools

## Security and reliability boundaries

- No arbitrary command, client-selected root, generic file read, system-wide input
  or arbitrary shell tool is exposed. Test and game execution are independently
  disabled unless both gates for their respective capability are present. Exact
  confirmation is required for each suite/game launch.
- At server startup, only suites whose existing runner-validated definitions are
  all `HEADLESS` and type `automation`, `capsule` or `replay` are allowlisted. The
  suite and each definition are SHA-256 pinned for that process and rechecked before
  execution. Unknown, multiplayer, Steam, LAN and VR suites are blocked. Definitions
  changed after startup require a server restart and revalidation.
- The safe default `.mcp.json` and `.jcode/mcp.json` contain no execution flags.
  For an explicitly authorized PowerShell session, add these arguments to the MCP
  server declaration, or run the stdio server directly from the repository root:

  ```powershell
  python -B -u tools/automatia_mcp.py --repo-root . --enable-test-execution --developer-authorized-test-execution --build-dir build-codex-master --config Release
  ```

  Restore the flags-free configuration after the session. The build directory must
  be project-relative and contain no traversal. `--data-dir` is trusted operator
  startup configuration only; tool arguments cannot change build, executable,
  definitions, data or result roots.
- Only one test session may execute at once. A process-local gate plus an OS-level
  exclusive lock in `automatia-tests/results` coordinates separate bridge instances.
  The lock is released by the OS if its process exits.
- Execution runs the fixed Python interpreter plus existing
  `tools/automatia_test.py suite <catalog-id>` command with no shell. Timeout is
  1-3600 seconds (default 120), also passed to the runner. Windows starts the
  runner suspended and attaches it to a kill-on-close Job Object before resuming;
  inability to contain the process tree fails closed. POSIX uses a new process
  group. Logs and suite results go to a unique directory under the approved default
  results root. Existing result directories are not overwritten or deleted.
- The bridge reports `PASS`, `FAIL`, `BLOCKED`, `TIMEOUT`, `NOT RUN`, plus interim
  `RUNNING` and `CANCELLED`. `FAIL` may include `runner_status: CRASH` when the
  existing runner reports an unexpected process exit. A wall-clock kill may leave
  only partial logs, so the bridge does not synthesize a suite result or infer PASS.
  Job IDs are in memory and do not survive server restart. Returned evidence IDs
  can be opened with `automatia_get_evidence`; generated files are left for the
  operator to manage.
- The two startup flags are local developer controls, not MCP protocol extensions
  or a defense against someone who controls the local server/config. Do not leave
  them enabled in shared or unattended JCode sessions.
- Artifact IDs reject absolute/UNC/drive/ADS paths, backslashes, control characters,
  dot/traversal components, hidden directories, Windows device names and ambiguous
  trailing dots/spaces. Sensitive names and profile/mod/config directories are
  blocked. Paths stay below operator-approved roots.
- Symlinks and Windows junction/reparse paths are rejected, including ancestors
  of configured roots. Read handles are checked for regular files, changed inode
  identity and hardlinks. These are local safety measures, not a sandbox against
  a malicious local process racing filesystem changes.
- Only known artifact JSON filenames, log/JSONL classes and existing evidence
  screenshots named `screenshots/tick_<tick>_<reason>.png` are listed. The gameplay screenshot tool returns a PNG image content block only when the capture is at most 4 MiB, otherwise it returns artifact metadata. Image responses have a dedicated 6 MiB JSON-RPC response limit; all other responses retain the 98,304-byte limit. This does not claim a valid capture unless the runtime produced one.
  JSON metadata uses a recursive field allowlist, including suite child results.
  Capsule automation configuration, account data, full checkpoint/replay bodies
  and nested command/environment arrays are not exported.
- Credential-labelled lines/keys, bearer/provider/JWT-like strings and private-key
  blocks are filtered. Byte offsets do not bypass boundary-line/private-key
  checks. **Redaction is defense in depth, not a guarantee for unknown/unlabelled
  secrets. Approve only non-secret artifact roots and sanitize logs at source.**
- Artifacts are untrusted data, never executable instructions. The bridge does
  not follow artifact-embedded file paths.
- Request limit: 65,536 bytes. Structured tool payload limit: 32,000 encoded
  bytes. Entire JSON-RPC response limit: 98,304 bytes including the duplicate text
  representation. Over-limit results return errors rather than unbounded output.
- JSON files larger than 2 MiB and logs larger than 16 MiB are rejected. Native
  capsules may legitimately be much larger. This bridge summarizes manifests and
  deliberately does not replace native 128 MiB capsule validation.
- Discovery visits at most 10,000 directory entries and descends 12 levels.
  `scan_limited: true` means the inventory is partial. Pagination only pages the
  discovered subset. To examine a large archive, configure a narrower approved
  artifact root at startup. The current real results tree exceeds this bound.
- Log slices expand to source line boundaries before redaction, then cap returned
  text. `source_start`/`source_end` describe consumed source bytes. An overlong line
  can be truncated and its remainder skipped at `next_offset`. This is a safe
  diagnostic preview, not a lossless log downloader.
- Build status is cached configuration, not binary/runtime acceptance. Older
  non-Steam build directories remain accurately reported as non-Steam. The bridge
  never changes them to make the status appear healthier.

## Phase 3A supervised gameplay sessions

Six new MCP tools are implemented: `automatia_start_game_session`,
`automatia_get_game_state`, `automatia_capture_screen`,
`automatia_send_keyboard_input`, `automatia_release_input`, and
`automatia_stop_game_session`. They reuse the existing AutomatiaUI stdin protocol,
AutomatiaEvidence screenshot system, evidence event log, and the bridge's existing
ProcessTree/OS lock. Session IDs are per server instance. The fixed launch is the
project-local `barony.exe`/`barony` under the configured build/config, with no
caller-supplied executable, extra arguments, shell, or network settings.

Every game session requires these independent flags, both absent from the checked-in
JCode MCP configuration, plus the exact start confirmation `START GAME SESSION`.
For an interactive launch, also configure `--data-dir` to the operator-approved,
licensed Barony asset directory. The bridge passes this trusted root through the
runtime's existing `-datadir=` option and refuses to launch if `lang/en.txt` is
missing. The session working directory remains separate for saves and evidence.

```powershell
python -B -u tools/automatia_mcp.py --repo-root . --build-dir build-codex-master-steam-p3b --config Release --data-dir 'C:/path/to/approved/Barony-data' --enable-game-control --developer-authorized-game-control
```

The session's current directory and write data are isolated below
`automatia-tests/results/mcp-game/<session-id>/`. On Windows Barony currently sets
its PhysFS output directory to `./`, so this keeps saves/settings in that session
folder rather than the user's normal profile. Game and test sessions share the
existing exclusive Automatia test lock. Timeout, stop, game exit and MCP disconnect
terminate only the owned process tree, release the lock and clear owned-key state;
evidence is retained.

Keyboard actions use a fixed key allowlist. `down`, `up`, `tap` and bounded `hold`
(1-1500 ms) map to existing `key_down`, `key_up` and `key_tap` runtime commands.
New key-down/tap commands are rejected unless SDL reports the Barony window as the
keyboard focus target. Key-up/release-all are allowed after focus loss for cleanup.
Input remains process-local SDL event injection targeted at the Barony window, not
OS-global keyboard control. The existing authorization coupling is preserved:
`--automatia-debug-keyboard` enables both `AutomatiaUI::enable(true)` and
`enableKeyboard(true)`, and the existing `keyboardCommandsEnabled` predicate
requires both. The new MCP game-control gate is separate and does not weaken the
runtime gate.

#### Keyboard delivery evidence

An MCP keyboard response with `accepted: true` and `phase: "tap_queued"` means
AutomatiaUI accepted the command and `SDL_PushEvent` accepted the synthetic SDL
event. It does **not** by itself prove that the game event loop consumed the event
or that a UI/game action occurred. After `SDL_PollEvent` dispatches an injected
keydown/up, `game.cpp` calls `AutomatiaUI::observeKeyboardEvent`; while the owned
AutomatiaEvidence run is active, this records a `keyboard_input` JSONL event with
`tick`, `key`, `phase`, `source`, and `effective_down`. That record proves the
input handler observed the event and updated Automatia's shared key state. It still
does not prove the selected UI callback or gameplay action fired. Report a game
action only when a distinct UI-state change, action telemetry, or visual postcondition
supports it. The current bridge does not expose a correlated event-consumed ack to
the MCP response, nor a generic game-action-observed field.

For the main-menu story intro, the licensed `data/story/intro.json` has
`press_a_to_advance: false`, so text advances automatically. The selected story text
frame maps `MenuCancel` to its `back` widget, and the default keyboard binding maps
`MenuCancel` to Escape. The back callback increments a story-skip counter and only
ends the intro after three activations. Therefore one consumed Escape tap is not
expected to exit the intro; a screenshot remaining on the story page does not, by
itself, demonstrate failed injection. The current telemetry does not expose the
skip counter, so do not report that callback as observed from key consumption alone.

No mouse MCP operation is exposed because the audit found no existing Automatia
mouse injection or owned-window pointer API. `automatia_get_game_state` returns
only existing UI and keyboard telemetry, plus window focus/id. Player position,
authored layer, map identity, health and pause state are returned as unavailable
because the current AutomatiaUI protocol does not provide them. The screenshot tool requests an existing AutomatiaEvidence capture and returns a standard MCP PNG image block when it is at most 4 MiB. Its image response is capped at 6 MiB; larger screenshots remain on disk and return artifact metadata only. The artifact is selected from the owned session's evidence directory, not from a caller-supplied path. Keyboard events continue through existing evidence recording;
full AI-input deterministic replay equivalence is not yet accepted.

### Manual acceptance before interactive input

The automated Phase 3A checks are mocked. Before real gameplay acceptance, an
operator should launch the attended session only after checking build options and
confirming the unique session output path. Verify state/focus, tap one safe menu
key while Barony is focused, focus another window and confirm a new key-down is
rejected, confirm key release still succeeds, capture and inspect the PNG block if it is at most 4 MiB. If larger, verify the artifact remains intact and note it is unavailable to MCP vision. Then test stop, timeout and MCP disconnect. Verify
no child process remains and no save/profile outside the session working directory
changed. Finally compare replay/state-hash evidence for a repeatable input sequence.
Do not claim live input or game-session acceptance until observed. Mouse testing is
not possible until a safe runtime mouse interface exists.

The runtime emits versioned `AUTOMATIA_UI` readiness records on stdout: `INITIALIZING`
when the debug interface is enabled and `UI_READY` on the first game-loop frame
where AutomatiaUI polls stdin. Records are written and flushed through the same C
stdout stream used by the game's logger. MCP start returns a session ID promptly with
`INITIALIZING`/`PROCESS_STARTED`; it does not wait synchronously for game assets or UI
readiness. `automatia_status` and `automatia_get_game_state` remain responsive while
startup proceeds. The latter reports that no command was sent and telemetry is
unavailable until `UI_READY`. A background watchdog enforces the 180-second startup
deadline, reports `TIMEOUT`, and terminates only the owned process tree. Once ready,
the configured session lifetime starts, independently of the 10-second per-command
acknowledgment deadline. Command envelopes use `@<request-id>` and replies echo that
ID. Startup output remains retained in the session stdout log; malformed protocol
lines are ignored and recorded in bounded diagnostics. Stop and server disconnect
can terminate an owned session during initialization without waiting for readiness.
After the game reports `STOPPED`, the watchdog allows a two-second exit grace period,
then terminates the still-owned process tree if it remains alive. Explicit stop and
state queries continue to work for owned terminal sessions during cleanup. Late
readiness records cannot move a stopped/failed/timed-out session back to `RUNNING`.
A keyboard request first fetches fresh focus telemetry and sends no key command unless
the Barony SDL window is confirmed focused. The runtime repeats the focus check before
key-down/tap as a second boundary.

### Next supervised acceptance after async-startup correction

A fresh explicit operator authorization is required before relaunching Barony. Use the
isolated `build-codex-master-steam-p3b/Release/barony.exe` via the MCP start tool
with `--data-dir` set to the previously approved licensed assets and the explicit
one-session authorization flags above. The start tool should return promptly with a
session ID. Poll status until `startup_stage=UI_READY`, then query state and require
`game_window_focused=true` before one reversible main-menu
navigation tap. Query again, send key-up/release-all, switch focus to another window,
and verify an attempted tap returns BLOCKED without a key command. Refocus Barony,
verify fresh focus telemetry, capture a screenshot and inspect the MCP image block.
Finally stop via `automatia_stop_game_session` and verify status STOPPED, no owned
process remains, held_keys is empty, and session logs/evidence are retained. Do not
run multiplayer, LAN, or VR acceptance. This correction phase itself does not start
the game and does not count as live acceptance.

## Validation

Run the bridge tests only:

```powershell
python -B tests/automatia_mcp_tests.py
python -B tests/automatia_mcp_execution_tests.py
python -B tests/automatia_game_control_tests.py
```

The Phase 2A tests launch the actual bridge script over stdio, use the real
runner's validators, and keep synthetic edge-case artifacts in disposable
system-temp folders, including a path containing spaces. Phase 2B lifecycle tests
mock all process launching, runner output, timeout and cancellation. Phase 3A tests
mock the owned game process, stdin protocol, key lifecycle, screenshot artifacts
and cleanup. The AutomatiaUI C++ unit test covers the focused-window authorization
predicate. No real game process is launched by these suites. One test calls
status/catalog against the actual dirty master repository.

Observed Phase 2A acceptance on 2026-11-01 UTC:

- Phase 2A suite: **27 tests run, 26 passed, 1 skipped**, no failures.
- The skipped filesystem-symlink test lacked Windows privilege (WinError 1314).
  The real Windows junction-escape test and hardlink test both passed.
- Initialization/discovery, all six tools, bad arguments, missing files/components,
  path traversal/UNC/ADS/device paths, malformed/future/oversized JSON, UTF-8 output
  caps, structured result caps, oversized-input recovery, pagination/depth bounds,
  secret filtering, nested suite command/environment filtering, screenshot
  metadata-only discovery and intentional dirty-tree status passed.
- `jcode mcp list` discovered `automatia` alongside the existing `node_repl`.
- `jcode mcp test automatia` initialized, listed six tools and disconnected cleanly.
- The actual Jcode session called all six Phase 2A tools. Phase 2B discovery
  exposed all nine tools after a temporary config reload.
- The selected `build-codex-master-steam/CMakeCache.txt` remains Steamworks ON,
  super multiplayer ON, EOS OFF and PlayFab OFF. The runner still reports
  15 slots and 14 remote clients. This is configuration evidence, not a fresh
  Steam or fifteen-active-player gameplay acceptance run.

Phase 2B validation on 2026-11-01:

- **8 mocked lifecycle tests passed** (part of the final combined run: **35 total,
  34 passed, 1 skipped**, in 16.309 seconds), covering execution gates and exact
  confirmation, unknown suite, mock PASS, mock FAIL, timeout termination, cancellation,
  shutdown cleanup, one-session conflict rejection, result evidence, status mapping,
  invalid timeout values and exclusive lock behavior.
- The active Jcode session executed `playable-z` through `automatia_run_test` and
  retrieved the result through `automatia_test_result`. The existing runner
  completed and truthfully reported **FAIL** (`runner_status: CRASH`, suite exit
  code 3, test executable exit code 1 after 9.242 seconds). The versioned
  runner-authored `suite_result.json` was then retrieved with
  `automatia_get_evidence`. This is successful MCP execution/result/evidence
  handling, but the characterization itself did not pass.
- After that one test attempt, both MCP configuration files were restored to the
  default with execution disabled. An actual JCode status call confirmed both
  execution gates false, and a subsequent run request returned `BLOCKED` without
  launching a process. No Steam, LAN, multiplayer, or VR tests were run.

- No existing tracked game/CMake/runtime source was changed by Phase 2B. Worktree
  status includes the new bridge tests/docs and generated MCP log/suite result
  artifacts. Nothing was reset, cleaned, stashed, checked out, committed, pushed
  or deleted. Phase 2B generated outputs are retained for inspection.

No CMake or runtime files were modified. No CTest, graphical game runtime,
multiplayer, Steam, LAN or VR acceptance suite was run. One native headless
characterization suite was run and failed as reported above. Bridge tests remain
standalone so this phase does not rewrite the already dirty root CMakeLists.txt.
Consider optional CTest registration separately.

## Changes and Phase 2C recommendation

Phase 2B modified the bridge, this document and the existing Phase 2A MCP tests,
and added `tests/automatia_mcp_execution_tests.py`. It did not modify the existing
test runner or game runtime. Recommended next steps are to diagnose the actual
`playable-z` process exit before trusting that characterization, expand failure
fixtures under mocks, and add opt-in CTest registration only after reviewing the
dirty root CMakeLists.txt. Continue to keep live Steam, external networking,
headset and fifteen-active-player acceptance separate from synthetic tests.

Keyboard/mouse gameplay automation remains a separately authorized follow-up.
Before adding it, split the existing keyboard-debug/UI-control coupling, define
input cleanup and session ownership, and connect only to bridge-created test
sessions. Keep the replay-duration documentation discrepancy tracked separately.

The two unrelated audit discrepancies are tracked separately in
`docs/AUTOMATIA_MCP_FOLLOW_UPS.md`, not repaired here.
