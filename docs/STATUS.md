# Current status and limitations

Last verified against 7ee728300eb7451150fd12efc48e75b3342ddcc9 on 2026-10-09.

## Evidence-backed classification

### Stable for the tested scope

- Windows MSVC Release compilation of the game, editor, deterministic tests,
  OpenXR-enabled sources, OpenXR-disabled sources, and Steamworks-enabled
  sources.
- Registered deterministic CTest models for saves, identities, party wire
  state, quest ownership, S.A.M. contracts, Text Source parsing, room groups,
  vertical/path math, Playable-Z characterization, audio selection, and VR
  math/input/pose/profile helpers.
- Desktop fallback compilation with the VR namespace absent.
- Local history: VR checkpoint -> VR-to-maindev merge -> maindev stabilization
  -> maindev-to-master merge.

### Implemented but needs more testing

- OpenXR frame submission, stereo projection, head/hand tracking, tablet UI,
  hotbar, haptics, audio recovery, out-of-bounds recovery, and VR/non-VR
  switching on real hardware.
- Steamworks runtime initialization, identity/ownership, lobbies, Workshop,
  DLC, and online transport.
- Headless LAN, late join, reconnect, character restore, party UI, and
  divergent-map multiplayer with real clients.
- Graphical ZED/editor workflows and the full graphical Playable-Z runtime.
- FMOD, EOS, PlayFab, Linux, macOS, and other platform-specific builds in this
  Windows-only verification environment.

### Experimental or intentionally partial

- Direct-LAN headless late join is marked experimental by the runtime and uses
  bounded snapshot/spawn authorization.
- Headless private/password challenge and public listing are parsed but fail
  closed; they are not supported hosting modes in this revision.
- playable_z_runtime_characterization is visible in CTest but disabled by
  default on Windows.
- OpenXR remote hands and mixed VR/non-VR presentation are implemented but have
  no live multiplayer acceptance result here.

## Known limitations

1. No installed Linux environment was available, so no Linux compile or test
   result is claimed.
2. No HMD/OpenXR runtime was available. Lens distortion, tracking quality,
   actual controller offsets, VR menu usability, SteamVR-as-OpenXR behavior,
   runtime audio recovery, and session shutdown remain unverified.
3. No live multiplayer session was run. CTest cannot prove 15-player
   transport, Steam lobbies, late joining, reconnect, divergent-map packet
   scope, or client-visible party/quest behavior.
4. Graphical runtime characterization and graphical editor acceptance are not
   unattended Windows tests.
5. Headless startup uses a hidden OpenGL context. Plain --headless opens no
   socket; safe public/password hosting is not implemented.
6. Legacy maps remain one-floor compatibility content. They load through old
   conventions but do not become fully authored stacked maps automatically.
7. The current mod profile lookup selects one highest-priority mounted
   vr/held_models.json; it does not merge profile layers from all mounted mods.
8. The codebase retains substantial legacy compiler warnings, especially
   narrowing conversions and unsafe-C-runtime deprecation warnings. They did
   not fail the verified builds but remain maintenance debt.

## Stabilization fixes in this integration

- Common MainMenu.cpp VR control-label code is guarded so the desktop build does
  not reference OpenXR-only symbols.
- Remote VR Gremlin hand-model selection uses the remote rendered player's
  stats instead of local clientnum stats.

## What this status does not claim

An executable, clean CMake configure, manifest, deterministic test, or
successful link is not evidence of gameplay, editor usability, hardware
compatibility, legal asset provenance, Steam entitlement, or networked
end-to-end behavior. Those claims require the manual environments listed in
TESTING.md.
