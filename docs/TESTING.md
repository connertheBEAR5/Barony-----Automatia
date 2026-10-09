# Testing

Last verified against 7ee728300eb7451150fd12efc48e75b3342ddcc9 on 2026-10-09.

## Running CTest

Configure with BUILD_TESTING=ON, build the chosen configuration, then run:

~~~powershell
ctest --test-dir <build-dir> -C Release --output-on-failure
~~~

The current registered tests are:

- custom_dialogue_document and quest_ownership: JSON dialogue, quest schema,
  ownership, and validation.
- automatia_foundation: save envelopes, identities, party/late-join wire
  boundaries, unknown-field/custom-item retention.
- sam_21_integration_contract, sam_room_generation, sam_framework_refresh:
  S.A.M. contracts, deterministic room injection, and refresh behavior.
- text_source_script: native/extension script parsing and registry behavior.
- minimimic_authored_characterization: authored Mini Mimic properties and
  runtime characterization contracts.
- room_group and procedural_room_generation: editor room-group and generated
  room metadata.
- vertical_navigation, cross_floor_path, playable_z_characterization:
  vertical movement/path and Playable-Z/map/save compatibility.
- party_backend, social_party_ui_model, party_chat: persistent party
  operations, recipient UI state, and chat routing models.
- illusion_magic, skill_books, player_movement_math: feature models and movement
  calculations.
- audio_backend_configuration: generated audio backend selection.
- OpenXR-enabled builds additionally register vr_ui_math, vr_controls,
  vr_gestures, vr_item_pose, and vr_model_profile.

## Graphical runtime characterization

playable_z_runtime_characterization launches the full game with
--automatia-stage4d-z3-transition-characterization. On Windows it is disabled
by default because it requires a display, audio/device setup, and controlled
interactive exit. Enable BARONY_ENABLE_GRAPHICAL_RUNTIME_CTEST=ON only on a
runner prepared for that test. A disabled test is not a pass.

## Live/manual tests

The source contains Unix-only live probes for late join and cross-map party
behavior plus shell runners in tests/. The manual quest procedure in
docs/custom_dialogue_shared_quest_two_client_test.md requires an authoritative
server and two real clients. VR requires a real OpenXR runtime/headset and
manual checks of stereo projection, hand/item placement, UI, audio recovery,
startup/shutdown, and non-VR fallback.

Manual coverage also remains necessary for:

- editor placement, Room Groups, ZED vertical navigation, and graphical light
  previews;
- legacy and V4.10 map load/save in a real game/editor session;
- stairs, cross-floor lighting, AI/followers, multipart/generated entities;
- Steam initialization, entitlement/DLC, lobby/session transport;
- 15-player, late-join, reconnect, character restore, and party UI sessions;
- headless LAN startup/autostart/autosave and safe rejection of unsupported
  public/password modes.

## Audit result for the current primary

On Windows, the current primary was independently verified in three fresh
Release configurations:

| Configuration | Build | Runnable tests |
| --- | --- | --- |
| OpenXR ON, Steamworks OFF, OpenAL, 15-player, S.A.M. | passed game/editor/tests | 25/25 passed; graphical runtime disabled |
| OpenXR OFF, Steamworks OFF, OpenAL, 15-player, S.A.M. | passed game/editor/tests | 20/20 passed; VR tests absent and graphical runtime disabled |
| OpenXR ON, Steamworks ON, OpenAL, 15-player, S.A.M. | passed game/editor/tests | 25/25 passed; graphical runtime disabled |

These results do not cover Linux, a headset, Steam runtime services, or live
networked clients. MSVC emitted many existing legacy conversion/deprecation
warnings; no new integration error was observed in the verified builds.
