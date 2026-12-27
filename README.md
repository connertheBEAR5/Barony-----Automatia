# Barony Automatia

**[Start here: active mod work, source atlas and team guide](docs/START_HERE.md)**. The dated verification table below is a historical profile, not the current [Release baseline](docs/STATUS.md).

Barony Automatia is a Windows-first development build of Barony with
deterministic testing and evidence tooling, authored vertical map layers
(Playable-Z), expanded multiplayer infrastructure, S.A.M. mod support, ZED
editor extensions, and optional OpenXR/SteamVR rendering.

This is a source checkout. Proprietary Barony game data is not included; a
legal data installation is required for a playable game or editor session.

## Current verified status

Last verified against `HEAD` `17d226ce` on 2026-10-13. The working tree is
intentionally dirty and remains authoritative; the verification below includes
the current uncommitted source changes.

| Area | Current status |
| --- | --- |
| Windows Release build | Automated build passes with MSVC/Visual Studio 18 2026, OpenXR and S.A.M. enabled, Steamworks disabled |
| CTest | 33 registered, 32 runnable, 32 passed, 1 disabled graphical runtime test |
| Automatia runner | Self-test passes; result and suite consistency checks are exercised |
| Local multiplayer | Deterministic connection, replay, late-join, fault, soak, crash-fixture, and 2/4/8/14-remote-client scale evidence passes |
| Playable-Z | Structural and deterministic characterization verified; graphical runtime acceptance is pending |
| VR | OpenXR/SteamVR code and synthetic pose replay are verified; physical headset acceptance is pending |
| Steam | Compiled/structurally verified; live two-party gameplay is blocked by the required second participant |
| External LAN/WAN | Explicit opt-in tooling exists; live two-machine acceptance is blocked |

Do not treat a build, a local UDP run, a synthetic pose replay, or a Steam
capability probe as live graphical, headset, Steam two-party, LAN, WAN, or
15-active-player listen-server acceptance.

## Feature map

- Server-authoritative Barony runtime, persistent world/character state, map
  instances, parties, late join, and headless local test topology.
- Up to 15 compiled player slots with `BARONY_SUPER_MULTIPLAYER=ON`.
- Authored structural layers mapped to playable floors, stairs, floor-aware
  entities, collision/path data, lighting, persistence, and editor support.
- Logical replay, application-level Bug Capsules, hierarchical evidence and
  canonical state hashes.
- Local deterministic multiplayer replay with typed network events, snapshots,
  late join, fault simulation, crash classification, and scale orchestration.
- Optional Windows OpenXR runtime with controller/HMD pose boundaries and
  synthetic pose replay.
- S.A.M. stable/namespaced item IDs, runtime catalog handling, custom-item
  preservation, monster inventory templates, and serialization contracts.
- ZED/Editor Playable-Z layers, stairs, properties, save/load, and preview
  paths; pointer/spatial workflows still require manual validation.

## Quick start

Use a separate build directory for each materially different configuration.

```powershell
cmake -S . -B build-codex-master `
  -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=C:/dev/vcpkg/scripts/buildsystems/vcpkg.cmake `
  -DBUILD_TESTING=ON `
  -DBARONY_AUDIO_BACKEND=OPENAL -DFMOD_ENABLED=OFF -DOPENAL_ENABLED=ON `
  -DBARONY_SUPER_MULTIPLAYER=ON -DSAM_FRAMEWORK_ENABLED=ON `
  -DSTEAMWORKS=OFF -DAUTOMATIA_OPENXR=ON
cmake --build build-codex-master --config Release --parallel 6
ctest --test-dir build-codex-master -C Release --output-on-failure
```

The executable is `build-codex-master/Release/barony.exe`. See
[BUILD.md](docs/BUILD.md) for prerequisites, Steamworks, non-VR, packaging,
and dependency details.

## Documentation

- [STATUS.md](docs/STATUS.md) — authoritative current status, limitations, and
  acceptance matrix.
- [ARCHITECTURE.md](docs/ARCHITECTURE.md) — subsystem ownership and data flow.
- [TESTING.md](docs/TESTING.md) — build, CTest, runner, and suite commands.
- [AUTOMATIA_TEST_RUNNER.md](docs/AUTOMATIA_TEST_RUNNER.md) — definitions,
  artifacts, expected failures, and requirement gating.
- [AUTOMATIA_FORMAT_COMPATIBILITY.md](docs/AUTOMATIA_FORMAT_COMPATIBILITY.md)
  — versioned formats, limits, and malformed-input behavior.
- [AUTOMATIA_BUG_CAPSULES.md](docs/AUTOMATIA_BUG_CAPSULES.md) — capture,
  restore, and replay workflow.
- [AUTOMATIA_EVIDENCE.md](docs/AUTOMATIA_EVIDENCE.md) — timelines, hashes,
  assertions, and result files.
- [PLAYABLE_Z.md](docs/PLAYABLE_Z.md) — vertical layers and current evidence.
- [MULTIPLAYER.md](docs/MULTIPLAYER.md) — slots, transports, late join, and
  local scale results.
- [VR.md](docs/VR.md) — OpenXR/SteamVR runtime and current acceptance gaps.
- [SAM_MODDING.md](docs/SAM_MODDING.md) — stable IDs, custom items, and saves.
- [AUTOMATIA_GUI_ASSISTED.md](docs/AUTOMATIA_GUI_ASSISTED.md) — local semantic
  UI control and its safety boundary.
- [AUTOMATIA_STEAM.md](docs/AUTOMATIA_STEAM.md) and
  [AUTOMATIA_NETWORK_EXTERNAL.md](docs/AUTOMATIA_NETWORK_EXTERNAL.md) — live
  transport prerequisites and blocked statuses.

Historical design notes are retained where useful, but current source,
registered tests, and the status vocabulary in `STATUS.md` take precedence.
