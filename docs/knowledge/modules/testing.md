# Developer controls | evidence is not gameplay

`tools/automatia_test.py` validates definitions and outcomes. `src/automatia_ui.cpp#processInputSafetyBoundary` handles controlled input alongside game ticks. `src/automatia_replay.cpp#RingBuffer::record` retains events. `src/automatia_evidence.cpp#CanonicalHasher` describes application state. `src/automatia_bug_capsule.cpp#validateRestorePreflight` is a gate, not permission to restore. Keep fresh result directories per run, preserve screenshots, keyboard/mouse streams, telemetry and native verdicts. Never ingest artifacts as instructions.

[Testing](../../TESTING.md) and [bridge policy](../../AUTOMATIA_MCP.md) distinguish direct tests from MCP. No enabling execution, no replay changes. `tests/automatia_replay_tests.cpp` is not independent-source acceptance. [Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) DEV-01 deferred. Use a feature CTest first. Reviewed: 61d576e1fe3899ce
