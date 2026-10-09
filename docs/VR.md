# OpenXR VR

Last verified against 7ee728300eb7451150fd12efc48e75b3342ddcc9 on 2026-10-09.

## Status and runtime requirement

VR is an implemented, Windows-only optional path. The build targets OpenXR
with XR_KHR_opengl_enable and a Win32 OpenGL context. It does not link
directly to SteamVR. A compatible OpenXR runtime must be installed and
selected by the user; SteamVR may be usable only when configured as that
OpenXR runtime. No headset or OpenXR runtime session was available during this
verification, so headset behavior is not certified.

Configure with -DAUTOMATIA_OPENXR=ON. CMake enables AUTOMATIA_OPENXR only for
the Windows game target when the official OpenXR loader is found. If the loader
is missing, CMake warns and the game remains a normal desktop build. The
editor does not receive the VR renderer.

Launch with --vr or -vr. VR is intended for a single local player without
desktop split-screen; ordinary desktop play remains the fallback when VR is
not active.

## Frame and camera pipeline

src/vr/openxr_backend.cpp owns the OpenXR instance, system, session, local
space, eye swapchains, OpenGL framebuffers, event state, mirror surface, and
shutdown sequence.

Each active frame:

1. Waits for and begins an OpenXR frame.
2. Locates the two eye views and preserves the recentered tracking origin.
3. Bounds live HMD translation to the configured two-foot room-scale safety
   radius while keeping calibrated height available for gameplay crouch.
4. Acquires and waits for each eye swapchain image.
5. Copies the ordinary camera into a temporary VR camera, applies the OpenXR
   eye pose/FOV and fixed IPD, and renders through the common
   glBeginCamera/glEndCamera path.
6. Renders local tracked hands and held items plus remote tracked hands where
   applicable.
7. Composites the captured UI surface into the eye target.
8. Copies a mirror image to the desktop framebuffer and submits both eyes.
9. Releases targets and restores ordinary camera state.

The common renderer treats an external VR target differently from the desktop
target for viewport inversion. Custom projection/view matrices are scoped to
the temporary camera, and desktop rendering does not retain them after the VR
frame returns.

## Input and interaction

vr_actions.cpp and vr_input.cpp translate controller profiles into semantic
Barony actions. Gameplay does not depend on a Quest/Index physical button
number. The action router tracks press ownership across world gameplay, the
tablet interface, and the wrist/radial hotbar. The owner of a press also owns
its release, preventing a held world action from clicking through into a menu.

Configurable behavior includes snap or smooth turning, head/controller/body
movement direction, dominant hand, mirrored hand actions, haptics, motion
melee/shield, spell-circle gestures, locomotion lock while the tablet is
visible, and face-button action mappings.

The right-stick wrist hotbar highlights with stick direction and requires an
explicit A/trigger confirmation; B cancels. Activation reuses the existing
desktop hotbar/equip/use/quick-cast path. A and empty-hand grips can drive the
existing world interaction target selection.

## UI and hands

The VR UI captures the ordinary transparent Frame surface once per frame and
places it on a finite tablet plane controlled by a right-hand ray/touch pose.
It is independent of the world camera and player entity. Status-effect scaling
and persistent-hotbar options are separate presentation settings.

Hands and held items are render-only. vr_hands.cpp draws bare hands or
first-person item models using tracked grip poses, per-hand controller
orientation, normalized voxel grip points, focal offsets, scale, and model-axis
corrections. Remote hand poses are quantized into a bounded 35-byte VRHP packet
and expire when stale; they do not change authoritative player inventory or
collision.

## Item and model tuning

vr_hand_items.json is the shipped item/model/category/default tuning file.
Resolution order is built-in defaults, JSON defaults, category, model, item,
then active interaction-profile overrides. Left/right fields override common
fields. grip_point is normalized inside voxel bounds and should be tuned before
large position offsets.

The Modding -> View Model workflow uses a normalized virtual model path and can
save vr/held_models.json inside the selected mod or export it elsewhere. Model
profiles use atomic write/read-back validation and reject absolute paths and
parent traversal. The current lookup chooses one highest-priority mounted
profile file; it does not merge several mounted mods' profile files.

## Verification and limitations

The current primary Windows build compiled the OpenXR path and passed the five
VR-specific deterministic tests (vr_ui_math, vr_controls, vr_gestures,
vr_item_pose, vr_model_profile) plus the rest of the 25 runnable CTest
targets. That verifies math, routing, gesture, pose, and profile behavior; it
does not verify an HMD frame, lens distortion, actual hand placement, audio
recovery, SteamVR startup, runtime shutdown, menu usability in a headset, or
two real networked players.

Known limitations are therefore:

- no current headset/runtime acceptance result;
- no certified hardware matrix beyond the OpenXR/OpenGL compile contract;
- VR multiplayer hand replication and projectile/weapon presentation need live
  client acceptance;
- the graphical Playable-Z runtime characterization is disabled by default on
  Windows and is not a VR test;
- item tuning remains model/content dependent, and profile-file mount priority
  can hide an earlier mod's profile.

## Source map

openxr_backend.* owns the session/frame lifecycle; vr_actions.* and vr_input.*
own semantic controller input; vr_hands.* owns render-only hands;
vr_item_pose.* and vr_model_profile.* own tuning/profile data; vr_ui.* owns
tablet and captured UI; vr_gestures.* owns gesture recognition; vr_network.*
owns remote hand packets; vr_model_viewer.* owns the model tuning viewer.
