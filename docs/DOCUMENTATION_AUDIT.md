# Documentation audit

Last verified against `master` commit
`7ee728300eb7451150fd12efc48e75b3342ddcc9` on 2026-10-09.

## Purpose

This audit makes the repository's current documentation follow the integrated
source tree rather than older branch plans or unverified runtime claims. Source,
CMake configuration, serializers, registered tests, and observed build results
are treated as stronger evidence than historical prose.

The authoritative documentation set is:

- `README.md` for orientation and supported feature summary.
- `docs/ARCHITECTURE.md` for ownership and data flow.
- `docs/BUILD.md` and `docs/TESTING.md` for reproducible verification.
- `docs/VR.md`, `docs/PLAYABLE_Z.md`, `docs/MULTIPLAYER.md`, and
  `docs/SAM_MODDING.md` for focused subsystem behavior.
- `docs/STATUS.md` for evidence-backed status and current limitations.
- `EDITING.txt` for a short ZED editor reference.

## Survey coverage

The final survey traced the game/editor targets, main loop, OpenGL and OpenXR
rendering, camera ownership, input and controller actions, VR UI/hands/item
poses, audio backend gates, UDP/Steam/EOS/PlayFab integration points, headless
startup, party and late-join protocols, character/world saves, map and
`.lmp` serialization, Playable-Z floors/layers/stairs/lighting/navigation,
ZED/editor paths, generated entities and followers, S.A.M. registries and
stable IDs, Text Source scripts, packaging, CI/CMake profiles, and every
registered CTest target.

The survey also searched for stale player-limit, branch, build-directory,
three-layer, option-name, and VR-status claims. Historical reports and design
notes remain available for provenance, but they now point readers to the
focused current documentation where appropriate.

## Status vocabulary

- **Stable for tested scope** means the relevant source path compiled and its
  deterministic tests or other stated checks passed in this audit.
- **Implemented but needs more testing** means code and/or deterministic
  coverage exists, but live hardware, graphical, service, or multiplayer
  acceptance was not performed.
- **Experimental or partial** means the runtime intentionally limits or
  rejects part of the feature, or its acceptance surface is still narrow.
- **Known limitation** means a current behavior or verification gap that should
  not be presented as a roadmap promise.

These labels do not certify proprietary asset provenance, hardware support,
Steam entitlement, online service behavior, or end-to-end gameplay.

## Final verification evidence

On Windows, fresh Release builds of the primary passed for:

- OpenXR ON, Steamworks OFF, OpenAL, S.A.M., 15-player mode: game, editor, and
  tests built; 25/25 runnable CTest tests passed.
- OpenXR OFF, Steamworks OFF, OpenAL, S.A.M., 15-player mode: game, editor,
  and tests built; 20/20 runnable CTest tests passed.
- OpenXR ON, Steamworks ON, OpenAL, S.A.M., 15-player mode: game, editor, and
  tests built; 25/25 runnable CTest tests passed.

The graphical Playable-Z runtime characterization was disabled in each default
Windows run. Linux, a headset/OpenXR runtime session, live Steam services, and
live multiplayer clients were unavailable and are not claimed as verified.

## Archive policy

`helpful stuff/`, the dated VR reports, and the Windows build catch-up file
contain useful historical requirements, investigations, and design rationale.
They are not the current specification. Root documentation and source evidence
take precedence when they differ.

`README.original.txt` and `README-SDL.txt` are upstream/legacy support files.
The bundled `windows-package/Automatia/README.md` and `EDITING.txt` are
package-facing summaries; build and architecture details remain in the root
docs.

The untracked `helpful stuff/Barony Automatia LMP Map Format Specification.txt`
was preserved untouched as user-owned work and is excluded from committed
documentation changes.
