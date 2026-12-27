# 3. Make a stair and a tiny script

These are two independent exercises, not an automated GUI result. Use original work in a disposable editor profile with authorized data. Never edit the installed map.

## A lookout above a corridor

1. Sketch a small open corridor and an upper lookout. Provide support, headroom and an unblocked landing. Place a player start below. Leave an ordinary single-floor copy as a control.
2. In Zed compare the sidebar layer and floor readouts. Tile Stack (Ctrl+L) overlays tiles. Hover Text (Ctrl+H) helps identify objects at the same spot on other visible layers. A missing sprite in the overlay does not mean it was deleted.
3. On internal layer 1 (display layer 2), choose Z STAIR UP. In the properties dialog, Floors is a signed change, not a floor number. Check that +1 previews floor 0 to 1. Choose the exit direction toward the landing. Place a downward return on internal layer 2. A preview is not a collision test.
4. Save under a fresh name and reopen. Inspect both markers, the layer numbers and the 3D preview. In a separate approved offline session start normally on the copy, test both directions, then try a separate blocked copy. Never mutate a running world with /loadmap.

```text
author -> preview intent -> save a copy -> reopen -> test the actual landing
```

## A counter that cannot damage the world

Open Scripts > Text Source Script Tester. In a blank working copy enter `@script @setvar=lookout_visits,1 @setvar=lookout_visits,2`. Choose **Validate / Parse**, then **Run Test**. Look for two writes with final value 2. Try **Reset Test Context**. Without the @script marker the message is not a runnable script. Do not equate parser recognition with permission to change a live world. The Library and disposable context already exist. See the [tester card](../knowledge/modules/editor.md).

## When the extension is an item

S.A.M. is a different path. Give a new item a stable name such as `lookout:signal_chalk` (illustrative, not a shipped item). Register metadata with the catalog, obtain the active numeric mapping and use that mapping for play. Save the stable name, then check inventory and equipment after a reload with a changed registration order. Never assume slot numbers are permanent.

`definition -> stable name -> current catalog number -> live item -> saved identity`

For Lua and JavaScript control names and release rules see [SAM](../SAM_MODDING.md). Next: [views](views.md) · [contents](README.md)
