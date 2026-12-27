# Actors | who holds what

Map markers become behavior-bearing entities. `src/entity_shared.cpp#Entity::Entity` takes lists. Inspect `src/entity.cpp#Entity::setUID` for runtime identity and `src/entity_deletion.cpp` for game destruction, not `src/entity_editor.cpp`. Removing a list node can destroy its element. Do not retain a borrowed actor or assume every child node is another Entity. Recheck registration and child layout before propagating a floor.

`src/player.cpp#Player::Player` represents the slot, not the avatar. `src/stat.cpp#Stat::freePlayerEquipment` and `src/items.cpp#newItem` are starting points for inventory ownership. Item creation can target an inventory. Equipment and hotbar references must not create duplicate owners. Follow [persistence](persistence.md) only for save changes.

`tests/playable_z_runtime_characterization.cpp#testLocalElevationAndRuntimeSpawns` covers bounded spawns. `tests/automatia_entity_deletion_lifecycle_tests.cpp` is not fresh gameplay acceptance. [Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) PZ-02, MP-01. Reviewed: fa950685a687d0bd
