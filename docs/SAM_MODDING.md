# S.A.M. and modding

SAM 3.8.0 integration is implemented in Automatia's Lua, JavaScript, and engine input paths. The Steamworks Release build and bounded local Lua and JavaScript scripted-movement gameplay acceptance have passed; third-party mod compatibility and external multiplayer acceptance remain pending.

## Current implementation

The S.A.M. integration provides a runtime catalog and namespaced stable item
identity. Custom items are not required to fit the built-in `NUMITEMS` range
when Automatia’s catalog/serialization paths are used. Runtime lookup maps
stable metadata to the active runtime representation.

Current code and tests cover:

- stable and namespaced item IDs;
- catalog registration and lookup;
- built-in and custom item preservation through serialization;
- monster inventory templates and application;
- mod metadata and runtime contract loading;
- character/world/save and Bug Capsule interactions where the data is present;
- S.A.M. 2.8 integration contracts and room-generation refresh behavior.

## Previous integration baseline (3.7.0)

The earlier embedded framework advertised S.A.M. 3.7.0. Its Lua and JavaScript
API registrations and Barony host hooks were integrated. Engine hookups cover stable custom items, item wear and
on-hit effects, loot generation and fixtures, settings and input actions,
camera overrides, single-player game speed, music and custom sound playback,
rules/stat modifiers, test-mode lifecycle, and the authenticated SAMNet
transport. The focused tests, full Release build, CTest suite, runner
self-test, and regression suite pass on 2026-10-26.

This is integration/build acceptance, not live acceptance of third-party mods.
No downloaded SAM mod has been run yet. Current limits to account for during
mod testing:

- `sam_stop_sound` stops local custom-sound channels; stop requests are not
  broadcast to other multiplayer peers.
- SAMNet ordered messages require a SAM-capable peer to announce HELLO. Old
  stock clients do not participate in that channel.
- Direct UDP source-address checks are available for direct networking. Steam
  and EOS rely on Barony's authenticated transport identity instead.
- Camera, settings, speed, loot, sound, and multiplayer behavior have passed
  compilation and existing regression checks, but still need live mod
  scenarios before gameplay compatibility is accepted.

Mods targeting that baseline can declare `framework_min_version` as `3.7.0`;
the documented limitations above remain unverified gameplay paths.

## 3.8.0 scripted controls

The 3.8.0 API adds controls that use Barony's regular gameplay input path:

- `sam_hold_input(player, action [, strength])` holds a gameplay action until
  released.
- `sam_press_input(player, action [, ticks])` holds it briefly (default 3 ticks,
  limited to 1–3000).
- `sam_release_input(player [, action])` releases one or all script-held actions.
- `sam_set_facing(player, yaw)` turns a local player to a yaw in radians.

Supported action names are `Move Forward`, `Move Backward`, `Move Left`,
`Move Right`, `Turn Left`, `Turn Right`, `Look Up`, `Look Down`, `Quick Turn`,
`Use`, `Attack`, `Cast Spell`, `Defend`, and `Sneak`. Script holds are merged
with normal input and cleared when a run starts or ends. A script should always
release a persistent hold once it has completed its movement or interaction.

The 3.8.0 APIs are **build-accepted** in the Steamworks Release configuration. Bounded local gameplay acceptance passed for Lua controls, including movement through Barony's gameplay input path, facing, hold/release, and timed-press expiry. Temporary JavaScript fixtures passed malformed-argument rejection and held-input preservation checks (11/11), and a separate movement fixture confirmed that holding `Move Forward` moves the local player through Barony's normal controls before releasing it (5/5). The JS movement fixture ran with `--nosteam -nosound` in an isolated temporary profile and exited through `sam_test_done`. Third-party mod compatibility, external multiplayer behavior, and upstream single-player/multiplayer edge cases remain **NOT TESTED** here.

## Workflow

1. Define namespaced stable metadata for the mod item.
2. Register it through the S.A.M. catalog/runtime path.
3. Use the returned runtime mapping rather than assuming a built-in numeric
   item ID.
4. Exercise inventory templates, save/load, and unknown/custom-item retention.
5. Run the S.A.M. contract, room-generation, and persistence tests before a
   live editor/game session.

## Status and limits

The current status is **STRUCTURALLY VERIFIED** for contracts and serialization, with **BOUNDED LOCAL GAMEPLAY ACCEPTANCE** for S.A.M. 3.8 scripted controls as described above. A real third-party mod package, workshop flow, live editor authoring session, external multiplayer compatibility, and every external mod’s asset behavior were not live-accepted. Unknown or future metadata must still pass the parser’s validation rules; serialization compatibility is not a promise that every historical third-party mod is losslessly supported.

See [PLAYABLE_Z.md](PLAYABLE_Z.md) for editor/floor interactions and
[AUTOMATIA_FORMAT_COMPATIBILITY.md](AUTOMATIA_FORMAT_COMPATIBILITY.md) for
save/capsule format boundaries.
