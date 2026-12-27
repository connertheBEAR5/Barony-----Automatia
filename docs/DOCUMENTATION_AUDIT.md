# Documentation audit

Last verified against `HEAD` `17d226ce` on 2026-10-13.

The current authoritative documentation is:

- `README.md` for orientation;
- `docs/STATUS.md` for evidence-backed status and limitations;
- `docs/ARCHITECTURE.md` for ownership/data flow;
- `docs/BUILD.md` and `docs/TESTING.md` for reproducible verification;
- `docs/PLAYABLE_Z.md`, `docs/MULTIPLAYER.md`, `docs/VR.md`, and
  `docs/SAM_MODDING.md` for subsystem behavior;
- the `AUTOMATIA_*.md` files for runner, formats, evidence, capsules, UI,
  replay, Steam, external network, and VR details.

The audit reconciles current source, CMake, tests, runner definitions, versioned
parsers, and observed Windows Release results. Historical reports and design
notes remain useful rationale but are not current acceptance evidence unless
they are explicitly labeled historical.

The standard vocabulary is `AUTOMATED VERIFIED`, `STRUCTURALLY VERIFIED`,
`LIVE VERIFIED`, and `BLOCKED`. A build or deterministic test is never silently
promoted to graphical, headset, Steam, external-network, or listen-server live
acceptance.
