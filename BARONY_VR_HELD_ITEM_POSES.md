# Barony Automatia VR held-item poses

`vr_hand_items.json` controls render-only hand, weapon, shield, and tool
placement. It is installed beside `barony.exe`, remains visible through
PhysicsFS, and is checked for changes once per second. A valid edit therefore
reloads while the game is running.

These transforms affect presentation only. They do not create map entities,
colliders, projectile blockers, or network-authoritative item positions.

## Transform order and coordinates

The final transform is composed in this order:

1. OpenXR `grip/pose` for the physical hand.
2. The matching interaction-profile override.
3. Shared defaults, category, model, and item overrides.
4. The hand-local position and rotation correction.
5. The normalized voxel grip point and final model scale.

Controller-local coordinates follow OpenXR: `+X` is the grip palm-normal
axis, `+Y` is grip up, and `-Z` runs through the curled fingers from little
finger toward thumb. Barony first-person weapons are normally authored with
the handle at high voxel Z and the usable end at low voxel Z. Consequently,
the default `model_forward` is `[0, 0, -1]`.

`rotation_degrees` is applied in controller-local X, then Y, then Z order. It
is converted into the model basis before the grip orientation is transformed
into world space; it is not added to camera or world Euler angles.

`grip_point` is normalized within the voxel bounds. The generic equipped-item
default is `[0.5, 0.5, 0.5]`, so irregular objects such as books and shields
remain centered. Lengthwise weapon models have explicit high-Z anchors in the
shipped `models` table. For example, `[0.5, 0.5, 0.82]` means the center in
X/Y and 82 percent from low to high voxel Z. That exact point is anchored to
the OpenXR grip origin. Use this to put the controller at a handle instead of
compensating with a large arbitrary position offset.

## Override priority

The resolver applies increasingly specific layers:

1. Built-in defaults.
2. JSON `defaults`.
3. JSON `categories`.
4. JSON `models`.
5. JSON `items`.
6. The active `interaction_profiles` defaults.
7. That profile's category, model, and item overrides.

Within any entry, `left` and `right` fields override the common fields for
that physical hand.

Barony category numbers are:

- `0` weapon
- `1` armor
- `3` potion
- `5` magic staff
- `7` spellbook
- `9` thrown
- `10` tool

Use the one-time `[AUTOMATIA VR ITEM]` line in `log.txt` to obtain the exact
item ID, category, first-person model ID, active controller profile, resolved
transform, and final scale seen by the renderer.

## Example

```json
{
  "version": 3,
  "defaults": {
    "equipped_item": {
      "position_meters": [0.0, 0.0, 0.0],
      "rotation_degrees": [0.0, 0.0, 0.0],
      "model_forward": [0.0, 0.0, -1.0],
      "model_up": [0.0, 1.0, 0.0],
      "grip_point": [0.5, 0.5, 0.5],
      "scale": 0.78
    }
  },
  "categories": {},
  "models": {
    "314": {
      "grip_point": [0.5, 0.5, 0.86],
      "rotation_degrees": [0.0, 0.0, 2.0]
    }
  },
  "items": {
    "2": {
      "right": {
        "position_meters": [0.002, 0.0, 0.0]
      }
    }
  },
  "interaction_profiles": {
    "/interaction_profiles/oculus/touch_controller": {
      "defaults": {},
      "categories": {},
      "models": {},
      "items": {}
    }
  }
}
```

Tune `grip_point` first, then rotation, then only a small position correction.
Large position values usually indicate that the grip point or model axis is
wrong. Keep model-specific changes in `models` when several items share the
same first-person voxel; use `items` only when gameplay item identity matters.

## Mod-authored model profiles

The in-game Modding -> View Model tool can create a generic, path-based layer
at:

```text
<selected mod>/vr/held_models.json
```

This file is intended for a mod author who owns the voxel asset. Its keys are
normalized virtual model paths, never absolute machine paths. Each entry stores
the same placement concepts used by the runtime: position, Euler rotation,
scale, and optional grip-point metadata. The viewer preserves unrelated JSON
members while editing the selected model entry.

This generic author layer is deliberately lower priority than the existing
`vr_hand_items.json` item/model/category/default overrides. A release or local
tuning profile can therefore correct a specific gameplay item without editing
the mod. If no higher-priority override matches, the path profile applies
before the compiled fallback.

Recommended workflow:

1. Select the mod and voxel in Modding -> View Model.
2. Tune grip point first, then rotation, then small position corrections.
3. Verify standalone scale and both left/right tracked-hand attachment modes.
4. Save to the mod when writable, or use Save As / Export for an archive or
   read-only mod.
5. Reload the game/viewer and verify the same placement during gameplay.

The current PhysFS lookup resolves one highest-priority
`vr/held_models.json`. It does not merge several simultaneously mounted mods'
profile files. Keep that limitation in mind when diagnosing an override that
is hidden by a later mount.
