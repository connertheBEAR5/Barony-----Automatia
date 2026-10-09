# S.A.M., custom items, and modding

Last verified against 7ee728300eb7451150fd12efc48e75b3342ddcc9 on 2026-10-09.

## Runtime identity model

The runtime has two item identity layers:

- a session-local nonnegative numeric runtime item ID used by gameplay tables;
- an optional namespaced S.A.M. stable ID such as mod:item used by authored
  data, saves, dialogue, quest conditions, and rewards.

Automatia does not assume every runtime item ID is below the original vanilla
NUMITEMS bound. When a stable ID is present and registered, it is authoritative
for remapping. ZED's concrete item field keeps the historical runtime-ID-plus-
offset representation, while map metadata (SMID) records the stable identity.

Unknown custom items are retained in world JSON with stable ID, source, and
opaque payload. They are not silently clamped or deleted because the current
session lacks the defining mod. An unavailable authored ground item or reward
is rejected/omitted by the relevant atomic authoring path rather than becoming
an arbitrary vanilla item.

Monster inventory/equipment persistence preserves status, beatitude, quantity,
identification, chance, category, slot, and source metadata. Stable identity is
the compatibility anchor; numeric IDs are not portable across sessions or mod
catalog changes.

## S.A.M. integration

SAM_FRAMEWORK_ENABLED is ON by default. The current tree contains S.A.M. 2.8
runtime adapters, class/item registries, workshop/catalog refresh, room
injection, QuickJS/Lua integration, and compatibility tests. S.A.M.-provided
room candidates append to the existing deterministic procedural room pool; they
do not replace authored Room Groups.

The loaded S.A.M. catalog and deterministic room-provider selection contribute
to the authenticated SAMF fingerprint used by lobby/late-join compatibility
checks. A client with a mismatched catalog should not be treated as equivalent
to the server's content set.

The current integration does not contribute Text Source commands from S.A.M.;
the unified Text Source extension registry is the supported adapter boundary.
The S.A.M. source, schema, and terms are covered by src/sam/LICENSE and
src/sam/NOTICE.txt.

## Text Source and dialogue

Text Source data remains in the existing entity/map representation. The native
registry and extension registry are shared by runtime parsing, the editor's
script tester, and the searchable library. JSON NPC dialogue supports branches,
choices, requirements, per-player memory, persistent actions, mechanisms,
quests, and stable-ID item references.

Quest dialogue schema 2 adds true Party and World ownership. Schema 1 preserves
its historical Personal fallback until explicitly upgraded in the editor.

## Mod model profiles

The VR model viewer can save a normalized path-keyed vr/held_models.json
profile inside a selected mod or export it elsewhere. Absolute paths and parent
traversal are rejected. This profile is below shipped vr_hand_items.json
item/model/category overrides, so release tuning can correct an item without
editing the mod asset.

## Compatibility expectations

Keep stable IDs namespaced and stable, keep the defining catalog available, and
avoid reusing an identity for a different item/class. Numeric runtime IDs,
current workshop ordering, and network player slots are not compatibility
identifiers. Test old saves with the same or a deliberately migration-aware
content catalog before distribution.

Deterministic tests cover registry contracts, catalog refresh, item/save
retention, room injection, and editor-facing stable-ID rules. A live multi-mod,
reconnect, and late-join matrix was not run in this audit.
