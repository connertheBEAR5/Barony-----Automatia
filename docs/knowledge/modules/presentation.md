# Presentation | seeing and hearing a floor

`src/draw.cpp#getCameraPlayableFloor` selects the camera context. Inspect prepared visibility publication there and `src/light.cpp#lightmapForPlayableFloor`: base and structural floors use a common 3D volume, independent grids have additional buffers. The light system sizes them, not the caller. Do not cache references across map changes. `src/sam/framework/sam_world.cpp#SAMWorld::lightAt` reads shared slot zero or camera slot player+1. A small self-glow is not necessarily torch leakage.

With SOUND and this OpenAL build, `src/engine/audio/init_audio.cpp#initSoundEngine` through exitSoundEngine owns audio resources. `src/engine/audio/sound.cpp#sound_update` receives listener context via game event processing. Follow [VR](vr.md) for focus recovery, not map IO.

[Evidence](../../HISTORY_INDEX.md) includes selected numeric light controls. `tests/playable_z_runtime_characterization.cpp#testMapAmbienceLifecycleCharacterization` is not a speaker or GPU check. [Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) PZ-02, PERF-01, VR-01. Reviewed: a0ba6c5c6d6c0256
