# Controls | movement to collision and illumination

In the game `src/input.cpp#Input::analog` exposes a named action. `src/actplayer.cpp#handlePlayerMovement` combines movement, state and equipment effects. actPlayer uses `src/collision.cpp#clipMove` for constrained motion. Equal x/y alone does not imply a hit: check entityInsideEntity's floor guard. See [world](world.md) for traversal, not ordinary walking.

`src/entity.cpp#Entity::transitionToPlayableFloor` checks tiles before removing owned light and changing floor. setPlayableFloor updates revision and tile membership. Behavior can recreate light next tick. `src/light.cpp#lightmapForPlayableFloor` supplies shared or isolated fields. `src/interface/drawstatus.cpp#drawStatusNew` is presentation, not authoritative movement. Inputs can also come from [SAM](sam.md) when enabled. Do not start with SDL internals.

`tests/player_movement_math_tests.cpp` covers math, not real devices. [Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) PZ-02 and VR-01 need live controls beyond [previous bounded movement](../../HISTORY_INDEX.md). Reviewed: 01327fda1a716c1b
