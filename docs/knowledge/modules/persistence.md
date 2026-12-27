# Persistence | what survives a reload

Game state and authored maps are distinct. `src/automatia_world_save.cpp#captureWorldState` projects world data. For document validation start at `src/automatia_save.cpp#validatePersistentSpatialState`. writeAtomic validates, writes a temporary document and reloads it before replacement. load validates parsed input. Never test against personal saves. For map chunks use [world](world.md), not this writer.

Stable custom identities must survive changes in [runtime catalog](sam.md). Rebind references, do not serialize addresses. See `tests/playable_z_runtime_characterization.cpp#testSAMPersistentContainersAndMonsterEquipment` and [format boundaries](../../AUTOMATIA_FORMAT_COMPATIBILITY.md). Bounded round trips do not establish native replay. [Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) SAM-01, PZ-02. Reviewed: 5e17ea40f7be5452
