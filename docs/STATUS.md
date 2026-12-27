# Current status

## Active baseline, 2026-12-20

Dirty `master` at `17d226ce`. [Start here](START_HERE.md) Â· [Active roadmap](MOD_DEVELOPMENT_ROADMAP.md). The October snapshot below is historical, including its suite count and freeze recommendation. The active tree is **build-codex-master-steam**, not the Steam-off example in BUILD. CTest Release enumeration: 55 registrations, not 55 passes. Steamworks, super multiplayer, OpenXR option, SAM and testing ON, OpenAL, EOS/PlayFab and graphical runtime CTest OFF.

[Evidence and build fingerprints](HISTORY_INDEX.md) · [Source atlas](knowledge/README.md). VERIFIED below is strictly scoped. Everything not covered remains NOT TESTED in this cycle.

| Surface | Implementation | Verification and open boundary |
| --- | --- | --- |
| Playable-Z | FLOR, EFLR, ELYR, FDRV, assignment, stairs, floor grids, lights, pathing and save paths present | VERIFIED fresh pre-SDL round trips, single-floor control, spawns, traversal and AI checks. Follower, body part, name tag, light and script-fired projectile floor fields pass in the pre-SDL chain (2026-12-20). Floor-by-floor scripting query and graphical rendering NOT TESTED, PZ-02 residual. |
| Zed | Layer readout, Tile Stack, marker preview, stair palette and properties. Text Source sandbox and library already implemented. | VERIFIED Release and focused tests, including EDITOR-01 invalid target and numeric text overwrite fixes. GUI persistence and tester interaction NOT TESTED. EDITOR-02 awaits a manual pointer session, EDITOR-03 open. |
| Creator content | Procedural rooms, Mini Mimic, custom dialogue and quest paths | VERIFIED focused room, marker and document tests. Shared quest live workflow pending CONTENT-01. |
| S.A.M. | Embedded 3.8.0, stable/runtime catalogs, scripts, templates, saves | VERIFIED framework refresh, generation and bounded container checks. Past controls reported in SAM_MODDING. Workshop and 1.11 compatibility unknown, SAM-01. |
| VR | OpenXR, hand offsets, wrist/persistent HUD, wheel, tracking and listener paths | VERIFIED six offline VR tests. No live headset claim, VR-01. |
| Multiplayer | 15-slot compile branch, Steam, roster, snapshot and reconnect paths | Source-inspected. Prior dedicated 14-remote evidence only. Actual private Steam, external LAN/WAN, VR sync and 15-active listen NOT TESTED, MP-01/02. |
| Performance | Frame/tick collection opt-in | PARTIAL: source/audit, no representative laptop or isolated GPU measurements, PERF-01. |
| Developer tools | Runner, input, telemetry, screenshots, capsules, replay and test transports retained | Phase 3E PARTIAL, historical acceptance FAILED. 3F/S6 NOT TESTED. No new replay, network or MCP acceptance, DEV-01. |

## Historical snapshot follows

Last verified against `HEAD` `17d226ce` on 2026-10-13. This describes the
authoritative dirty working tree, not a committed release.

## Status vocabulary

- **AUTOMATED VERIFIED** â€” deterministic or headless automated evidence passed.
- **STRUCTURALLY VERIFIED** â€” source/contracts and focused tests pass, but the
  target live environment was not exercised.
- **LIVE VERIFIED** â€” exercised in the actual target hardware/network/service.
- **BLOCKED** â€” the required environment, account, hardware, or second party
  was unavailable.

## Major-system matrix

| System | Implemented | Automated | Live accepted | Current limitation |
| --- | --- | --- | --- | --- |
| 15-player core | Yes, with `BARONY_SUPER_MULTIPLAYER=ON` | 14 remote-client dedicated topology, including slot 14 | No | 15 active characters in a listen-server topology remain pending |
| Playable-Z | Yes | Structural characterization, persistence, navigation, hashing, and capsule coverage pass | No graphical runtime claim | Display/audio/full-game-loop acceptance remains pending |
| Steam | Yes when built with Steamworks SDK | Capability/lifecycle contracts and unavailable-state handling pass | No | `BLOCKED â€” LIVE SECOND STEAM PARTICIPANT REQUIRED` |
| LAN/WAN | IPv4 UDP host/client tooling exists | Local deterministic transport and verifier pass | No | `BLOCKED â€” SECOND NETWORK MACHINE REQUIRED`; WAN/NAT not tested |
| VR | Windows OpenXR/SteamVR path exists | Synthetic pose replay and VR unit tests pass | No | Physical headset/runtime acceptance pending |
| S.A.M. | Stable IDs, catalog, custom item preservation, templates, saves | Contract and serialization tests pass | Structural only | Real mod/editor/workshop workflow not live-accepted |
| ZED | Layer/stair/property/save/load/preview paths exist | Source and characterization coverage | No | Pointer/spatial workflows need manual verification |
| Bug Capsules | Application-level checkpoint/restore/replay | Format and multiplayer capsule tests pass | No | No raw process-memory snapshots; graphical cross-build replay pending |
| Replay | Logical and typed network replay v1 | Record/repeat/playback passes locally | No external claim | External timing and Steam timing are not deterministic guarantees |

## Verification snapshot

- Release build: pass.
- CTest: 33 registered; 32 runnable and passed; 1 disabled
  `playable_z_runtime_characterization`.
- Runner self-test: pass. Its expected-failure, timeout, crash, requirement,
  and malformed-definition fixtures are intentional checks, not product
  failures.
- Current-binary smoke, evidence, and multiplayer-smoke suites: pass.
- Broad local suites already accepted in this cycle include replay, capsules,
  evidence, Playable-Z, synthetic VR, regression, fault, recovery, crash
  fixtures, soak, and 2/4/8/14-remote-client scale. See `TESTING.md` for the
  artifact record.

## Current issues and limits

1. The graphical Playable-Z runtime characterization is disabled by default on
   Windows because it requires a display, audio device, and controlled exit.
2. Physical OpenXR headset behavior is not accepted by synthetic replay.
3. Steam two-party gameplay is blocked by the required live second Steam
   participant. The available probe reported `STEAM_USER_NOT_LOGGED_IN`.
4. External LAN/WAN gameplay is blocked by the required second network machine.
   IPv6, discovery, firewall/NAT, and routed Internet behavior are unverified.
5. A 14-remote-client dedicated test is not the same as 15 active characters
   in a listen-server. The latter remains pending.
6. Editor pointer/spatial interactions and real mod-workshop/editor sessions
   remain manual acceptance work.

## Historical issue reconciliation

- The generated-map `assignActions(map_t*, ...)` crash path is structurally
  addressed by authored-layer/generation routing and covered by current
  characterization/source contracts. A full graphical start/exit/regenerate
  sequence has not been live-accepted, so the status is **STRUCTURALLY
  ADDRESSED BUT NOT LIVE-VALIDATED**.
- Floor assignment, generated children, stairs, save/load metadata, vertical
  navigation, projectiles/items/followers, and the relevant lighting/ceiling
  contracts have current deterministic coverage. This does not certify every
  graphical combination.
- Old notes describing the local 8/14-client scale run as unstable are
  historical; the accepted current local evidence includes 2, 4, 8, and 14
  remote-client scale. That evidence still does not prove external or Steam
  play.

## Pending acceptance

- Full graphical Playable-Z sequence and GUI-assisted session.
- Physical OpenXR headset recording/replay.
- Two-party Steam session and gameplay.
- Two-machine LAN gameplay.
- Routed WAN/NAT behavior.
- Listen-server with slot 0 host plus slots 1..14 active players.

## Recommended next action

Perform the pending live hardware/network acceptance, with a real headset,
second Steam participant, and second network machine available. Keep this
cycle frozen until those boundaries are tested; do not infer them from local
deterministic artifacts.
