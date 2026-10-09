#pragma once

namespace AutomatiaVR
{
enum class VrInputContext
{
    Unavailable,
    Loading,
    World,
    HotbarRadial,
    Tablet
};

// Hardware/profile bindings are translated into this semantic sample before
// any Barony action is driven.  Gameplay code must not know which physical
// Quest/Index button produced an action.
struct VrSemanticInputSample
{
    bool sessionFocused = false;
    bool loading = false;
    bool tabletVisible = false;
    bool hotbarAvailable = true;
    bool lockLocomotionWhileTablet = false;
    bool worldCancelOpensTablet = false;
    bool pregame = false;

    float moveX = 0.f;
    float moveY = 0.f;
    float turnX = 0.f;
    float menuScrollY = 0.f;
    float radialX = 0.f;
    float radialY = 0.f;
    float primaryValue = 0.f;
    float defendValue = 0.f;
    float leftGripValue = 0.f;
    float rightGripValue = 0.f;
    bool leftHandEmpty = false;
    bool rightHandEmpty = false;

    bool interact = false;
    bool cancel = false;
    bool cast = false;
    bool contextAlternate = false;
    bool callout = false;
    bool tabletToggle = false;
    bool hotbarToggle = false;
};

struct VrRoutedInputFrame
{
    VrInputContext context = VrInputContext::Unavailable;

    float moveX = 0.f;
    float moveY = 0.f;
    float turnX = 0.f;
    float menuScrollY = 0.f;
    float defendValue = 0.f;
    float leftGripValue = 0.f;
    float rightGripValue = 0.f;

    bool primaryHeld = false;
    bool interactHeld = false;
    bool leftGripInteractHeld = false;
    bool rightGripInteractHeld = false;
    bool castHeld = false;
    bool cancelHeld = false;
    bool contextAlternateHeld = false;
    bool calloutHeld = false;

    bool uiPrimaryHeld = false;
    bool uiConfirmHeld = false;
    bool uiCancelHeld = false;
    bool uiCancelPressed = false;
    bool uiContextHeld = false;

    bool tabletTogglePressed = false;
    bool pausePressed = false;
    bool menuStartPressed = false;
    bool hotbarOpen = false;
    bool hotbarOpened = false;
    bool hotbarClosed = false;
    int hotbarSelection = -1;
    bool hotbarSelectionChanged = false;
    bool hotbarActivated = false;
    bool hotbarActivationAlternate = false;
};

// Owns press/release routing across world, tablet and radial contexts.  The
// owner of a press keeps its release, preventing UI click-through attacks.
class VrActionRouter
{
public:
    VrRoutedInputFrame update(const VrSemanticInputSample& sample, int hotbarSlots);
    void reset();

private:
    enum class PressOwner
    {
        None,
        World,
        Tablet,
        Hotbar
    };

    bool usableLastFrame = false;
    VrInputContext previousRoutedContext = VrInputContext::Unavailable;
    bool hotbarOpen = false;
    int hotbarSelection = -1;
    PressOwner primaryOwner = PressOwner::None;
    PressOwner interactOwner = PressOwner::None;
    PressOwner leftGripOwner = PressOwner::None;
    PressOwner rightGripOwner = PressOwner::None;
    PressOwner cancelOwner = PressOwner::None;
    PressOwner castOwner = PressOwner::None;
    PressOwner contextOwner = PressOwner::None;
    PressOwner calloutOwner = PressOwner::None;

    bool previousPrimary = false;
    bool previousInteract = false;
    bool previousLeftGrip = false;
    bool previousRightGrip = false;
    bool previousCancel = false;
    bool previousCast = false;
    bool previousContext = false;
    bool previousCallout = false;
    bool previousTabletToggle = false;
    bool previousHotbarToggle = false;

    bool blockPrimaryUntilRelease = false;
    bool blockInteractUntilRelease = false;
    bool blockLeftGripUntilRelease = false;
    bool blockRightGripUntilRelease = false;
    bool blockCancelUntilRelease = false;
    bool blockCastUntilRelease = false;
    bool blockContextUntilRelease = false;
    bool blockCalloutUntilRelease = false;
    bool blockTabletUntilRelease = false;
    bool blockHotbarUntilRelease = false;
};

// Shared deadzone/normalization used by the router and focused tests. Positive
// values mean scroll up, matching OpenXR thumbstick Y.
float normalizedVrMenuScroll(float axis, float deadzone = .25f);
float clampVrMenuScroll(float current, float delta, float maximum);
}
