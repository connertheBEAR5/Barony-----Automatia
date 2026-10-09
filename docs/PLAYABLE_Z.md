# Playable-Z and stacked maps

Last verified against 7ee728300eb7451150fd12efc48e75b3342ddcc9 on 2026-10-09.

## Terms

Playable-Z has three distinct axes:

- authoredMapLayer is a physical/editor layer in the 32-layer authored map
  stack (0..31).
- PlayableFloorId is gameplay and spatial-simulation membership used by
  collision, interactions, mechanisms, path queries, and entity visibility.
- Entity::z is local model/animation elevation and remains independent of the
  structural layer.

For layer-authored content the renderer uses:

~~~text
worldRenderZ = localEntityZ + mapLayerWorldZ(authoredMapLayer)
mapLayerWorldZ(layer) = -16 * layer
~~~

The floor table has capacity for 64 IDs, while layer-derived floors are bounded
by the 32 authored map layers. Floor zero is the legacy base view through
map_t::tiles.

## Geometry models

The runtime supports two nonzero-floor representations:

1. An explicit FLOR floor owns a full width * height * 32 tile buffer.
2. A derived floor views the authored stack. For floor N, relative floor,
   obstacle, and ceiling layers read authored layers N, N+1, and N+2. A
   derived floor remains part of the same rendered authored world rather than
   being shifted to a separate visual layer.

This distinction matters for editing and persistence. A tile edit to a derived
floor updates the authored layer and keeps already-created derived views
coherent. Legacy maps without a Playable-Z envelope stay on floor zero; their
old three-layer content is expanded in memory without claiming a stacked world.

## Runtime behavior

Entity behavior runs inside a scoped spatial context carrying playable floor,
revision, and authored layer. Entity lists, tile queries, collision, traps,
mechanisms, and path queries filter by gameplay floor. Followers and hostile
vertical navigation use the same floor-aware context. Rendered geometry and
sprites can still show authored floors above and below the active gameplay
floor, with ordinary depth/occlusion deciding visibility.

Structural lights are generated at their authored layer and can transport into
adjacent structural layers when crossed geometry is open. This is separate from
gameplay-floor isolation. Legacy one-floor maps retain historical light-layer
and entity-shader conventions; negative local Z alone never opts a map into
stacked-light behavior.

An upper-floor ledge can search downward for a valid lower authored surface.
When a landing is valid, the transition preserves local Z, moves the collision
footprint when needed, and applies fall damage per structural floor crossed.
Levitation bypasses the ordinary fall. Player-bound sustained-light effects
follow a stair transition; ordinary fired projectiles remain on their source
floor.

## Stairs and transitions

The current writer uses ZLDR records for authored stair markers and optional
ZTRN records for explicit source/destination transition endpoints. A stair's
source floor is derived from its authored layer, with +1 for up and -1 for
down. Runtime conversion uses actPlayableFloorTransition and keeps local Z
separate from structural height.

ELYR is authoritative for layer-authored entity ownership. EFLR records
explicit nonzero playable-floor membership. Stale EFLR values do not override
an authoritative ELYR assignment for layer-authored content.

## Serialization

The current editor writes BARONY LMPV4.10 with a 32-layer base tile array,
category-specific entity records, then:

1. MPMD version 1 for ambience, ambient light, Room Groups, procedural-room
   metadata, and stable item identities.
2. PZLV version 2 for FLOR, exactly one EFLR, exactly one ELYR, and optional
   ZLDR/ZTRN chunks.

Readers accept older Barony maps. A legacy map becomes one floor with entities
on authored layer/floor zero. Current tests reject malformed/truncated chunks,
exercise V4.8/V4.9/V4.10 compatibility, verify duplicate/invalid records, and
round-trip current metadata. The current world companion save is JSON schema 4
(schemas 1 through 4 are accepted) and stores floor, authored layer, map
instance, local position, and persistent identity separately.

## Editor behavior

ZED exposes 32 authored layers, vertical 3D navigation, floor-aware dialogue
markers, stair/transition properties, Room Groups, procedural-room metadata,
and generic entity copy/save paths. Room Groups copy tiles and/or sprites over
layer cuboids and preserve relative authored-layer offsets; they do not encode
verticality by changing Entity::z.

The editor is a placement/readability tool, not a pixel-exact runtime lighting
comparison. Temporary editor lighting is not saved into the map. Graphical
editor behavior and a full interactive stacked-world session remain manual
acceptance work.

## Current limitations

The deterministic characterization is strong for serialization, floor access,
navigation math, and compatibility, but Windows CTest disables the full
graphical runtime characterization unless
BARONY_ENABLE_GRAPHICAL_RUNTIME_CTEST is explicitly enabled in an interactive
environment. No current audit run verified every AI/follower, cross-floor
lighting, legacy map, stair, or editor workflow with a live graphical session.
Those areas are implemented but should be reported as needing more testing, not
as universally stable.
