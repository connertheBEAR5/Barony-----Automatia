#pragma once

#if defined(AUTOMATIA_OPENXR)
#include <openxr/openxr.h>
#include "vr/vr_pose_replay.hpp"

class Entity;

namespace AutomatiaVR
{
// Creates semantic OpenXR actions owned explicitly by Barony's local VR
// player. Gameplay receives named Barony actions; the controllers are never
// exposed to SDL's local-player assignment system.
bool initializeTouchInput(XrInstance instance, XrSession session, XrSpace localSpace);
void updateTouchInput(
    XrSession session,
    XrSpace localSpace,
    XrTime displayTime,
    const XrPosef& trackingOrigin,
    const XrVector3f& visualPositionCorrection,
    bool trackingOriginValid,
    bool sessionFocused,
    bool loading,
    PoseSample* poseSample = nullptr,
	bool recordedPoseProvider = false,
	bool captureControllerAims = false);
// Destroy input spaces and the SDL bridge while the OpenXR session still
// exists. The action set itself is destroyed only after that session is gone.
void shutdownTouchInputSessionResources();
void shutdownTouchInput();

// A right-stick wheel confirmation is routed through drawStatus() so it uses
// exactly the same equip/use/quick-cast path as pressing a desktop number key.
bool consumeHotbarActivation(int& slot, bool& alternateUse);

enum class VrTurnMode
{
    Snap = 0,
    Smooth = 1
};

VrTurnMode turnMode();
void setTurnMode(VrTurnMode mode);
float snapTurnDegrees();
void setSnapTurnDegrees(float degrees);
float smoothTurnDegreesPerSecond();
void setSmoothTurnDegreesPerSecond(float degrees);
bool consumeSnapTurnRadians(float& radians);
float smoothTurnAxis();

enum class VrMovementDirection
{
    Head = 0,
    Controller = 1,
    Body = 2
};

VrMovementDirection movementDirection();
void setMovementDirection(VrMovementDirection direction);
bool getMovementYawOffsetRadians(float& radians);
// The gameplay body incorporates this HMD yaw once per simulation update.
// Rendering subtracts it before applying the latest OpenXR eye pose, so head
// rotation is never applied twice to the world.
void setAppliedBodyHeadYawRadians(float radians);
float appliedBodyHeadYawRadians();
bool dominantHandIsLeft();
void setDominantHandIsLeft(bool left);
bool mirroredHandActions();
void setMirroredHandActions(bool mirrored);
bool lockLocomotionWhileTablet();
void setLockLocomotionWhileTablet(bool locked);
bool hapticsEnabled();
void setHapticsEnabled(bool enabled);
bool motionMeleeEnabled();
void setMotionMeleeEnabled(bool enabled);
bool motionShieldEnabled();
void setMotionShieldEnabled(bool enabled);
bool spellCircleEnabled();
void setSpellCircleEnabled(bool enabled);

enum class VrFaceAction
{
    Interact = 0,
    InventoryBack = 1,
    Cast = 2,
    Context = 3
};
int faceButtonForAction(VrFaceAction action);
void setFaceButtonForAction(VrFaceAction action, int logicalButton);
const char* faceActionNameForPhysicalButton(int physicalButton);

struct TrackedHandPose
{
    XrPosef pose{};
    float trigger = 0.f;
    float grip = 0.f;
    bool valid = false;
};

// Latest grip-space poses, relative to the same recentered tracking origin as
// the HMD. These drive render-only VR hands and never alter network entities.
bool getTrackedHandPose(bool rightHand, TrackedHandPose& pose);
// OpenXR interaction-profile path currently active for this hand. Pose JSON
// can layer controller-specific grip corrections on top of shared defaults.
const char* currentInteractionProfile(bool rightHand);
// While a two-hand spell circle is being formed, held item models are replaced
// by bare hands. Immediately after recognition the hands briefly clear the
// casting line so they cannot cover the spell effect.
bool spellGestureActive();
bool spellGestureHandsSuppressed();

// A and empty-hand grips feed the existing Interact action. While held, this
// lets entityClicked() prefer an in-range target nearest the active hand.
bool worldHandInteractionActive();
::Entity* getWorldHandInteractionTarget(int player);

// Right-stick click opens the physical wrist hotbar. Stick direction only
// highlights; A or trigger explicitly confirms and B cancels.
bool getWristHotbarPose(XrPosef& pose, int& selectedSlot);
}
#endif
