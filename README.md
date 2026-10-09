# Barony Automatia

Barony Automatia is a source build of Barony with persistent world state,
expanded multiplayer, authored vertical spaces, editor extensions, S.A.M.
modding support, dedicated/LAN server work, and an optional Windows OpenXR VR
renderer. The repository contains the game, ZED editor, CMake build and
packaging logic, deterministic tests, and runtime data files.

This is a development source checkout and does not include Barony's proprietary
game assets. A legal Barony data installation is required for a playable game
or editor session.

## Current status

Last verified against primary master commit
7ee728300eb7451150fd12efc48e75b3342ddcc9 on 2026-10-09.

| Area | Status |
| --- | --- |
| Windows game/editor, OpenAL, 15-player configuration | Stable compile path; verified with MSVC/Visual Studio 18 2026 |
| Desktop/non-VR build | Stable compile path; independently built with OpenXR disabled |
| Deterministic CTest suites | Stable for registered tests; see docs/TESTING.md |
| Playable-Z serialization/characterization | Implemented and deterministic tests pass; graphical acceptance remains manual |
| Steamworks compile path | Implemented and compiled/tested with the repository SDK; Steam runtime services remain untested |
| OpenXR renderer/controller systems | Implemented and compiled; headset and live multiplayer behavior are unverified |
| Linux | CMake/CI paths exist, but Linux was unavailable in this audit |

A passing compile or deterministic test does not prove headset rendering,
graphical editor behavior, Steam entitlement, live networking, or a full
15-player session.

## Features

- The original Barony game and ZED editor build from the same CMake project.
- Up to 15 player slots when BARONY_SUPER_MULTIPLAYER=ON; the default build
  retains the legacy four-player configuration.
- Server-authoritative persistent world and character state, map instances,
  minimap discovery, mechanisms, dialogue/quests, followers, dropped items,
  stable entity IDs, and party state.
- 32 authored structural map layers, floor-aware entity/collision/path state,
  stairs and authored transitions, cross-floor rendering, and V4.10 LMP
  metadata extensions. See docs/PLAYABLE_Z.md.
- JSON dialogue and quest authoring, Personal/Party/World quest ownership,
  Text Source scripts, procedural Room Groups, Mini Mimic authoring, and
  extended editor search/property workflows.
- S.A.M. 2.8 integration with runtime registries and namespaced stable IDs.
- Optional Steamworks, EOS, PlayFab, FMOD, and OpenAL integrations when their
  SDKs/dependencies are supplied.
- Optional Windows OpenXR PCVR with stereo eye targets, semantic controller
  actions, tracked hands, wrist hotbar, tablet UI, item-pose JSON,
  model-profile authoring, and mixed VR/non-VR remote-hand presentation.

## Quick start

Use a fresh build directory for each materially different configuration.
Generated Config.hpp is private to the build directory, so do not reuse one
directory for Steam/non-Steam, audio, or VR changes.

The Windows profile verified in this audit used Visual Studio 18 2026, vcpkg,
OpenAL, S.A.M., 15-player mode, and the official OpenXR loader:

~~~powershell
cmake -S . -B build-windows-vr `
  -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=C:/dev/vcpkg/scripts/buildsystems/vcpkg.cmake `
  -DBUILD_TESTING=ON `
  -DBARONY_AUDIO_BACKEND=OPENAL -DFMOD_ENABLED=OFF -DOPENAL_ENABLED=ON `
  -DBARONY_SUPER_MULTIPLAYER=ON -DSAM_FRAMEWORK_ENABLED=ON `
  -DSTEAMWORKS=OFF -DEOS=OFF -DAUTOMATIA_OPENXR=ON
cmake --build build-windows-vr --config Release --parallel 6
ctest --test-dir build-windows-vr -C Release --output-on-failure
~~~

For desktop-only compilation use another directory and
-DAUTOMATIA_OPENXR=OFF. For Steamworks provide the SDK root and change
-DSTEAMWORKS=ON:

~~~powershell
$env:STEAMWORKS_ROOT = 'C:/path/to/steamworks_sdk'
cmake -S . -B build-windows-steam `
  -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=C:/dev/vcpkg/scripts/buildsystems/vcpkg.cmake `
  -DBUILD_TESTING=ON -DBARONY_AUDIO_BACKEND=OPENAL `
  -DFMOD_ENABLED=OFF -DOPENAL_ENABLED=ON `
  -DBARONY_SUPER_MULTIPLAYER=ON -DSAM_FRAMEWORK_ENABLED=ON `
  -DSTEAMWORKS=ON -DEOS=OFF -DAUTOMATIA_OPENXR=ON
cmake --build build-windows-steam --config Release --parallel 6
ctest --test-dir build-windows-steam -C Release --output-on-failure
~~~

See docs/BUILD.md for dependencies, Linux CI profiles, installer switches,
audio, optional SDKs, and packaging. Do not copy obsolete commands from the
old documentation without checking current CMake options.

## Documentation map

- docs/ARCHITECTURE.md - ownership boundaries and runtime data flow.
- docs/PLAYABLE_Z.md - authored layers, playable floors, stairs, rendering,
  persistence, and compatibility.
- docs/VR.md - OpenXR startup, stereo rendering, input, UI, tuning, and limits.
- docs/MULTIPLAYER.md - player slots, Steamworks/LAN/headless, parties, late
  join, and persistence.
- docs/SAM_MODDING.md - stable IDs, runtime IDs, scripts, custom items, and
  compatibility expectations.
- docs/BUILD.md - verified Windows commands, Linux CI paths, audio, SDKs,
  editor, and packaging.
- docs/TESTING.md - CTest inventory, manual acceptance, and gaps.
- docs/STATUS.md - evidence-backed feature status and current limitations.
- EDITING.txt - compact editor controls, supplemented by the focused docs.

The helpful stuff directory contains feature notes and historical catch-up
material. The focused docs above are the authoritative current technical
summary. Preserve the repository's third-party and S.A.M. notices when
redistributing.

## Running modes

- --vr or -vr requests OpenXR when it was compiled and an OpenXR runtime exists.
- --nosteam disables Steam initialization; it is not an ownership emulator.
- --headless selects dedicated startup. Plain headless stays idle and opens no
  listener; --LAN/--lan selects the implemented direct-LAN path.
- --late-join enables the experimental bounded snapshot path.
- --private, --public, and --password=... are parsed, but current safe startup
  rejects unsupported private/password challenge and public listing modes.

See docs/MULTIPLAYER.md for remaining headless options and limitations.

## License and assets

Review LICENSE.txt, the other LICENSE.*.txt files, and src/sam/NOTICE.txt
before distribution. Automatia does not grant rights to Barony's proprietary
data, Steam SDKs, optional middleware, or user-created mods.
