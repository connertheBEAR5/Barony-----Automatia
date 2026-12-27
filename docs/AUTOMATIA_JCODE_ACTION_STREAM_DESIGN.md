# Phase 3E MCP Action Stream Design Notes

Status: schema, bounded recorder, consumed-event hooks, optional Bug Capsule persistence, and cursor are implemented and focused-tested. Guarded runtime dispatcher and restore wiring compile; native UI tests cover eligibility, terminal partial failure reporting and retryable cleanup policy, but SDL dispatch behavior and live acceptance remain incomplete. Written 2026-11-02 from current source inspection. Existing logical replay v1 remains unchanged.

## Purpose and separation

The stream would preserve MCP-originated input as replayable application actions, distinct from:

1. MCP command acceptance/queue acknowledgment.
2. SDL/game event consumption.
3. Observable UI/game effect.
4. Deterministic replay reproduction.

Only a real consumed event should become a replay action. Rejected, cancelled, or never-consumed inputs remain audit evidence and must not replay as phantom presses. Preserve existing `automation.jsonl` as evidence, not as the replay payload.

## Proposed independent format boundary

- Keep `AutomatiaReplay` logical format v1 byte-for-byte and behavior-compatible.
- Define a separately versioned action stream, tentatively `barony-automatia-mcp-action-stream`, instead of adding raw SDL events to v1's semantic action list.
- Store it as an optional capsule component such as `mcp_actions.json`; its own version, session provenance, checkpoint/failure tick range and schema must be validated independently. Old capsules without this component remain valid. Unknown future action-stream versions reject explicitly, not silently.
- Include build identity and the geometry needed to interpret events. A replay consumer must either map coordinates under explicit compatible geometry or reject the replay as incompatible. Never infer crop, letterbox, DPI, or viewport.

## Minimum event record proposal

Each record is an ordered game-thread event with:

- `sequence`: strictly increasing per capture stream, assigned when the owned injected event is actually consumed, not from wall-clock time or enqueue order.
- `tick` and `frame`: simulation tick and AutomatiaUI frame at consumption.
- `session_id`: current Automatia-owned session UUID; no Steam/account identity.
- `source`: fixed enum `mcp` for this stream.
- `type`: fixed enum `key_down`, `key_up`, `mouse_move`, `mouse_button_down`, or `mouse_button_up`. Aggregate `release_all` is not a replay event; its resulting up edges must be recorded independently if consumed.
- Keyboard: allowlisted SDL key name/code and normalized down/up edge. No physical keyboard events.
- Mouse: logical client `x`,`y`, button enum where applicable, and logical window width/height at capture. Process/window IDs are not persisted because they are process-local and cannot serve as replay targets. Do not persist native HWND or unrelated desktop information.
- `consumed`: must be true for events in the replay list. Rejections/queue failures belong only in audit evidence.
- Optional diagnostic linkage: original MCP request ID only if it can be carried unambiguously from command through SDL consumption. Do not reconstruct correlation by matching timestamps/coordinates.

Monotonic sequence is the cross-device order authority. Tick/frame are timing constraints and diagnostics, not sort keys that can reorder same-frame events. Preserve stable same-tick sequence during serialization, load, and playback.

## Capture and lifecycle requirements

- Capture only the event that passed the existing session ownership/window marker checks and was actually accepted by game input processing.
- Add one common event-order counter for keyboard and mouse consumption. Keyboard records currently omit session ID/frame; mouse records currently have session/tick/frame/geometry but no common sequence. The bridge should not treat either existing JSONL shape as complete replay data.
- Record down/up independently. Holds are derived from tick/frame edges, with bounded release behavior and an explicit end-of-stream cleanup. Never synthesize a press from an unmatched release or convert a focus-rejected down to a replay action.
- Record focus transitions and rejection evidence separately from action events. The replay consumer must not spoof a user-visible focus transition or send operating-system/global input.
- Bound events per capsule, document truncation as an explicit failure/status, and reject malformed, non-monotonic, out-of-range, or oversized data.

## Consumer constraints

- Replay only inside the owned Barony process and only under explicitly supported single-player test conditions; keep multiplayer M7 and VR M6 streams isolated.
- Replay consumer must preserve action order, target tick/frame semantics, key/button edge lifecycle and cleanup. Stop on missing checkpoint, incompatible geometry/build contract, out-of-range tick, invalid input, or unexpected process lifecycle.
- Do not claim cross-build replay until separately tested. Same-build replay is the first supported acceptance target.
- Deterministic proof requires capture -> serialize -> load -> replay, then compare expected state/hash/divergence evidence. A JSONL event appearing in logs is not replay proof.

## Tests required before claiming implementation

1. Schema tests: valid mixed keyboard/mouse ordering, session identity, logical geometry, boundary values and independent version negotiation. A native recorder → serialize → deserialize → cursor test now checks key/mouse sequence and payload preservation, frame scheduling, geometry and end-of-stream; it does not test SDL dispatch.
2. Negative tests: duplicated/decreasing sequence, invalid key/button, invalid tick/frame, missing session, coordinate outside recorded dimensions, malformed floats/JSON, oversized event count, future version.
3. Capsule tests: legacy capsule without action stream still loads; optional action component round-trips; manifest/checkpoint timing agreement; corruption or future component fails clearly without partial restore.
4. Replay tests: same-tick interleaving preserves sequence; down/up and bounded release; focus-rejected inputs never replay; incompatible geometry rejects rather than guesses; actual state/hash divergence produces first-difference evidence.
5. Native/runtime tests: cursor covers scheduling/order/focus/geometry. Native replay tests cover validated event-to-plan mapping for key down/up, mouse move and mouse button down/up. Native UI tests cover all playback eligibility booleans, the shared dispatch-policy helper with a mocked rejected push, terminal partial reporting, and retryable held-input release retention. SDL keycode mapping, actual SDL queue-failure injection, dispatch ordering against real SDL polling, and live replay acceptance remain untested.
6. Live acceptance remains separately gated by explicit owner approval. A live UI effect and deterministic replay are distinct checks.

## Unresolved implementation decisions

- How to correlate an MCP command with its eventual SDL event without unreliable timestamp/key-coordinate matching. Current command request IDs are not copied to consumed input evidence.
- Whether MCP-originated keyboard input should replay as raw SDL key edges or map to existing semantic actions. Mapping can lose physical key identity and bindings; raw edges need well-defined game update timing.
- Exact frame boundary: AutomatiaUI handles one command before GUI processing, while SDL event consumption occurs later in the game loop. Confirm tick/frame sampled at the consumption hook and avoid off-by-one behavior.
- Safe action-stream retention window and capsule size budget.
- How replay is activated from capsule restore while preserving existing replay v1 behavior and avoiding unintended save/profile changes. Current restore path invokes optional MCP action playback after restoring the capsule; verify all single-player/session guards and ensure the playback lifecycle cannot escape that restore path.

The current schema prototype, recorder and cursor are implemented. Game-thread hooks append MCP-marked keyboard edges after SDL consumption and owned MCP mouse events after game-input consumption, sharing one sequence. Optional `mcp_actions.json` capsule save/load is implemented; legacy absence remains valid. Runtime playback dispatch and optional restore wiring are integrated and compile. Native tests cover start eligibility, event-to-plan classification, and retryable cleanup policies. If event translation or SDL push fails after cursor consumption, runtime cancels and emits terminal `status: partial` with the failed sequence and cleanup-pending state; this reports incompleteness and does not retry the failed action. Actual SDL keycode mapping/queue dispatch remains untested; no live acceptance or deterministic replay proof exists. Runtime same-build state/hash comparison remains outstanding.
