# AI | reachability is not collision

For the game start at `src/actmonster.cpp#actMonster`. Follow `src/follower_vertical_navigation.cpp#generateCrossFloorPath` or `src/hostile_vertical_navigation.cpp#hostileTargetIsEligible` for policy. The active map supplies directed floor connections via `src/vertical_navigation.cpp#VerticalNavigationGraph::rebuild`. `src/cross_floor_path_runtime.cpp#generateCrossFloorPath` clears the output, rejects loading, foreign instances and mismatched actors, then adapts local path queries. It does not teleport the mover.

For stale walks inspect `src/paths.cpp#invalidatePlayableFloorPathMaps` and transitions in [world](world.md), not renderer visibility. Verify both directions and unreachable tiles with `tests/cross_floor_path_tests.cpp` and `tests/playable_z_runtime_characterization.cpp#testZ4DHostileVerticalNavigation`. Bounded routes do not prove every generated dungeon. [Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) PZ-02. Reviewed: 0b9114af44f91e43
