# Architecture

Last verified against 7ee728300eb7451150fd12efc48e75b3342ddcc9 on 2026-10-09.

## Executables and ownership

The CMake project produces two main executables:

- barony owns the game loop, network client/server roles, simulation, rendering,
  audio, save/load, and optional Steam/EOS/PlayFab/OpenXR wiring.
- editor owns ZED map authoring and shares data structures, serializers,
  item/stat definitions, dialogue/quest models, and many rendering utilities.

The editor does not run the OpenXR renderer. CMake keeps game and editor source
lists separate while common source is compiled under the EDITOR definition when
appropriate.

## Runtime data flow

~~~mermaid
flowchart TD
    CLI[Command line and CMake gates] --> Init[init.cpp / init_game.cpp]
    Init --> Loop[game.cpp main simulation loop]
    Loop --> Entities[Entity and behavior systems]
    Loop --> Maps[Map loader and Playable-Z access]
    Loop --> Net[net.cpp UDP/Steam/EOS paths]
    Loop --> Save[Automatia world/character persistence]
    Loop --> Desktop[OpenGL desktop renderer and GameUI]
    Loop --> XR[Optional OpenXR frame loop]
    Maps --> Paths[collision, paths, vertical navigation]
    Maps --> Light[structural light volumes]
    Net --> Party[server-authoritative party backend]
    Net --> Late[bounded late-join snapshots]
    Save --> Identity[durable identities and stable content IDs]
    Editor[editor.cpp / entity_editor.cpp] --> Maps
    Editor --> Save
    SAM[S.A.M. registries and scripting adapters] --> Entities
    SAM --> Editor
~~~

game.cpp coordinates the frame and simulation. entity.cpp and the act*.cpp
behavior files own entity lifecycle and gameplay behavior. maps.cpp turns
authored map records into runtime entities and mechanisms. collision.cpp,
paths.cpp, vertical_navigation*.cpp, and cross_floor_path*.cpp consume
floor-aware geometry. draw.cpp, opengl.cpp, light.cpp, and shader.cpp own the
common graphics path. src/ui/ and src/interface/ own widgets, menus, HUD,
inventory, and editor-facing UI.

## Boundaries that matter

### Simulation versus presentation

Entities in the map list participate in simulation, collision, save state, and
network replication. OpenXR hands and held-item previews are explicitly
render-only entities; they are not map entities and do not become colliders or
authoritative inventory positions. Remote VR hand poses are network data used
for presentation only.

The ordinary desktop camera remains the base camera. The VR frame temporarily
uses per-eye matrices and an external eye framebuffer, then restores the base
camera before the desktop frame continues. This keeps VR projection state out
of normal non-VR rendering.

### Structural layer versus gameplay floor

authoredMapLayer identifies physical/editor structure. PlayableFloorId
identifies gameplay and spatial simulation membership. Entity::z remains a
local model/animation elevation. These values are intentionally separate; see
PLAYABLE_Z.md.

### Durable identity versus network slot

Network player slots are bounded session indices. Automatia durable identities,
party membership, character saves, persistent entity IDs, and S.A.M. stable
item IDs are separate namespaces. Late join and reconnect code binds these
namespaces explicitly instead of treating a slot number as permanent identity.

### Authored data versus generated runtime state

The editor writes .lmp records and metadata. Map loading then creates runtime
children, lights, mechanisms, room candidates, and behavior state. Generated
children receive their own persistent identity where persistence needs to
restore them; an authored source ID is not automatically reused for every
generated instance.

## Audio and platform layers

BARONY_AUDIO_BACKEND selects FMOD, OpenAL, or no audio. AUTO preserves legacy
flags for older build scripts. OpenXR is discovered only on Windows for the
game target and requires the official OpenXR loader with OpenGL support.
Steamworks, EOS, and PlayFab are compile-time integrations; SDK presence does
not imply runtime service availability.

## Important source entry points

- Main loop and command-line modes: src/game.cpp, src/main.cpp, src/init.cpp.
- Common rendering and camera: src/draw.cpp, src/opengl.cpp, src/shader.cpp.
- Maps/editor/serialization: src/files.cpp, src/maps.cpp, src/editor.cpp.
- World state and persistence: src/world_state.*, src/automatia_save.*,
  src/automatia_world_save.*.
- Networking/parties: src/net.*, src/party_manager.*, src/party_protocol.*,
  src/late_join_protocol.hpp.
- S.A.M. and scripts: src/sam/, src/text_source_script*, src/mod_tools.*.
- VR: src/vr/ and the OpenXR call site in src/game.cpp.
