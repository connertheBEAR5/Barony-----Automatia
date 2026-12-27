# VR | body, hands and display

Windows AUTOMATIA_OPENXR needs a loader and a live provider. `src/vr/openxr_backend.cpp#renderFrameInternal` handles rendering against runtime views. Check recoverAudioAfterXrFocus there for listener recovery. Treat pose availability as transient. Start at `src/vr/vr_item_pose.cpp#updateConfiguration` for held model offsets and `src/vr/vr_actions.cpp#radialSlot` for selection. `src/vr/vr_ui.cpp#persistentHotbarEnabled` controls presentation alongside wrist mode and status effects. Do not confuse the wheel with the persistent display.

`src/vr/vr_network.cpp#remoteState` concerns other players. Verify local hand-to-projectile alignment before diagnosing replication. `tests/vr_item_pose_tests.cpp` and `tests/vr_ui_math_tests.cpp` cover synthetic transforms, not comfort, torch occlusion or physical recovery. See [VR history](../../VR.md) and [roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) VR-01, MP-02. Reviewed: cca9e067783734ed
