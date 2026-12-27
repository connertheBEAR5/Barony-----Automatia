# Separate Automatia follow-up issues

This file records investigation findings that remain separate from the mouse-control
implementation. Each item describes a compatibility or replay question that needs
explicit future work.

## FOLLOWUP-UI-001: keyboard debug implicitly enables semantic UI

- Source: `src/game.cpp:29269-29280`.
- Documentation: `docs/AUTOMATIA_GUI_ASSISTED.md:19-23`.
- Observed source behavior: `--automatia-debug-keyboard` enables capsule debug,
  `AutomatiaUI::enable(true)` and `AutomatiaUI::enableKeyboard(true)` itself.
- Documentation describes supplying both `--automatia-debug-ui` and
  `--automatia-debug-keyboard`. They are not independent opt-in requirements in
  the actual CLI implementation.
- Future decision: either document the coupling accurately or deliberately
  change option semantics with compatibility tests and explicit approval.
- Any future MCP graphical capability must enforce its own permission boundary.
- Phase 2A exposes neither keyboard nor UI-control tools, so does not activate
  either runtime flag.

## FOLLOWUP-REPLAY-001: disk frame limit duration is described incorrectly

- Source: `src/automatia_replay.cpp:14`:
  `MAX_FRAMES_ON_DISK = 60U * 60U * 10U`, which is 36,000 frames.
- Documentation: `docs/AUTOMATIA_FORMAT_COMPATIBILITY.md:10` describes this as
  10 hours at 60 fps.
- Arithmetic: 36,000 / 60 = 600 seconds, or **10 minutes** at 60 frames/second.
  Replay is tick-based, so wall-time interpretation also depends on tick rate.
- Future decision: correct the duration wording, or separately approve a changed
  numeric limit with memory/performance/format tests if ten hours was intended.
- Do not silently increase parser bounds or bump replay versions as a bridge fix.
- The Phase 2A bridge does not change replay limits or claim native replay validation.

## FOLLOWUP-MOUSE-001: MCP mouse replay acceptance

- Earlier baseline: game-scoped MCP mouse input was traceable in evidence but had no deterministic replay consumer.
- Current implementation: a separate version-1 `mcp_actions.json` stream, bounded recorder/cursor, guarded frame dispatcher, optional Bug Capsule persistence, and a `START CAPSULE REPLAY` MCP launch path are present. Legacy semantic replay remains unchanged.
- Current verification: native and mocked bridge tests cover schema, order, gates, rejection, cleanup policy and safe artifact discovery. Actual same-build live replay, SDL event consumption during replay, and observed outcome equivalence remain NOT TESTED until Phase 3E live acceptance.
- Safety: capsule replay is restricted to discovered complete capsules containing the MCP action stream. The bridge rejects VR/network capsules, does not expose raw action-stream content, and leaves game-control flags disabled by default. A replay launch request is not a PASS by itself.
