#include "vr/vr_input.hpp"

#if defined(AUTOMATIA_OPENXR)

#include "main.hpp"
#include "entity.hpp"
#include "items.hpp"
#include "player.hpp"
#include "interface/interface.hpp"
#include "vr/openxr_backend.hpp"
#include "vr/vr_actions.hpp"
#include "vr/vr_gestures.hpp"
#include "vr/vr_network.hpp"
#include "vr/vr_ui.hpp"
#include "vr/vr_ui_math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace AutomatiaVR
{
ConsoleVariable<int> cvarVrTurnMode("/vr_turn_mode", 0);
ConsoleVariable<float> cvarVrSnapTurnDegrees("/vr_snap_turn_degrees", 45.f);
ConsoleVariable<float> cvarVrSmoothTurnDegreesPerSecond("/vr_smooth_turn_degrees_per_second", 120.f);
ConsoleVariable<int> cvarVrMovementDirection("/vr_movement_direction", 0);
ConsoleVariable<bool> cvarVrDominantHandLeft("/vr_dominant_hand_left", false);
ConsoleVariable<bool> cvarVrMirrorHandActions("/vr_mirror_hand_actions", false);
ConsoleVariable<bool> cvarVrLockTabletLocomotion("/vr_lock_tablet_locomotion", false);
ConsoleVariable<bool> cvarVrHapticsEnabled("/vr_haptics_enabled", true);
ConsoleVariable<bool> cvarVrMotionMelee("/vr_motion_melee", true);
ConsoleVariable<bool> cvarVrMotionShield("/vr_motion_shield", true);
ConsoleVariable<bool> cvarVrSpellCircle("/vr_spell_circle", true);
ConsoleVariable<int> cvarVrFaceAAction("/vr_face_a_action", static_cast<int>(VrFaceAction::Interact));
ConsoleVariable<int> cvarVrFaceBAction("/vr_face_b_action", static_cast<int>(VrFaceAction::InventoryBack));
ConsoleVariable<int> cvarVrFaceXAction("/vr_face_x_action", static_cast<int>(VrFaceAction::Cast));
ConsoleVariable<int> cvarVrFaceYAction("/vr_face_y_action", static_cast<int>(VrFaceAction::Context));

namespace
{
struct TouchInputState
{
    XrInstance instance = XR_NULL_HANDLE;
    XrActionSet actionSet = XR_NULL_HANDLE;
    XrAction leftThumbstick = XR_NULL_HANDLE;
    XrAction rightThumbstick = XR_NULL_HANDLE;
    XrAction leftTrigger = XR_NULL_HANDLE;
    XrAction rightTrigger = XR_NULL_HANDLE;
    XrAction leftSqueeze = XR_NULL_HANDLE;
    XrAction rightSqueeze = XR_NULL_HANDLE;
    XrAction leftX = XR_NULL_HANDLE;
    XrAction leftY = XR_NULL_HANDLE;
    XrAction leftMenu = XR_NULL_HANDLE;
    XrAction leftStickClick = XR_NULL_HANDLE;
    XrAction rightA = XR_NULL_HANDLE;
    XrAction rightB = XR_NULL_HANDLE;
    XrAction rightStickClick = XR_NULL_HANDLE;
    XrAction leftAim = XR_NULL_HANDLE;
    XrAction rightAim = XR_NULL_HANDLE;
    XrAction leftGripPose = XR_NULL_HANDLE;
    XrAction rightGripPose = XR_NULL_HANDLE;
    XrAction leftHaptic = XR_NULL_HANDLE;
    XrAction rightHaptic = XR_NULL_HANDLE;
    XrSpace rightAimSpace = XR_NULL_HANDLE;
    XrSpace leftAimSpace = XR_NULL_HANDLE;
    XrSpace leftGripSpace = XR_NULL_HANDLE;
    XrSpace rightGripSpace = XR_NULL_HANDLE;
    XrPath leftHand = XR_NULL_PATH;
    XrPath rightHand = XR_NULL_PATH;
    bool initialized = false;
    bool pointerLeftPressed = false;
    bool pointerRightPressed = false;
    bool pointerVisible = false;
    int pointerX = 0;
    int pointerY = 0;
    bool directTouchPressed = false;
    TrackedHandPose trackedHands[2]{};
    VrActionRouter actionRouter{};
    VrRoutedInputFrame routedInput{};
    XrPosef wristHotbarAnchor{};
    bool wristHotbarOpen = false;
    bool wristHotbarPoseValid = false;
    int wristHotbarSelection = -1;
    int tabletPulseFrames = 0;
    int inventoryClosePulseFrames = 0;
    int menuStartPulseFrames = 0;
    int pausePulseFrames = 0;
    int motionAttackPulseFrames = 0;
    int motionCastPulseFrames = 0;
    int spellVisualSuppressionFrames = 0;
    bool spellCircleActive = false;
    bool motionShieldRaised = false;
    Gestures::Recognizer gestureRecognizer{};
    XrVector3f visualPositionCorrection{};
    int hotbarActivation = -1;
    bool hotbarActivationAlternate = false;
    bool worldHandInteraction = false;
    int worldInteractionHand = 1;
    float appliedBodyHeadYaw = 0.f;
    bool snapTurnArmed = true;
    float pendingSnapTurnRadians = 0.f;
    float smoothTurnAxis = 0.f;
    std::uint32_t interactionProfilePollFrames = 0;
    VrInputContext loggedContext = VrInputContext::Unavailable;
    XrPath loggedLeftInteractionProfile = XR_NULL_PATH;
    XrPath loggedRightInteractionProfile = XR_NULL_PATH;
    std::string interactionProfiles[2]{};
};

TouchInputState state;

int faceActionForLogicalButton(int button)
{
    switch (button)
    {
        case 0: return std::max(0, std::min(3, *cvarVrFaceAAction));
        case 1: return std::max(0, std::min(3, *cvarVrFaceBAction));
        case 2: return std::max(0, std::min(3, *cvarVrFaceXAction));
        default: return std::max(0, std::min(3, *cvarVrFaceYAction));
    }
}

void setLogicalButtonAction(int button, int action)
{
    switch (button)
    {
        case 0: *cvarVrFaceAAction = action; break;
        case 1: *cvarVrFaceBAction = action; break;
        case 2: *cvarVrFaceXAction = action; break;
        default: *cvarVrFaceYAction = action; break;
    }
}

bool xrOk(XrResult result, const char* operation)
{
    if (XR_SUCCEEDED(result)) return true;
    printlog("[AUTOMATIA VR] Touch input %s failed with XrResult %d", operation, static_cast<int>(result));
    return false;
}

XrPosef identityPose()
{
    XrPosef pose{};
    pose.orientation.w = 1.f;
    return pose;
}

XrPosef relativePose(const XrPosef& origin, const XrPosef& pose)
{
    const XrQuaternionf inverseOrigin = UiMath::inverse(origin.orientation);
    XrPosef result{};
    result.orientation = {
        inverseOrigin.w * pose.orientation.x + inverseOrigin.x * pose.orientation.w
            + inverseOrigin.y * pose.orientation.z - inverseOrigin.z * pose.orientation.y,
        inverseOrigin.w * pose.orientation.y - inverseOrigin.x * pose.orientation.z
            + inverseOrigin.y * pose.orientation.w + inverseOrigin.z * pose.orientation.x,
        inverseOrigin.w * pose.orientation.z + inverseOrigin.x * pose.orientation.y
            - inverseOrigin.y * pose.orientation.x + inverseOrigin.z * pose.orientation.w,
        inverseOrigin.w * pose.orientation.w - inverseOrigin.x * pose.orientation.x
            - inverseOrigin.y * pose.orientation.y - inverseOrigin.z * pose.orientation.z
    };
    const XrVector3f delta{
        pose.position.x - origin.position.x,
        pose.position.y - origin.position.y,
        pose.position.z - origin.position.z
    };
    result.position = UiMath::rotate(inverseOrigin, delta);
    return result;
}

bool createAction(XrActionSet actionSet, XrPath hand, const char* name,
    const char* localizedName, XrActionType type, XrAction& output)
{
    XrActionCreateInfo info{ XR_TYPE_ACTION_CREATE_INFO };
    std::strncpy(info.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
    std::strncpy(info.localizedActionName, localizedName, XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
    info.actionType = type;
    info.countSubactionPaths = 1;
    info.subactionPaths = &hand;
    return xrOk(xrCreateAction(actionSet, &info, &output), name);
}

bool path(XrInstance instance, const char* text, XrPath& output)
{
    return xrOk(xrStringToPath(instance, text, &output), text);
}

bool suggestTouchBindings(XrInstance instance)
{
    XrPath profile = XR_NULL_PATH;
    if (!path(instance, "/interaction_profiles/oculus/touch_controller", profile)) return false;
    auto bindingPath = [instance](XrAction action, const char* text, XrActionSuggestedBinding& binding) {
        binding.action = action;
        return path(instance, text, binding.binding);
    };
    // Quest's three-lines button is reserved by SteamVR/Steam Link. Barony's
    // pause action is the explicit Y+B chord and must not bind that button.
    XrActionSuggestedBinding bindings[18]{};
    bool resolved =
        bindingPath(state.leftThumbstick, "/user/hand/left/input/thumbstick", bindings[0])
        && bindingPath(state.rightThumbstick, "/user/hand/right/input/thumbstick", bindings[1])
        && bindingPath(state.leftTrigger, "/user/hand/left/input/trigger/value", bindings[2])
        && bindingPath(state.rightTrigger, "/user/hand/right/input/trigger/value", bindings[3])
        && bindingPath(state.leftSqueeze, "/user/hand/left/input/squeeze/value", bindings[4])
        && bindingPath(state.rightSqueeze, "/user/hand/right/input/squeeze/value", bindings[5])
        && bindingPath(state.leftX, "/user/hand/left/input/x/click", bindings[6])
        && bindingPath(state.leftY, "/user/hand/left/input/y/click", bindings[7])
        && bindingPath(state.leftStickClick, "/user/hand/left/input/thumbstick/click", bindings[8])
        && bindingPath(state.rightA, "/user/hand/right/input/a/click", bindings[9])
        && bindingPath(state.rightB, "/user/hand/right/input/b/click", bindings[10])
        && bindingPath(state.rightStickClick, "/user/hand/right/input/thumbstick/click", bindings[11])
        && bindingPath(state.leftAim, "/user/hand/left/input/aim/pose", bindings[12])
        && bindingPath(state.rightAim, "/user/hand/right/input/aim/pose", bindings[13])
        && bindingPath(state.leftGripPose, "/user/hand/left/input/grip/pose", bindings[14])
        && bindingPath(state.rightGripPose, "/user/hand/right/input/grip/pose", bindings[15])
        && bindingPath(state.leftHaptic, "/user/hand/left/output/haptic", bindings[16])
        && bindingPath(state.rightHaptic, "/user/hand/right/output/haptic", bindings[17]);
    if (!resolved) return false;
    XrInteractionProfileSuggestedBinding suggested{ XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING };
    suggested.interactionProfile = profile;
    suggested.suggestedBindings = bindings;
    suggested.countSuggestedBindings = static_cast<std::uint32_t>(std::size(bindings));
    return xrOk(xrSuggestInteractionProfileBindings(instance, &suggested), "xrSuggestInteractionProfileBindings(Oculus Touch)");
}

bool suggestIndexBindings(XrInstance instance)
{
    XrPath profile = XR_NULL_PATH;
    if (!path(instance, "/interaction_profiles/valve/index_controller", profile)) return false;
    auto bindingPath = [instance](XrAction action, const char* text, XrActionSuggestedBinding& binding) {
        binding.action = action;
        return path(instance, text, binding.binding);
    };
    XrActionSuggestedBinding bindings[19]{};
    bool resolved =
        bindingPath(state.leftThumbstick, "/user/hand/left/input/thumbstick", bindings[0])
        && bindingPath(state.rightThumbstick, "/user/hand/right/input/thumbstick", bindings[1])
        && bindingPath(state.leftTrigger, "/user/hand/left/input/trigger/value", bindings[2])
        && bindingPath(state.rightTrigger, "/user/hand/right/input/trigger/value", bindings[3])
        && bindingPath(state.leftSqueeze, "/user/hand/left/input/squeeze/value", bindings[4])
        && bindingPath(state.rightSqueeze, "/user/hand/right/input/squeeze/value", bindings[5])
        && bindingPath(state.leftX, "/user/hand/left/input/a/click", bindings[6])
        && bindingPath(state.leftY, "/user/hand/left/input/b/click", bindings[7])
        // Index has no application menu button. Pressing the left trackpad is
        // the non-system tablet fallback; the SteamVR system button remains reserved.
        && bindingPath(state.leftMenu, "/user/hand/left/input/trackpad/force", bindings[8])
        && bindingPath(state.leftStickClick, "/user/hand/left/input/thumbstick/click", bindings[9])
        && bindingPath(state.rightA, "/user/hand/right/input/a/click", bindings[10])
        && bindingPath(state.rightB, "/user/hand/right/input/b/click", bindings[11])
        && bindingPath(state.rightStickClick, "/user/hand/right/input/thumbstick/click", bindings[12])
        && bindingPath(state.leftAim, "/user/hand/left/input/aim/pose", bindings[13])
        && bindingPath(state.rightAim, "/user/hand/right/input/aim/pose", bindings[14])
        && bindingPath(state.leftGripPose, "/user/hand/left/input/grip/pose", bindings[15])
        && bindingPath(state.rightGripPose, "/user/hand/right/input/grip/pose", bindings[16])
        && bindingPath(state.leftHaptic, "/user/hand/left/output/haptic", bindings[17])
        && bindingPath(state.rightHaptic, "/user/hand/right/output/haptic", bindings[18]);
    if (!resolved) return false;
    XrInteractionProfileSuggestedBinding suggested{ XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING };
    suggested.interactionProfile = profile;
    suggested.suggestedBindings = bindings;
    suggested.countSuggestedBindings = static_cast<std::uint32_t>(std::size(bindings));
    return xrOk(xrSuggestInteractionProfileBindings(instance, &suggested),
        "xrSuggestInteractionProfileBindings(Valve Index)");
}

bool suggestSimpleControllerBindings(XrInstance instance)
{
    XrPath profile = XR_NULL_PATH;
    if (!path(instance, "/interaction_profiles/khr/simple_controller", profile)) return false;
    auto bindingPath = [instance](XrAction action, const char* text, XrActionSuggestedBinding& binding) {
        binding.action = action;
        return path(instance, text, binding.binding);
    };
    // The standard simple-controller profile has no locomotion axes or face
    // buttons. It is a safe degraded fallback for pointing, primary action,
    // opening the tablet, tracked hands and haptics; it never invents chords.
    XrActionSuggestedBinding bindings[9]{};
    bool resolved =
        bindingPath(state.leftTrigger, "/user/hand/left/input/select/click", bindings[0])
        && bindingPath(state.rightTrigger, "/user/hand/right/input/select/click", bindings[1])
        && bindingPath(state.leftMenu, "/user/hand/left/input/menu/click", bindings[2])
        && bindingPath(state.leftAim, "/user/hand/left/input/aim/pose", bindings[3])
        && bindingPath(state.rightAim, "/user/hand/right/input/aim/pose", bindings[4])
        && bindingPath(state.leftGripPose, "/user/hand/left/input/grip/pose", bindings[5])
        && bindingPath(state.rightGripPose, "/user/hand/right/input/grip/pose", bindings[6])
        && bindingPath(state.leftHaptic, "/user/hand/left/output/haptic", bindings[7])
        && bindingPath(state.rightHaptic, "/user/hand/right/output/haptic", bindings[8]);
    if (!resolved) return false;
    XrInteractionProfileSuggestedBinding suggested{ XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING };
    suggested.interactionProfile = profile;
    suggested.suggestedBindings = bindings;
    suggested.countSuggestedBindings = static_cast<std::uint32_t>(std::size(bindings));
    return xrOk(xrSuggestInteractionProfileBindings(instance, &suggested),
        "xrSuggestInteractionProfileBindings(KHR simple controller)");
}

void logInteractionProfile(XrInstance instance, XrSession session, XrPath hand,
    XrPath& loggedProfile, std::string& activeProfile, const char* label)
{
    XrInteractionProfileState profileState{ XR_TYPE_INTERACTION_PROFILE_STATE };
    const XrResult result = xrGetCurrentInteractionProfile(session, hand, &profileState);
    if (XR_FAILED(result) || profileState.interactionProfile == loggedProfile) return;
    loggedProfile = profileState.interactionProfile;
    if (loggedProfile == XR_NULL_PATH)
    {
        activeProfile.clear();
        printlog("[AUTOMATIA VR INPUT] %s controller interaction profile is inactive.", label);
        return;
    }
    std::uint32_t count = 0;
    if (XR_FAILED(xrPathToString(instance, loggedProfile, 0, &count, nullptr)) || count == 0) return;
    std::vector<char> name(count, '\0');
    if (XR_SUCCEEDED(xrPathToString(instance, loggedProfile, count, &count, name.data())))
    {
        activeProfile = name.data();
        printlog("[AUTOMATIA VR INPUT] %s controller interaction profile: %s", label, name.data());
    }
}

void pushMouseButton(Uint8 button, bool pressed, int x = 0, int y = 0)
{
    SDL_Event event{};
    event.type = pressed ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.type = event.type;
    event.button.button = button;
    event.button.state = pressed ? SDL_PRESSED : SDL_RELEASED;
    event.button.x = x;
    event.button.y = y;
    SDL_PushEvent(&event);
}

void releasePointer()
{
    // Preserve the last valid tablet coordinate. Releasing at (0,0) could
    // turn a lost tracking ray into an unintended inventory drag/drop.
    if (state.pointerLeftPressed)
        pushMouseButton(SDL_BUTTON_LEFT, false, state.pointerX, state.pointerY);
    if (state.pointerRightPressed)
        pushMouseButton(SDL_BUTTON_RIGHT, false, state.pointerX, state.pointerY);
    state.pointerLeftPressed = false;
    state.pointerRightPressed = false;
    state.directTouchPressed = false;
}

void hidePointer()
{
    releasePointer();
    if (state.pointerVisible)
    {
        inputs.getVirtualMouse(clientnum)->draw_cursor = false;
        state.pointerVisible = false;
    }
}

float floatAction(XrSession session, XrAction action, XrPath hand)
{
    XrActionStateGetInfo info{ XR_TYPE_ACTION_STATE_GET_INFO };
    info.action = action;
    info.subactionPath = hand;
    XrActionStateFloat value{ XR_TYPE_ACTION_STATE_FLOAT };
    return xrOk(xrGetActionStateFloat(session, &info, &value), "xrGetActionStateFloat") && value.isActive
        ? std::max(0.f, std::min(1.f, value.currentState)) : 0.f;
}

bool booleanAction(XrSession session, XrAction action, XrPath hand)
{
    XrActionStateGetInfo info{ XR_TYPE_ACTION_STATE_GET_INFO };
    info.action = action;
    info.subactionPath = hand;
    XrActionStateBoolean value{ XR_TYPE_ACTION_STATE_BOOLEAN };
    return xrOk(xrGetActionStateBoolean(session, &info, &value), "xrGetActionStateBoolean")
        && value.isActive && value.currentState;
}

void pulseHaptic(XrSession session, XrAction action, XrPath hand,
    XrDuration duration, float amplitude)
{
    if (!*cvarVrHapticsEnabled || action == XR_NULL_HANDLE || session == XR_NULL_HANDLE) return;
    XrHapticActionInfo info{ XR_TYPE_HAPTIC_ACTION_INFO };
    info.action = action;
    info.subactionPath = hand;
    XrHapticVibration vibration{ XR_TYPE_HAPTIC_VIBRATION };
    vibration.duration = duration;
    vibration.frequency = XR_FREQUENCY_UNSPECIFIED;
    vibration.amplitude = std::max(0.f, std::min(1.f, amplitude));
    const XrResult result = xrApplyHapticFeedback(
        session, &info, reinterpret_cast<const XrHapticBaseHeader*>(&vibration));
    if (XR_FAILED(result))
    {
        printlog("[AUTOMATIA VR INPUT] Haptic feedback failed with XrResult %d",
            static_cast<int>(result));
    }
}

XrVector2f vectorAction(XrSession session, XrAction action, XrPath hand)
{
    XrActionStateGetInfo info{ XR_TYPE_ACTION_STATE_GET_INFO };
    info.action = action;
    info.subactionPath = hand;
    XrActionStateVector2f value{ XR_TYPE_ACTION_STATE_VECTOR2F };
    return xrOk(xrGetActionStateVector2f(session, &info, &value), "xrGetActionStateVector2f") && value.isActive
        ? value.currentState : XrVector2f{};
}

bool actionPose(XrSession session, XrAction action, XrPath hand, XrSpace actionSpace,
    XrSpace localSpace, XrTime displayTime, const XrPosef& trackingOrigin,
    const char* label, XrPosef& output, const bool applyVisualCorrection = true)
{
    XrActionStateGetInfo getInfo{ XR_TYPE_ACTION_STATE_GET_INFO };
    getInfo.action = action;
    getInfo.subactionPath = hand;
    XrActionStatePose aimState{ XR_TYPE_ACTION_STATE_POSE };
    if (!xrOk(xrGetActionStatePose(session, &getInfo, &aimState), label) || !aimState.isActive)
    {
        return false;
    }
    XrSpaceLocation location{ XR_TYPE_SPACE_LOCATION };
    if (!xrOk(xrLocateSpace(actionSpace, localSpace, displayTime, &location), label))
    {
        return false;
    }
    constexpr XrSpaceLocationFlags required = XR_SPACE_LOCATION_POSITION_VALID_BIT
        | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    if ((location.locationFlags & required) != required) return false;
    output = relativePose(trackingOrigin, location.pose);
	if (applyVisualCorrection)
	{
		output.position.x += state.visualPositionCorrection.x;
		output.position.y += state.visualPositionCorrection.y;
		output.position.z += state.visualPositionCorrection.z;
	}
    return true;
}

TrackedPose applicationPose(const XrPosef& pose, const bool valid)
{
	TrackedPose result;
	result.valid = valid;
	result.position = { pose.position.x, pose.position.y, pose.position.z };
	result.orientation = {
		pose.orientation.x, pose.orientation.y,
		pose.orientation.z, pose.orientation.w };
	return result;
}

XrPosef runtimePose(const TrackedPose& pose)
{
	XrPosef result{};
	result.orientation.w = 1.f;
	result.position = XrVector3f{
		pose.position.x, pose.position.y, pose.position.z };
	result.orientation = XrQuaternionf{
		pose.orientation.x, pose.orientation.y,
		pose.orientation.z, pose.orientation.w };
	return result;
}

void applyVisualCorrection(XrPosef& pose)
{
	pose.position.x += state.visualPositionCorrection.x;
	pose.position.y += state.visualPositionCorrection.y;
	pose.position.z += state.visualPositionCorrection.z;
}

bool rightAimPose(XrSession session, XrSpace localSpace, XrTime displayTime,
    const XrPosef& trackingOrigin, XrPosef& output, const bool applyCorrection = true)
{
    return actionPose(session, state.rightAim, state.rightHand, state.rightAimSpace,
        localSpace, displayTime, trackingOrigin, "xrLocateSpace(right aim)", output,
        applyCorrection);
}

bool leftAimPose(XrSession session, XrSpace localSpace, XrTime displayTime,
    const XrPosef& trackingOrigin, XrPosef& output, const bool applyCorrection = true)
{
    return actionPose(session, state.leftAim, state.leftHand, state.leftAimSpace,
        localSpace, displayTime, trackingOrigin, "xrLocateSpace(left aim)", output,
        applyCorrection);
}

bool rightGripPose(XrSession session, XrSpace localSpace, XrTime displayTime,
    const XrPosef& trackingOrigin, XrPosef& output, const bool applyCorrection = true)
{
    return actionPose(session, state.rightGripPose, state.rightHand, state.rightGripSpace,
        localSpace, displayTime, trackingOrigin, "xrLocateSpace(right grip)", output,
        applyCorrection);
}

bool leftGripPose(XrSession session, XrSpace localSpace, XrTime displayTime,
    const XrPosef& trackingOrigin, XrPosef& output, const bool applyCorrection = true)
{
    return actionPose(session, state.leftGripPose, state.leftHand, state.leftGripSpace,
        localSpace, displayTime, trackingOrigin, "xrLocateSpace(left grip)", output,
        applyCorrection);
}

void updateTabletPointer(XrSession session, XrSpace localSpace, XrTime displayTime,
    const XrPosef& trackingOrigin, bool originValid, bool contextClick, bool primaryClick,
    PoseSample* poseSample, const bool recordedPoseProvider,
    const XrPosef* capturedLeftAim, const bool capturedLeftAimValid,
    const XrPosef* capturedRightAim, const bool capturedRightAimValid)
{
    // A visible tablet is always pointable. Requiring the grip button made it
    // impossible to comfortably drag inventory items while aiming and using
    // the trigger; trigger-down/up now naturally maps to mouse drag.
    const bool wantsPointer = originValid && isTabletInterfaceVisible();
    if (!wantsPointer)
    {
        hidePointer();
        return;
    }

    XrVector2f uv{};
    float directTouchDistance = 0.f;
    const int pointerHand = dominantHandIsLeft() ? 0 : 1;
    const bool directTouch = state.trackedHands[pointerHand].valid
        && touchInterface(state.trackedHands[pointerHand].pose, uv, directTouchDistance);
    if (!directTouch)
    {
        XrPosef rayPose{};
        bool aimValid = false;
        bool usedCapturedAim = false;
        if (recordedPoseProvider && poseSample != nullptr)
        {
            const TrackedPose& recordedAim = pointerHand == 0
                ? poseSample->left.aim : poseSample->right.aim;
            aimValid = recordedAim.valid;
            if (aimValid)
            {
                rayPose = runtimePose(recordedAim);
                applyVisualCorrection(rayPose);
            }
        }
        else
        {
            if (pointerHand == 0 && capturedLeftAim != nullptr)
            {
                aimValid = capturedLeftAimValid;
                usedCapturedAim = true;
                if (aimValid) rayPose = *capturedLeftAim;
            }
            else if (pointerHand == 1 && capturedRightAim != nullptr)
            {
                aimValid = capturedRightAimValid;
                usedCapturedAim = true;
                if (aimValid) rayPose = *capturedRightAim;
            }
            else
            {
                aimValid = pointerHand == 0
                    ? leftAimPose(session, localSpace, displayTime, trackingOrigin, rayPose, false)
                    : rightAimPose(session, localSpace, displayTime, trackingOrigin, rayPose, false);
            }
            if (aimValid && poseSample != nullptr && !usedCapturedAim)
            {
                if (pointerHand == 0)
					poseSample->left.aim = applicationPose(rayPose, true);
				else
					poseSample->right.aim = applicationPose(rayPose, true);
                applyVisualCorrection(rayPose);
            }
        }
        if (!aimValid)
        {
            hidePointer();
            return;
        }
        if (!pointInterface(rayPose, uv))
        {
            // A ray that sweeps off the tablet during a far-pointer drag
            // keeps the original UI press until the trigger is released.
            // It must neither click through into the world nor release at a
            // fabricated screen corner.
            if (state.pointerLeftPressed && !state.directTouchPressed && primaryClick)
            {
                return;
            }
            hidePointer();
            return;
        }
    }

    const int x = static_cast<int>(std::lround(std::max(0.f, std::min(1.f, uv.x)) * xres));
    const int y = static_cast<int>(std::lround(std::max(0.f, std::min(1.f, uv.y)) * yres));
    auto* virtualMouse = inputs.getVirtualMouse(clientnum);
    const bool pointerMoved = !state.pointerVisible
        || x != state.pointerX || y != state.pointerY;
    state.pointerX = x;
    state.pointerY = y;
    if (pointerMoved)
    {
        inputs.warpMouse(clientnum, x, y,
            Inputs::SET_MOUSE | Inputs::SET_CONTROLLER | Inputs::UNSET_RELATIVE_MOUSE);
    }
    virtualMouse->draw_cursor = true;
    // Touch rays intentionally use Barony's mature mouse inventory behavior:
    // trigger can hold and drag, and Y/context opens the normal right-click menu.
    // Keeping this false also prevents controller focus/glyphs from fighting
    // the pointer while a tablet is open.
    virtualMouse->lastMovementFromController = false;
    state.pointerVisible = true;

    const bool wasDirectTouchPressed = state.directTouchPressed;
    state.directTouchPressed = directTouch
        && (wasDirectTouchPressed ? directTouchDistance < .018f : directTouchDistance < -.008f);
    if (state.directTouchPressed && !wasDirectTouchPressed)
    {
        pulseHaptic(session, pointerHand == 0 ? state.leftHaptic : state.rightHaptic,
            pointerHand == 0 ? state.leftHand : state.rightHand,
            static_cast<XrDuration>(20) * 1000000, .22f);
    }
    // Near the tablet, poke depth owns selection and the distant ray/trigger
    // path is suppressed. Outside that shell the trigger retains ordinary
    // mouse down/up semantics, including inventory drag and drop.
    const bool leftClick = directTouch ? state.directTouchPressed : primaryClick;
    if (leftClick != state.pointerLeftPressed)
    {
        pushMouseButton(SDL_BUTTON_LEFT, leftClick, x, y);
        state.pointerLeftPressed = leftClick;
    }
    const bool rightClick = contextClick;
    if (rightClick != state.pointerRightPressed)
    {
        pushMouseButton(SDL_BUTTON_RIGHT, rightClick, x, y);
        state.pointerRightPressed = rightClick;
    }
}

}

bool initializeTouchInput(XrInstance instance, XrSession session, XrSpace localSpace)
{
    if (state.initialized) return true;
    state.instance = instance;
    if (!path(instance, "/user/hand/left", state.leftHand)
        || !path(instance, "/user/hand/right", state.rightHand)) return false;

    XrActionSetCreateInfo setInfo{ XR_TYPE_ACTION_SET_CREATE_INFO };
    std::strncpy(setInfo.actionSetName, "barony_vr", XR_MAX_ACTION_SET_NAME_SIZE - 1);
    std::strncpy(setInfo.localizedActionSetName, "Barony VR Semantic Controls", XR_MAX_LOCALIZED_ACTION_SET_NAME_SIZE - 1);
    if (!xrOk(xrCreateActionSet(instance, &setInfo, &state.actionSet), "xrCreateActionSet"))
    {
        shutdownTouchInput();
        return false;
    }
    const bool actionsCreated =
        createAction(state.actionSet, state.leftHand, "vr_move", "VR Move", XR_ACTION_TYPE_VECTOR2F_INPUT, state.leftThumbstick)
        && createAction(state.actionSet, state.rightHand, "vr_turn_hotbar", "VR Turn and Hotbar", XR_ACTION_TYPE_VECTOR2F_INPUT, state.rightThumbstick)
        && createAction(state.actionSet, state.leftHand, "vr_defend", "VR Defend", XR_ACTION_TYPE_FLOAT_INPUT, state.leftTrigger)
        && createAction(state.actionSet, state.rightHand, "vr_primary", "VR Primary Action", XR_ACTION_TYPE_FLOAT_INPUT, state.rightTrigger)
        && createAction(state.actionSet, state.leftHand, "vr_left_grip", "VR Left Grip", XR_ACTION_TYPE_FLOAT_INPUT, state.leftSqueeze)
        && createAction(state.actionSet, state.rightHand, "vr_right_grip", "VR Right Grip", XR_ACTION_TYPE_FLOAT_INPUT, state.rightSqueeze)
        && createAction(state.actionSet, state.leftHand, "vr_cast", "VR Cast", XR_ACTION_TYPE_BOOLEAN_INPUT, state.leftX)
        && createAction(state.actionSet, state.leftHand, "vr_context", "VR Context", XR_ACTION_TYPE_BOOLEAN_INPUT, state.leftY)
        && createAction(state.actionSet, state.leftHand, "vr_tablet", "VR Tablet", XR_ACTION_TYPE_BOOLEAN_INPUT, state.leftMenu)
        && createAction(state.actionSet, state.leftHand, "vr_callout", "VR Callout", XR_ACTION_TYPE_BOOLEAN_INPUT, state.leftStickClick)
        && createAction(state.actionSet, state.rightHand, "vr_interact", "VR Interact", XR_ACTION_TYPE_BOOLEAN_INPUT, state.rightA)
        && createAction(state.actionSet, state.rightHand, "vr_cancel", "VR Back and Cancel", XR_ACTION_TYPE_BOOLEAN_INPUT, state.rightB)
        && createAction(state.actionSet, state.rightHand, "vr_hotbar_menu", "VR Hotbar Menu", XR_ACTION_TYPE_BOOLEAN_INPUT, state.rightStickClick)
        && createAction(state.actionSet, state.leftHand, "vr_left_aim", "VR Left Aim Pose", XR_ACTION_TYPE_POSE_INPUT, state.leftAim)
        && createAction(state.actionSet, state.rightHand, "vr_right_aim", "VR Right Aim Pose", XR_ACTION_TYPE_POSE_INPUT, state.rightAim)
        && createAction(state.actionSet, state.leftHand, "vr_left_pose", "VR Left Grip Pose", XR_ACTION_TYPE_POSE_INPUT, state.leftGripPose)
        && createAction(state.actionSet, state.rightHand, "vr_right_pose", "VR Right Grip Pose", XR_ACTION_TYPE_POSE_INPUT, state.rightGripPose)
        && createAction(state.actionSet, state.leftHand, "vr_left_haptic", "VR Left Haptic", XR_ACTION_TYPE_VIBRATION_OUTPUT, state.leftHaptic)
        && createAction(state.actionSet, state.rightHand, "vr_right_haptic", "VR Right Haptic", XR_ACTION_TYPE_VIBRATION_OUTPUT, state.rightHaptic);
    if (!actionsCreated || !suggestTouchBindings(instance))
    {
        shutdownTouchInput();
        return false;
    }
    // These standard profiles are optional fallbacks. Quest Touch through
    // SteamVR remains the required/default layout; a runtime refusing an
    // unused optional profile must not prevent Quest startup.
    if (!suggestIndexBindings(instance))
    {
        printlog("[AUTOMATIA VR INPUT] Valve Index suggested bindings were not accepted; continuing with Quest Touch bindings.");
    }
    if (!suggestSimpleControllerBindings(instance))
    {
        printlog("[AUTOMATIA VR INPUT] KHR simple-controller fallback was not accepted; continuing with Quest Touch bindings.");
    }
    XrActionSpaceCreateInfo leftAimSpaceInfo{ XR_TYPE_ACTION_SPACE_CREATE_INFO };
    leftAimSpaceInfo.action = state.leftAim;
    leftAimSpaceInfo.subactionPath = state.leftHand;
    leftAimSpaceInfo.poseInActionSpace = identityPose();
    if (!xrOk(xrCreateActionSpace(session, &leftAimSpaceInfo, &state.leftAimSpace), "xrCreateActionSpace(left aim)"))
    {
        shutdownTouchInput();
        return false;
    }
    XrActionSpaceCreateInfo aimSpaceInfo{ XR_TYPE_ACTION_SPACE_CREATE_INFO };
    aimSpaceInfo.action = state.rightAim;
    aimSpaceInfo.subactionPath = state.rightHand;
    aimSpaceInfo.poseInActionSpace = identityPose();
    if (!xrOk(xrCreateActionSpace(session, &aimSpaceInfo, &state.rightAimSpace), "xrCreateActionSpace(right aim)"))
    {
        shutdownTouchInput();
        return false;
    }
    XrActionSpaceCreateInfo leftGripSpaceInfo{ XR_TYPE_ACTION_SPACE_CREATE_INFO };
    leftGripSpaceInfo.action = state.leftGripPose;
    leftGripSpaceInfo.subactionPath = state.leftHand;
    leftGripSpaceInfo.poseInActionSpace = identityPose();
    if (!xrOk(xrCreateActionSpace(session, &leftGripSpaceInfo, &state.leftGripSpace), "xrCreateActionSpace(left grip)"))
    {
        shutdownTouchInput();
        return false;
    }
    XrActionSpaceCreateInfo gripSpaceInfo{ XR_TYPE_ACTION_SPACE_CREATE_INFO };
    gripSpaceInfo.action = state.rightGripPose;
    gripSpaceInfo.subactionPath = state.rightHand;
    gripSpaceInfo.poseInActionSpace = identityPose();
    if (!xrOk(xrCreateActionSpace(session, &gripSpaceInfo, &state.rightGripSpace), "xrCreateActionSpace(right grip)"))
    {
        shutdownTouchInput();
        return false;
    }
    XrSessionActionSetsAttachInfo attachInfo{ XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO };
    attachInfo.countActionSets = 1;
    attachInfo.actionSets = &state.actionSet;
    if (!xrOk(xrAttachSessionActionSets(session, &attachInfo), "xrAttachSessionActionSets"))
    {
        shutdownTouchInput();
        return false;
    }
    state.initialized = true;
    printlog("[AUTOMATIA VR INPUT] Semantic action set attached directly to local player %d: move, turn, primary, interact, defend, cast, context, callout, tablet, hotbar, cancel, grips, poses and haptics.", clientnum);
    printlog("[AUTOMATIA VR INPUT] Quest default: B opens inventory/backs out; Y+B pauses; right-stick click opens hotbar (or confirms Ready in pregame); left-stick click opens callouts. SteamVR owns left Menu.");
    return true;
}

void updateTouchInput(XrSession session, XrSpace localSpace, XrTime displayTime,
    const XrPosef& trackingOrigin, const XrVector3f& visualPositionCorrection,
    bool trackingOriginValid, bool sessionFocused, bool loading,
    PoseSample* poseSample, const bool recordedPoseProvider,
    const bool captureControllerAims)
{
    if (!state.initialized) return;

    auto clearTransientState = []() {
        Input::inputs[clientnum].clearSemanticInputs();
        state.trackedHands[0].valid = false;
        state.trackedHands[1].valid = false;
        state.wristHotbarOpen = false;
        state.wristHotbarPoseValid = false;
        state.wristHotbarSelection = -1;
        state.hotbarActivation = -1;
        state.hotbarActivationAlternate = false;
        state.tabletPulseFrames = 0;
        state.inventoryClosePulseFrames = 0;
        state.menuStartPulseFrames = 0;
        state.pausePulseFrames = 0;
        state.motionAttackPulseFrames = 0;
        state.motionCastPulseFrames = 0;
        state.spellVisualSuppressionFrames = 0;
        state.spellCircleActive = false;
        state.motionShieldRaised = false;
        state.gestureRecognizer.reset();
        state.worldHandInteraction = false;
        state.smoothTurnAxis = 0.f;
        state.pendingSnapTurnRadians = 0.f;
        state.snapTurnArmed = true;
        hidePointer();
    };

    // Route an unavailable/loading sample through the same state machine so
    // press owners, radial capture and edge history are cleared together.
    if (!sessionFocused || loading)
    {
        VrSemanticInputSample unavailable{};
        unavailable.sessionFocused = sessionFocused;
        unavailable.loading = loading;
        unavailable.hotbarAvailable = false;
        state.routedInput = state.actionRouter.update(unavailable, NUM_HOTBAR_SLOTS);
        clearTransientState();
        return;
    }

    XrActiveActionSet activeSet{ state.actionSet, XR_NULL_PATH };
    XrActionsSyncInfo syncInfo{ XR_TYPE_ACTIONS_SYNC_INFO };
    syncInfo.countActiveActionSets = 1;
    syncInfo.activeActionSets = &activeSet;
    if (!xrOk(xrSyncActions(session, &syncInfo), "xrSyncActions"))
    {
        state.actionRouter.reset();
        clearTransientState();
        return;
    }
    // Interaction profiles only affect diagnostics; action state and pose
    // queries below must remain frame-accurate. Poll the diagnostic profile
    // names periodically instead of issuing two extra OpenXR calls every
    // render frame while the same controller is held.
    if (state.interactionProfilePollFrames == 0)
    {
        logInteractionProfile(state.instance, session, state.leftHand,
            state.loggedLeftInteractionProfile, state.interactionProfiles[0], "Left");
        logInteractionProfile(state.instance, session, state.rightHand,
            state.loggedRightInteractionProfile, state.interactionProfiles[1], "Right");
        state.interactionProfilePollFrames = 120;
    }
    else
    {
        --state.interactionProfilePollFrames;
    }

    // The HMD view is bounded around the gameplay body. Apply its exact same
    // correction to aim/grip spaces so hands and rays cannot drift away when
    // the player reaches that room-scale safety boundary.
    state.visualPositionCorrection = visualPositionCorrection;
    const XrVector2f leftStick = vectorAction(session, state.leftThumbstick, state.leftHand);
    const XrVector2f rightStick = vectorAction(session, state.rightThumbstick, state.rightHand);
    const float leftTrigger = floatAction(session, state.leftTrigger, state.leftHand);
    const float rightTrigger = floatAction(session, state.rightTrigger, state.rightHand);
    const float leftGrip = floatAction(session, state.leftSqueeze, state.leftHand);
    const float rightGrip = floatAction(session, state.rightSqueeze, state.rightHand);
    const bool leftX = booleanAction(session, state.leftX, state.leftHand);
    const bool leftY = booleanAction(session, state.leftY, state.leftHand);
    const bool rightA = booleanAction(session, state.rightA, state.rightHand);
    const bool rightB = booleanAction(session, state.rightB, state.rightHand);
    const bool mirrorActions = mirroredHandActions();

    XrPosef leftWrist{};
    XrPosef rightWrist{};
    bool leftWristValid = false;
    bool rightWristValid = false;
    if (recordedPoseProvider && poseSample != nullptr)
    {
        leftWristValid = poseSample->left.grip.valid;
        rightWristValid = poseSample->right.grip.valid;
        if (leftWristValid)
        {
            leftWrist = runtimePose(poseSample->left.grip);
            applyVisualCorrection(leftWrist);
        }
        if (rightWristValid)
        {
            rightWrist = runtimePose(poseSample->right.grip);
            applyVisualCorrection(rightWrist);
        }
    }
    else
    {
        leftWristValid = trackingOriginValid
            && leftGripPose(session, localSpace, displayTime, trackingOrigin, leftWrist, false);
        rightWristValid = trackingOriginValid
            && rightGripPose(session, localSpace, displayTime, trackingOrigin, rightWrist, false);
        if (leftWristValid && poseSample != nullptr)
            poseSample->left.grip = applicationPose(leftWrist, true);
        if (rightWristValid && poseSample != nullptr)
            poseSample->right.grip = applicationPose(rightWrist, true);
        if (leftWristValid) applyVisualCorrection(leftWrist);
        if (rightWristValid) applyVisualCorrection(rightWrist);
    }
    state.trackedHands[0] = TrackedHandPose{ leftWrist, leftTrigger, leftGrip,
        leftWristValid };
    state.trackedHands[0].pose = leftWrist;
    state.trackedHands[1] = TrackedHandPose{ rightWrist, rightTrigger, rightGrip,
        rightWristValid };
    state.trackedHands[1].pose = rightWrist;

    // A pose capture must not depend on the tablet being open. Query the live
    // aim spaces once per captured frame, before visual correction, so the
    // replay contains the complete HMD/grip/aim trajectory rather than only
    // the subset used by the pointer UI. Recorded poses never query OpenXR.
    XrPosef capturedLeftAim{};
    XrPosef capturedRightAim{};
    bool capturedLeftAimValid = false;
    bool capturedRightAimValid = false;
    if (captureControllerAims)
    {
        if (recordedPoseProvider && poseSample != nullptr)
        {
            capturedLeftAimValid = poseSample->left.aim.valid;
            capturedRightAimValid = poseSample->right.aim.valid;
            if (capturedLeftAimValid)
            {
                capturedLeftAim = runtimePose(poseSample->left.aim);
                applyVisualCorrection(capturedLeftAim);
            }
            if (capturedRightAimValid)
            {
                capturedRightAim = runtimePose(poseSample->right.aim);
                applyVisualCorrection(capturedRightAim);
            }
        }
        else if (trackingOriginValid)
        {
            capturedLeftAimValid = leftAimPose(
                session, localSpace, displayTime, trackingOrigin,
                capturedLeftAim, false);
            capturedRightAimValid = rightAimPose(
                session, localSpace, displayTime, trackingOrigin,
                capturedRightAim, false);
            if (capturedLeftAimValid && poseSample != nullptr)
                poseSample->left.aim = applicationPose(capturedLeftAim, true);
            if (capturedRightAimValid && poseSample != nullptr)
                poseSample->right.aim = applicationPose(capturedRightAim, true);
            if (capturedLeftAimValid) applyVisualCorrection(capturedLeftAim);
            if (capturedRightAimValid) applyVisualCorrection(capturedRightAim);
        }
    }
    const XrPosef networkPoses[2]{ leftWrist, rightWrist };
    const bool networkPoseValid[2]{ state.trackedHands[0].valid, state.trackedHands[1].valid };
    NetworkHands::publishLocal(networkPoses, networkPoseValid,
        dominantHandIsLeft(), state.appliedBodyHeadYaw);
    const int hotbarHand = dominantHandIsLeft() ? 0 : 1;
    const XrPosef& hotbarWrist = hotbarHand == 0 ? leftWrist : rightWrist;
    const bool playerCanUseHotbar = !intro && !gamePaused
        && clientnum >= 0 && clientnum < MAXPLAYERS
        && players[clientnum] && players[clientnum]->entity
        && players[clientnum]->bControlEnabled
        && stats[clientnum] && stats[clientnum]->HP > 0
        && !players[clientnum]->ghost.isActive();
    state.wristHotbarPoseValid = state.trackedHands[hotbarHand].valid && playerCanUseHotbar;
    if (!playerCanUseHotbar)
    {
        // A confirmation pending in drawStatus must not fire after death,
        // game-over, or regaining control on another floor.
        state.hotbarActivation = -1;
        state.hotbarActivationAlternate = false;
    }

    VrSemanticInputSample sample{};
    sample.sessionFocused = true;
    sample.tabletVisible = isTabletInterfaceVisible();
    sample.lockLocomotionWhileTablet = *cvarVrLockTabletLocomotion;
    sample.hotbarAvailable = state.wristHotbarPoseValid;
    sample.pregame = intro;
    sample.worldCancelOpensTablet = playerCanUseHotbar && players[clientnum]->shootmode
        && !CalloutMenu[clientnum].calloutMenuIsOpen()
        && !FollowerMenu[clientnum].followerMenuIsOpen();
    sample.moveX = leftStick.x;
    sample.moveY = leftStick.y;
    sample.turnX = rightStick.x;
    sample.menuScrollY = rightStick.y;
    sample.radialX = rightStick.x;
    sample.radialY = rightStick.y;
    sample.primaryValue = mirrorActions ? leftTrigger : rightTrigger;
    sample.defendValue = mirrorActions ? rightTrigger : leftTrigger;
    sample.leftGripValue = leftGrip;
    sample.rightGripValue = rightGrip;
    sample.leftHandEmpty = playerCanUseHotbar && state.trackedHands[0].valid
        && !stats[clientnum]->shield;
    sample.rightHandEmpty = playerCanUseHotbar && state.trackedHands[1].valid
        && !stats[clientnum]->weapon;
    const bool logicalButtons[4]{
        mirrorActions ? leftX : rightA,
        mirrorActions ? leftY : rightB,
        mirrorActions ? rightA : leftX,
        mirrorActions ? rightB : leftY
    };
    auto faceActionHeld = [&logicalButtons](VrFaceAction action) {
        for (int button = 0; button < 4; ++button)
        {
            if (faceActionForLogicalButton(button) == static_cast<int>(action))
                return logicalButtons[button];
        }
        return false;
    };
    sample.interact = faceActionHeld(VrFaceAction::Interact);
    sample.cancel = faceActionHeld(VrFaceAction::InventoryBack);
    sample.cast = faceActionHeld(VrFaceAction::Cast);
    sample.contextAlternate = faceActionHeld(VrFaceAction::Context);
    sample.callout = booleanAction(session, state.leftStickClick, state.leftHand);
    // Quest's left Menu is intercepted by SteamVR/Steam Link. Never make an
    // essential Barony action depend on it (and do not double-open inventory
    // if the runtime happens to pass it through).
    sample.tabletToggle = false;
    sample.hotbarToggle = booleanAction(session, state.rightStickClick, state.rightHand);
    state.routedInput = state.actionRouter.update(sample, NUM_HOTBAR_SLOTS);

    Gestures::Input gestureInput{};
    gestureInput.left = { { leftWrist.position.x, leftWrist.position.y, leftWrist.position.z },
        state.trackedHands[0].valid };
    gestureInput.right = { { rightWrist.position.x, rightWrist.position.y, rightWrist.position.z },
        state.trackedHands[1].valid };
    gestureInput.dominantLeft = dominantHandIsLeft();
    gestureInput.meleeEquipped = *cvarVrMotionMelee && stats[clientnum]
        && stats[clientnum]->weapon && isMeleeWeapon(*stats[clientnum]->weapon);
    gestureInput.shieldEquipped = *cvarVrMotionShield && stats[clientnum]
        && stats[clientnum]->shield && stats[clientnum]->shield->isShield();
    gestureInput.primaryButtonHeld = sample.primaryValue >= .55f;
    gestureInput.gameplayAvailable = playerCanUseHotbar
        && state.routedInput.context == VrInputContext::World
        && players[clientnum]->shootmode;
    gestureInput.timeSeconds = static_cast<double>(displayTime) / 1000000000.0;
    const auto gesture = state.gestureRecognizer.update(gestureInput);
    if (gesture.unchargedAttack)
    {
        state.motionAttackPulseFrames = 2;
        pulseHaptic(session,
            dominantHandIsLeft() ? state.leftHaptic : state.rightHaptic,
            dominantHandIsLeft() ? state.leftHand : state.rightHand,
            static_cast<XrDuration>(30) * 1000000, .30f);
    }
    state.motionShieldRaised = gesture.shieldRaised;
    state.spellCircleActive = *cvarVrSpellCircle && gesture.spellCircleActive;
    if (*cvarVrSpellCircle && gesture.castPreparedSpell)
    {
        state.motionCastPulseFrames = 2;
        state.spellVisualSuppressionFrames = 24;
        pulseHaptic(session, state.leftHaptic, state.leftHand,
            static_cast<XrDuration>(55) * 1000000, .45f);
        pulseHaptic(session, state.rightHaptic, state.rightHand,
            static_cast<XrDuration>(55) * 1000000, .45f);
    }

    if (state.routedInput.context != state.loggedContext)
    {
        static const char* names[] = { "unavailable", "loading", "world", "hotbar", "tablet" };
        printlog("[AUTOMATIA VR INPUT] Context: %s",
            names[static_cast<int>(state.routedInput.context)]);
        state.loggedContext = state.routedInput.context;
    }
    if (state.routedInput.hotbarOpened)
    {
        state.wristHotbarAnchor = hotbarWrist;
    }
    if (state.routedInput.hotbarSelectionChanged)
    {
        pulseHaptic(session, hotbarHand == 0 ? state.leftHaptic : state.rightHaptic,
            hotbarHand == 0 ? state.leftHand : state.rightHand,
            static_cast<XrDuration>(18) * 1000000, .18f);
    }
    if (state.routedInput.hotbarActivated)
    {
        state.hotbarActivation = state.routedInput.hotbarSelection;
        state.hotbarActivationAlternate = state.routedInput.hotbarActivationAlternate;
        pulseHaptic(session, hotbarHand == 0 ? state.leftHaptic : state.rightHaptic,
            hotbarHand == 0 ? state.leftHand : state.rightHand,
            static_cast<XrDuration>(45) * 1000000, .45f);
    }
    state.wristHotbarOpen = state.routedInput.hotbarOpen;
    state.wristHotbarSelection = state.routedInput.hotbarSelection;
    const int dominantHand = dominantHandIsLeft() ? 0 : 1;
    state.worldInteractionHand = state.routedInput.leftGripInteractHeld
        && (!state.routedInput.rightGripInteractHeld || dominantHand == 0) ? 0
        : state.routedInput.rightGripInteractHeld ? 1 : dominantHand;
    state.worldHandInteraction = state.routedInput.context == VrInputContext::World
        && state.routedInput.interactHeld && state.trackedHands[state.worldInteractionHand].valid;

    // Artificial turning changes body yaw only. It never changes eye pitch or
    // applies a second HMD transform. A deflected stick that was used by the
    // radial must return to center before snap turning can arm again.
    if (state.routedInput.context != VrInputContext::World)
    {
        state.smoothTurnAxis = 0.f;
        if (std::fabs(rightStick.x) > .35f) state.snapTurnArmed = false;
    }
    else if (turnMode() == VrTurnMode::Snap)
    {
        state.smoothTurnAxis = 0.f;
        if (std::fabs(state.routedInput.turnX) <= .35f)
        {
            state.snapTurnArmed = true;
        }
        else if (state.snapTurnArmed && std::fabs(state.routedInput.turnX) >= .65f)
        {
            constexpr float radiansPerDegree = 0.01745329251994329577f;
            state.pendingSnapTurnRadians += (state.routedInput.turnX > 0.f ? 1.f : -1.f)
                * snapTurnDegrees() * radiansPerDegree;
            state.snapTurnArmed = false;
        }
    }
    else
    {
        state.snapTurnArmed = std::fabs(state.routedInput.turnX) <= .35f;
        const float magnitude = std::fabs(state.routedInput.turnX);
        state.smoothTurnAxis = magnitude <= .20f ? 0.f
            : std::copysign((magnitude - .20f) / .80f, state.routedInput.turnX);
    }

    if (state.routedInput.tabletTogglePressed)
    {
        state.tabletPulseFrames = 2;
    }
    if (state.routedInput.menuStartPressed) state.menuStartPulseFrames = 2;
    if (state.routedInput.pausePressed) state.pausePulseFrames = 2;
    const bool tabletPulse = state.tabletPulseFrames > 0;
    if (state.tabletPulseFrames > 0) --state.tabletPulseFrames;
    const bool menuStartPulse = state.menuStartPulseFrames > 0;
    if (state.menuStartPulseFrames > 0) --state.menuStartPulseFrames;
    const bool pausePulse = state.pausePulseFrames > 0;
    if (state.pausePulseFrames > 0) --state.pausePulseFrames;
    const bool motionAttackPulse = state.motionAttackPulseFrames > 0;
    if (state.motionAttackPulseFrames > 0) --state.motionAttackPulseFrames;
    const bool motionCastPulse = state.motionCastPulseFrames > 0;
    if (state.motionCastPulseFrames > 0) --state.motionCastPulseFrames;
    if (state.spellVisualSuppressionFrames > 0) --state.spellVisualSuppressionFrames;

    // Feed Barony's named actions directly. This is intentionally not an SDL
    // controller: OpenXR input always belongs to the current local VR player,
    // so Steam Input cannot assign it to a split-screen slot or double-fire it.
    auto& input = Input::inputs[clientnum];
    static const std::array<std::string, 22> semanticActionNames = {
        "Move Forward", "Move Backward", "Move Right", "Move Left",
        "Attack", "Use", "Defend", "Cast Spell", "Alternate Use Modifier",
        "Call Out", "MenuConfirm", "KeyboardLogin", "MenuStart", "MenuCancel",
        "MenuUp", "MenuDown", "MenuRight", "MenuLeft", "Character Status",
        "Pause Game", "MenuScrollUp", "MenuScrollDown" };
    auto semantic = [&input](const std::string& action, float value, bool held) {
        input.setSemanticInput(action, value, held);
    };
    semantic(semanticActionNames[0], std::max(0.f, state.routedInput.moveY), state.routedInput.moveY > .20f);
    semantic(semanticActionNames[1], std::max(0.f, -state.routedInput.moveY), state.routedInput.moveY < -.20f);
    semantic(semanticActionNames[2], std::max(0.f, state.routedInput.moveX), state.routedInput.moveX > .20f);
    semantic(semanticActionNames[3], std::max(0.f, -state.routedInput.moveX), state.routedInput.moveX < -.20f);
    const bool attackHeld = state.routedInput.primaryHeld || motionAttackPulse;
    semantic(semanticActionNames[4], attackHeld ? 1.f : 0.f, attackHeld);
    semantic(semanticActionNames[5], state.routedInput.interactHeld ? 1.f : 0.f, state.routedInput.interactHeld);
    const bool defendHeld = state.routedInput.defendValue >= .55f || state.motionShieldRaised;
    semantic(semanticActionNames[6], defendHeld ? 1.f : state.routedInput.defendValue, defendHeld);
    const bool castHeld = state.routedInput.castHeld || motionCastPulse;
    semantic(semanticActionNames[7], castHeld ? 1.f : 0.f, castHeld);
    semantic(semanticActionNames[8], state.routedInput.contextAlternateHeld ? 1.f : 0.f,
        state.routedInput.contextAlternateHeld);
    semantic(semanticActionNames[9], state.routedInput.calloutHeld ? 1.f : 0.f, state.routedInput.calloutHeld);
    semantic(semanticActionNames[10], state.routedInput.uiConfirmHeld ? 1.f : 0.f,
        state.routedInput.uiConfirmHeld);
    // The empty character slot in the pregame lobby listens to KeyboardLogin,
    // not MenuConfirm. Route the same explicit A press there; this is still a
    // named action owned by the VR player, never an emulated keyboard event.
    const bool vrJoinHeld = intro && state.routedInput.uiConfirmHeld;
    semantic(semanticActionNames[11], vrJoinHeld ? 1.f : 0.f, vrJoinHeld);
    // Right-stick click confirms Ready in pregame. The Quest left menu button
    // belongs to SteamVR and cannot be relied on for an application action.
    const bool menuStartHeld = intro && menuStartPulse;
    semantic(semanticActionNames[12], menuStartHeld ? 1.f : 0.f, menuStartHeld);
    const bool closeInventory = state.routedInput.uiCancelPressed && !intro && !gamePaused
        && players[clientnum] && !players[clientnum]->shootmode
        && players[clientnum]->gui_mode == GUI_MODE_INVENTORY
        && players[clientnum]->inventory_mode == INVENTORY_MODE_ITEM
        && !players[clientnum]->GUI.isDropdownActive()
        && !players[clientnum]->inventoryUI.chestGUI.bOpen
        && !players[clientnum]->minimap.mapWindow
        && !players[clientnum]->messageZone.logWindow
        && !players[clientnum]->shopGUI.bOpen
        && !GenericGUI[clientnum].isGUIOpen()
        && !state.pointerLeftPressed;
    if (closeInventory) state.inventoryClosePulseFrames = 2;
    const bool inventoryClosePulse = state.inventoryClosePulseFrames > 0;
    if (state.inventoryClosePulseFrames > 0) --state.inventoryClosePulseFrames;
    const bool cancelHeld = (state.routedInput.uiCancelHeld && !inventoryClosePulse)
        || state.routedInput.cancelHeld;
    semantic(semanticActionNames[13], cancelHeld ? 1.f : 0.f, cancelHeld);
    semantic(semanticActionNames[14], std::max(0.f, state.routedInput.moveY),
        sample.tabletVisible && state.routedInput.moveY > .65f);
    semantic(semanticActionNames[15], std::max(0.f, -state.routedInput.moveY),
        sample.tabletVisible && state.routedInput.moveY < -.65f);
    semantic(semanticActionNames[16], std::max(0.f, state.routedInput.moveX),
        sample.tabletVisible && state.routedInput.moveX > .65f);
    semantic(semanticActionNames[17], std::max(0.f, -state.routedInput.moveX),
        sample.tabletVisible && state.routedInput.moveX < -.65f);
    const bool statusPulse = (tabletPulse || inventoryClosePulse) && !intro && !gamePaused;
    semantic(semanticActionNames[18], statusPulse ? 1.f : 0.f, statusPulse);
    const bool pauseActionPulse = pausePulse || (tabletPulse && gamePaused);
    semantic(semanticActionNames[19], pauseActionPulse ? 1.f : 0.f, pauseActionPulse);
    semantic(semanticActionNames[20], std::max(0.f, state.routedInput.menuScrollY),
        state.routedInput.menuScrollY > 0.f);
    semantic(semanticActionNames[21], std::max(0.f, -state.routedInput.menuScrollY),
        state.routedInput.menuScrollY < 0.f);

    updateTabletPointer(session, localSpace, displayTime, trackingOrigin,
        trackingOriginValid, state.routedInput.uiContextHeld,
        state.routedInput.uiPrimaryHeld, poseSample,
        recordedPoseProvider,
        captureControllerAims ? &capturedLeftAim : nullptr,
        capturedLeftAimValid,
        captureControllerAims ? &capturedRightAim : nullptr,
        capturedRightAimValid);
}

void shutdownTouchInputSessionResources()
{
    Input::inputs[clientnum].clearSemanticInputs();
    state.actionRouter.reset();
    hidePointer();
    if (state.rightAimSpace != XR_NULL_HANDLE)
    {
        xrDestroySpace(state.rightAimSpace);
        state.rightAimSpace = XR_NULL_HANDLE;
    }
    if (state.leftAimSpace != XR_NULL_HANDLE)
    {
        xrDestroySpace(state.leftAimSpace);
        state.leftAimSpace = XR_NULL_HANDLE;
    }
    if (state.rightGripSpace != XR_NULL_HANDLE)
    {
        xrDestroySpace(state.rightGripSpace);
        state.rightGripSpace = XR_NULL_HANDLE;
    }
    if (state.leftGripSpace != XR_NULL_HANDLE)
    {
        xrDestroySpace(state.leftGripSpace);
        state.leftGripSpace = XR_NULL_HANDLE;
    }
}

void shutdownTouchInput()
{
    shutdownTouchInputSessionResources();
    if (state.actionSet != XR_NULL_HANDLE)
    {
        xrDestroyActionSet(state.actionSet);
    }
    state = TouchInputState{};
}

bool consumeHotbarActivation(int& slot, bool& alternateUse)
{
    if (state.hotbarActivation < 0 || state.hotbarActivation >= NUM_HOTBAR_SLOTS)
    {
        return false;
    }
    slot = state.hotbarActivation;
    alternateUse = state.hotbarActivationAlternate;
    state.hotbarActivation = -1;
    state.hotbarActivationAlternate = false;
    return true;
}

VrTurnMode turnMode()
{
    return *cvarVrTurnMode == static_cast<int>(VrTurnMode::Smooth)
        ? VrTurnMode::Smooth : VrTurnMode::Snap;
}

void setTurnMode(VrTurnMode mode)
{
    *cvarVrTurnMode = mode == VrTurnMode::Smooth ? 1 : 0;
    state.pendingSnapTurnRadians = 0.f;
    state.smoothTurnAxis = 0.f;
    state.snapTurnArmed = true;
}

float snapTurnDegrees()
{
    return std::max(15.f, std::min(90.f, *cvarVrSnapTurnDegrees));
}

void setSnapTurnDegrees(float degrees)
{
    *cvarVrSnapTurnDegrees = std::max(15.f, std::min(90.f, degrees));
}

float smoothTurnDegreesPerSecond()
{
    return std::max(30.f, std::min(360.f, *cvarVrSmoothTurnDegreesPerSecond));
}

void setSmoothTurnDegreesPerSecond(float degrees)
{
    *cvarVrSmoothTurnDegreesPerSecond = std::max(30.f, std::min(360.f, degrees));
}

bool consumeSnapTurnRadians(float& radians)
{
    if (state.pendingSnapTurnRadians == 0.f) return false;
    radians = state.pendingSnapTurnRadians;
    state.pendingSnapTurnRadians = 0.f;
    return true;
}

float smoothTurnAxis()
{
    return state.smoothTurnAxis;
}

VrMovementDirection movementDirection()
{
    const int value = std::max(0, std::min(2, *cvarVrMovementDirection));
    return static_cast<VrMovementDirection>(value);
}

void setMovementDirection(VrMovementDirection direction)
{
    *cvarVrMovementDirection = std::max(0, std::min(2, static_cast<int>(direction)));
}

bool getMovementYawOffsetRadians(float& radians)
{
    radians = 0.f;
    switch (movementDirection())
    {
        case VrMovementDirection::Body:
            radians = -state.appliedBodyHeadYaw;
            return true;
        case VrMovementDirection::Controller:
        {
            if (!state.trackedHands[0].valid) return false;
            const auto forward = UiMath::rotate(
                state.trackedHands[0].pose.orientation, { 0.f, 0.f, -1.f });
            radians = std::atan2(-forward.x, -forward.z) - state.appliedBodyHeadYaw;
            return true;
        }
        case VrMovementDirection::Head:
        default:
            return true;
    }
}

void setAppliedBodyHeadYawRadians(float radians)
{
    state.appliedBodyHeadYaw = radians;
}

float appliedBodyHeadYawRadians()
{
    return state.appliedBodyHeadYaw;
}

bool dominantHandIsLeft()
{
    return *cvarVrDominantHandLeft;
}

void setDominantHandIsLeft(bool left)
{
    if (*cvarVrDominantHandLeft == left && *cvarVrMirrorHandActions == left) return;
    *cvarVrDominantHandLeft = left;
    // Dominance is the single user-facing handedness setting: weapon/action
    // controls and UI pointing move together, while locomotion sticks retain
    // the standard Quest layout.
    *cvarVrMirrorHandActions = left;
    state.actionRouter.reset();
    state.wristHotbarOpen = false;
    state.wristHotbarPoseValid = false;
    state.wristHotbarSelection = -1;
    state.hotbarActivation = -1;
    Input::inputs[clientnum].clearSemanticInputs();
    hidePointer();
}

bool mirroredHandActions()
{
    return *cvarVrDominantHandLeft;
}

void setMirroredHandActions(bool mirrored)
{
    setDominantHandIsLeft(mirrored);
}

bool lockLocomotionWhileTablet()
{
    return *cvarVrLockTabletLocomotion;
}

void setLockLocomotionWhileTablet(bool locked)
{
    *cvarVrLockTabletLocomotion = locked;
}

bool hapticsEnabled()
{
    return *cvarVrHapticsEnabled;
}

void setHapticsEnabled(bool enabled)
{
    *cvarVrHapticsEnabled = enabled;
}

bool motionMeleeEnabled() { return *cvarVrMotionMelee; }
void setMotionMeleeEnabled(bool enabled) { *cvarVrMotionMelee = enabled; }
bool motionShieldEnabled() { return *cvarVrMotionShield; }
void setMotionShieldEnabled(bool enabled) { *cvarVrMotionShield = enabled; }
bool spellCircleEnabled() { return *cvarVrSpellCircle; }
void setSpellCircleEnabled(bool enabled) { *cvarVrSpellCircle = enabled; }

int faceButtonForAction(VrFaceAction action)
{
    for (int button = 0; button < 4; ++button)
    {
        if (faceActionForLogicalButton(button) == static_cast<int>(action)) return button;
    }
    return static_cast<int>(action);
}

void setFaceButtonForAction(VrFaceAction action, int logicalButton)
{
    logicalButton = std::max(0, std::min(3, logicalButton));
    const int actionValue = static_cast<int>(action);
    const int previousButton = faceButtonForAction(action);
    if (previousButton == logicalButton) return;
    const int displacedAction = faceActionForLogicalButton(logicalButton);
    setLogicalButtonAction(previousButton, displacedAction);
    setLogicalButtonAction(logicalButton, actionValue);
    state.actionRouter.reset();
    Input::inputs[clientnum].clearSemanticInputs();
    hidePointer();
}

const char* faceActionNameForPhysicalButton(int physicalButton)
{
    physicalButton = std::max(0, std::min(3, physicalButton));
    int logicalButton = physicalButton;
    if (dominantHandIsLeft())
    {
        static constexpr int mirrored[4]{ 2, 3, 0, 1 };
        logicalButton = mirrored[physicalButton];
    }
    switch (static_cast<VrFaceAction>(faceActionForLogicalButton(logicalButton)))
    {
        case VrFaceAction::Interact: return "Interact / UI confirm";
        case VrFaceAction::InventoryBack: return "Inventory / back";
        case VrFaceAction::Cast: return "Cast prepared spell";
        case VrFaceAction::Context: return "Context / alternate use";
        default: return "Unassigned";
    }
}

bool getTrackedHandPose(bool rightHand, TrackedHandPose& pose)
{
    pose = state.trackedHands[rightHand ? 1 : 0];
    return pose.valid;
}

const char* currentInteractionProfile(const bool rightHand)
{
    return state.interactionProfiles[rightHand ? 1 : 0].c_str();
}

bool spellGestureActive()
{
    return state.spellCircleActive;
}

bool spellGestureHandsSuppressed()
{
    return state.spellVisualSuppressionFrames > 0;
}

bool worldHandInteractionActive()
{
    return state.worldHandInteraction;
}

Entity* getWorldHandInteractionTarget(int player)
{
    const int handIndex = state.worldInteractionHand;
    if (!state.worldHandInteraction || player < 0 || player >= MAXPLAYERS
        || !players[player] || !players[player]->entity || !state.trackedHands[handIndex].valid)
    {
        return nullptr;
    }

    // Grip-space positions are recentered around the player's head/body. Map
    // their horizontal offset through the body yaw, then prefer the closest
    // already-authorized WorldUI target. This keeps range, ownership and the
    // target's existing interaction behavior in Barony's normal Use path.
    const Entity& body = *players[player]->entity;
    const XrVector3f& hand = state.trackedHands[handIndex].pose.position;
    const float unitsPerMeter = kBaronyRenderUnitsPerMeter * .5f;
    const float forward = -hand.z * unitsPerMeter;
    const float right = hand.x * unitsPerMeter;
    const float trackingOriginYaw = static_cast<float>(body.yaw) - state.appliedBodyHeadYaw;
    const float handX = static_cast<float>(body.x
        + std::cos(trackingOriginYaw) * forward - std::sin(trackingOriginYaw) * right);
    const float handY = static_cast<float>(body.y
        + std::sin(trackingOriginYaw) * forward + std::cos(trackingOriginYaw) * right);
    Entity* closest = nullptr;
    float closestDistanceSquared = 8.f * 8.f;
    for (const auto& tooltip : players[player]->worldUI.tooltipsInRange)
    {
        if (!tooltip.first) continue;
        Entity* candidate = uidToEntity(tooltip.first->parent);
        if (!candidate || candidate->playableFloor != body.playableFloor) continue;
        const float dx = static_cast<float>(candidate->x) - handX;
        const float dy = static_cast<float>(candidate->y) - handY;
        const float distanceSquared = dx * dx + dy * dy;
        if (distanceSquared < closestDistanceSquared)
        {
            closest = candidate;
            closestDistanceSquared = distanceSquared;
        }
    }
    return closest;
}

bool getWristHotbarPose(XrPosef& pose, int& selectedSlot)
{
    if (!state.wristHotbarOpen || !state.wristHotbarPoseValid)
    {
        return false;
    }
    pose = state.wristHotbarAnchor;
    selectedSlot = state.wristHotbarSelection;
    return true;
}
}

#endif
