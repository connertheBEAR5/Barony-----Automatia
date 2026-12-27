# 2. Two rooms, one address

A stack of drawing sheets is not a stack of playable rooms. One sheet may describe the obstacle in a room, another its ceiling. The editor shows a human layer number, while saved structural indices start at zero. A playable floor is the address used for walking and interaction. Local height is a third measurement. Raising a prop does not send it upstairs.

```text
Example: independent floor grids, same tile coordinates
              x=3        x=4        x=5        x=6
Floor 1       player --> torch ---------------- wall     stops here
                 | held Use at a linked endpoint
Floor 0       landing ------------------------- open     can pass
```

The sketch simplifies the actual route. In the [recorded pair](../HISTORY_INDEX.md), the player stopped near X=92 on the upper grid and passed X=171 on the base control. Both started at X=56. That difference tests which collision geometry the player received, not just whether a file opened.

## How the pieces meet

```text
Zed map -> loadMap -> loadPlayableZExtension -> grid and marker data
       -> assignActions -> choose floor -> prepare geometry -> behavior/spawn
       -> movement or stair request -> check landing -> update actor and view
```

A chunk is a labeled part of the map. FLOR carries a floor grid. EFLR assigns entities. ELYR records the original layer. FDRV records which grids come from shared layers. Without FDRV, a loaded independent grid is not reclassified by comparing tiles. An ordinary layer-zero marker can keep explicit membership. For higher authored markers the layer takes precedence. A stair sits on a boundary and starts one index below its layer, never below zero. For example, index 3 and delta +2 lead from floor 2 to 4. A valid number still needs an open, supported landing.

## Travel is more than moving a model

A transition checks support and obstacles before removing old light and updating floor membership. The spatial revision changes so consumers can recognize movement. Local z remains separate. A blocked destination should leave the traveler in place. Ladder endpoints can require held Use. Authored ramps have their own direction and smooth traversal checks.

A follower needs a route to a stair, permission to use it and a path onward. A graph is a set of possible connections. A route across it can be one-way. Reachability does not grant permission to hit through the ceiling. Tests must include an unreachable destination as well as a successful chase.

[Map code](../knowledge/modules/world.md) · [AI](../knowledge/modules/navigation.md) · [Next: create](creation.md) · [contents](README.md)
