#include "vr/vr_actions.hpp"

#include <algorithm>
#include <cmath>

namespace AutomatiaVR
{
namespace
{
constexpr float kPressThreshold = .55f;
constexpr float kRadialInnerDeadzone = .30f;
constexpr float kRadialSelectionThreshold = .55f;
constexpr float kRadialHysteresisRadians = .07f;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = kPi * 2.f;

float wrapAngle(float angle)
{
    while (angle > kPi) angle -= kTwoPi;
    while (angle < -kPi) angle += kTwoPi;
    return angle;
}

int radialSlot(float x, float y, int slotCount)
{
    if (slotCount <= 0) return -1;
    const float angle = std::atan2(y, x);
    int slot = static_cast<int>(std::floor((angle + kPi) * slotCount / kTwoPi));
    return std::max(0, std::min(slotCount - 1, slot));
}

float radialSlotCenter(int slot, int slotCount)
{
    return -kPi + (static_cast<float>(slot) + .5f) * kTwoPi / slotCount;
}
}

float normalizedVrMenuScroll(const float axis, const float deadzone)
{
    const float clampedDeadzone = std::max(0.f, std::min(.95f, deadzone));
    const float magnitude = std::fabs(axis);
    if (!std::isfinite(axis) || magnitude <= clampedDeadzone) return 0.f;
    return std::copysign(std::min(1.f,
        (magnitude - clampedDeadzone) / (1.f - clampedDeadzone)), axis);
}

float clampVrMenuScroll(const float current, const float delta,
    const float maximum)
{
    return std::max(0.f, std::min(std::max(0.f, maximum), current + delta));
}

void VrActionRouter::reset()
{
    usableLastFrame = false;
    previousRoutedContext = VrInputContext::Unavailable;
    hotbarOpen = false;
    hotbarSelection = -1;
    primaryOwner = PressOwner::None;
    interactOwner = PressOwner::None;
    leftGripOwner = PressOwner::None;
    rightGripOwner = PressOwner::None;
    cancelOwner = PressOwner::None;
    castOwner = PressOwner::None;
    contextOwner = PressOwner::None;
    calloutOwner = PressOwner::None;
    previousPrimary = false;
    previousInteract = false;
    previousLeftGrip = false;
    previousRightGrip = false;
    previousCancel = false;
    previousCast = false;
    previousContext = false;
    previousCallout = false;
    previousTabletToggle = false;
    previousHotbarToggle = false;
    blockPrimaryUntilRelease = false;
    blockInteractUntilRelease = false;
    blockLeftGripUntilRelease = false;
    blockRightGripUntilRelease = false;
    blockCancelUntilRelease = false;
    blockCastUntilRelease = false;
    blockContextUntilRelease = false;
    blockCalloutUntilRelease = false;
    blockTabletUntilRelease = false;
    blockHotbarUntilRelease = false;
}

VrRoutedInputFrame VrActionRouter::update(
    const VrSemanticInputSample& sample, const int hotbarSlots)
{
    VrRoutedInputFrame output{};
    bool primaryConsumedByHotbar = false;
    bool interactConsumedByHotbar = false;
    bool cancelConsumedByHotbar = false;
    output.leftGripValue = std::max(0.f, std::min(1.f, sample.leftGripValue));
    output.rightGripValue = std::max(0.f, std::min(1.f, sample.rightGripValue));

    const bool primary = sample.primaryValue >= kPressThreshold;
    const bool interact = sample.interact;
    const bool leftGrip = sample.leftGripValue >= kPressThreshold;
    const bool rightGrip = sample.rightGripValue >= kPressThreshold;
    const bool cancel = sample.cancel;
    const bool cast = sample.cast;
    const bool context = sample.contextAlternate;
    const bool callout = sample.callout;
    const bool tabletToggle = sample.tabletToggle;
    const bool hotbarToggle = sample.hotbarToggle;
    const bool usable = sample.sessionFocused && !sample.loading;

    if (!usable)
    {
        output.context = sample.loading ? VrInputContext::Loading : VrInputContext::Unavailable;
        output.hotbarClosed = hotbarOpen;
        hotbarOpen = false;
        hotbarSelection = -1;
        primaryOwner = PressOwner::None;
        interactOwner = PressOwner::None;
        leftGripOwner = PressOwner::None;
        rightGripOwner = PressOwner::None;
        cancelOwner = PressOwner::None;
        castOwner = PressOwner::None;
        contextOwner = PressOwner::None;
        calloutOwner = PressOwner::None;
        usableLastFrame = false;
        previousRoutedContext = output.context;
        previousPrimary = primary;
        previousInteract = interact;
        previousLeftGrip = leftGrip;
        previousRightGrip = rightGrip;
        previousCancel = cancel;
        previousCast = cast;
        previousContext = context;
        previousCallout = callout;
        previousTabletToggle = tabletToggle;
        previousHotbarToggle = hotbarToggle;
        return output;
    }

    // Returning from SteamVR dashboard/loading requires every held control to
    // be released before it can create a new edge.
    if (!usableLastFrame)
    {
        blockPrimaryUntilRelease = primary;
        blockInteractUntilRelease = interact;
        blockLeftGripUntilRelease = leftGrip;
        blockRightGripUntilRelease = rightGrip;
        blockCancelUntilRelease = cancel;
        blockCastUntilRelease = cast;
        blockContextUntilRelease = context;
        blockCalloutUntilRelease = callout;
        blockTabletUntilRelease = tabletToggle;
        blockHotbarUntilRelease = hotbarToggle;
        previousPrimary = primary;
        previousInteract = interact;
        previousLeftGrip = leftGrip;
        previousRightGrip = rightGrip;
        previousCancel = cancel;
        previousCast = cast;
        previousContext = context;
        previousCallout = callout;
        previousTabletToggle = tabletToggle;
        previousHotbarToggle = hotbarToggle;
        usableLastFrame = true;
    }

    if (!primary) blockPrimaryUntilRelease = false;
    if (!interact) blockInteractUntilRelease = false;
    if (!leftGrip) blockLeftGripUntilRelease = false;
    if (!rightGrip) blockRightGripUntilRelease = false;
    if (!cancel) blockCancelUntilRelease = false;
    if (!cast) blockCastUntilRelease = false;
    if (!context) blockContextUntilRelease = false;
    if (!callout) blockCalloutUntilRelease = false;
    if (!tabletToggle) blockTabletUntilRelease = false;
    if (!hotbarToggle) blockHotbarUntilRelease = false;

    const bool primaryPressed = primary && !previousPrimary && !blockPrimaryUntilRelease;
    const bool interactPressed = interact && !previousInteract && !blockInteractUntilRelease;
    const bool leftGripPressed = leftGrip && !previousLeftGrip && !blockLeftGripUntilRelease;
    const bool rightGripPressed = rightGrip && !previousRightGrip && !blockRightGripUntilRelease;
    const bool cancelPressed = cancel && !previousCancel && !blockCancelUntilRelease;
    const bool castPressed = cast && !previousCast && !blockCastUntilRelease;
    const bool contextPressed = context && !previousContext && !blockContextUntilRelease;
    const bool calloutPressed = callout && !previousCallout && !blockCalloutUntilRelease;
    const bool tabletPressed = tabletToggle && !previousTabletToggle && !blockTabletUntilRelease;
    const bool hotbarPressed = hotbarToggle && !previousHotbarToggle && !blockHotbarUntilRelease;
    const bool pauseChordHeld = cancel && context && !sample.pregame && !hotbarOpen;
    // Accept either press order for the Y+B pause chord. Requiring B to be the
    // second edge made the advertised chord appear intermittent.
    const bool pausePressed = pauseChordHeld && (cancelPressed || contextPressed);

    if (sample.tabletVisible && hotbarOpen)
    {
        hotbarOpen = false;
        hotbarSelection = -1;
        output.hotbarClosed = true;
    }

    if (!sample.hotbarAvailable && hotbarOpen)
    {
        hotbarOpen = false;
        hotbarSelection = -1;
        output.hotbarClosed = true;
    }

    if (tabletPressed)
    {
        output.tabletTogglePressed = true;
        if (hotbarOpen)
        {
            hotbarOpen = false;
            hotbarSelection = -1;
            output.hotbarClosed = true;
        }
    }

    // SteamVR owns the Quest system/menu button. B is the in-game inventory
    // shortcut; Y+B provides a separate, non-system pause command. During
    // pregame the otherwise unused right-stick click is MenuStart/Ready.
    if (pausePressed)
    {
        output.pausePressed = true;
    }
    if (sample.pregame && hotbarPressed)
    {
        output.menuStartPressed = true;
    }
    const bool cancelOpensTablet = cancelPressed && !pausePressed
        && !sample.tabletVisible && !hotbarOpen && sample.worldCancelOpensTablet;
    if (cancelOpensTablet)
    {
        output.tabletTogglePressed = true;
    }

    if (!sample.tabletVisible && sample.hotbarAvailable && hotbarPressed)
    {
        if (hotbarOpen)
        {
            hotbarOpen = false;
            hotbarSelection = -1;
            output.hotbarClosed = true;
        }
        else
        {
            hotbarOpen = true;
            hotbarSelection = -1;
            output.hotbarOpened = true;
            // A trigger or A already held when the wheel opens may not confirm.
            blockPrimaryUntilRelease = primary;
            blockInteractUntilRelease = interact;
        }
    }

    if (hotbarOpen && cancelPressed)
    {
        cancelConsumedByHotbar = true;
        hotbarOpen = false;
        hotbarSelection = -1;
        output.hotbarClosed = true;
    }

    if (hotbarOpen)
    {
        const float magnitudeSquared = sample.radialX * sample.radialX
            + sample.radialY * sample.radialY;
        int newSelection = hotbarSelection;
        if (magnitudeSquared <= kRadialInnerDeadzone * kRadialInnerDeadzone)
        {
            newSelection = -1;
        }
        else if (magnitudeSquared >= kRadialSelectionThreshold * kRadialSelectionThreshold
            && hotbarSlots > 0)
        {
            const int candidate = radialSlot(sample.radialX, sample.radialY, hotbarSlots);
            if (hotbarSelection < 0 || hotbarSelection >= hotbarSlots)
            {
                newSelection = candidate;
            }
            else if (candidate != hotbarSelection)
            {
                const float angle = std::atan2(sample.radialY, sample.radialX);
                const float distanceFromCurrent = std::fabs(wrapAngle(
                    angle - radialSlotCenter(hotbarSelection, hotbarSlots)));
                const float halfSector = kPi / hotbarSlots;
                if (distanceFromCurrent > halfSector + kRadialHysteresisRadians)
                {
                    newSelection = candidate;
                }
            }
        }
        if (newSelection != hotbarSelection)
        {
            hotbarSelection = newSelection;
            output.hotbarSelectionChanged = true;
        }

        if (!output.hotbarOpened && hotbarSelection >= 0
            && (primaryPressed || interactPressed))
        {
            output.hotbarActivated = true;
            output.hotbarActivationAlternate = sample.contextAlternate;
            primaryConsumedByHotbar = primaryPressed;
            interactConsumedByHotbar = interactPressed;
            hotbarOpen = false;
            output.hotbarClosed = true;
        }
    }

    output.hotbarOpen = hotbarOpen;
    output.hotbarSelection = hotbarSelection;
    output.context = sample.tabletVisible
        ? VrInputContext::Tablet
        : (hotbarOpen ? VrInputContext::HotbarRadial : VrInputContext::World);
    output.menuScrollY = output.context == VrInputContext::Tablet
        ? normalizedVrMenuScroll(sample.menuScrollY) : 0.f;

    // A world press must not resume after a tablet/radial briefly captures
    // input, and a tablet press must not become a world action after closing.
    // Cancel the old owner's held press on every context boundary; only a
    // fresh release/press cycle may establish a new owner.
    if (output.context != previousRoutedContext)
    {
        auto cancelCrossContextPress = [](bool held, PressOwner& owner, bool& blocked) {
            if (held && owner != PressOwner::None)
            {
                owner = PressOwner::None;
                blocked = true;
            }
        };
        cancelCrossContextPress(primary, primaryOwner, blockPrimaryUntilRelease);
        cancelCrossContextPress(interact, interactOwner, blockInteractUntilRelease);
        cancelCrossContextPress(leftGrip, leftGripOwner, blockLeftGripUntilRelease);
        cancelCrossContextPress(rightGrip, rightGripOwner, blockRightGripUntilRelease);
        cancelCrossContextPress(cancel, cancelOwner, blockCancelUntilRelease);
        cancelCrossContextPress(cast, castOwner, blockCastUntilRelease);
        cancelCrossContextPress(context, contextOwner, blockContextUntilRelease);
        cancelCrossContextPress(callout, calloutOwner, blockCalloutUntilRelease);
    }
    previousRoutedContext = output.context;

    // A press chooses an owner once.  Changing context while held never moves
    // the press to a different owner.
    if (primaryPressed)
    {
        primaryOwner = primaryConsumedByHotbar
            ? PressOwner::Hotbar
            : output.context == VrInputContext::Tablet
            ? PressOwner::Tablet
            : (output.context == VrInputContext::HotbarRadial
                ? PressOwner::Hotbar : PressOwner::World);
    }
    if (!primary)
    {
        primaryOwner = PressOwner::None;
    }
    if (interactPressed)
    {
        interactOwner = interactConsumedByHotbar
            ? PressOwner::Hotbar
            : output.context == VrInputContext::Tablet
            ? PressOwner::Tablet
            : (output.context == VrInputContext::HotbarRadial
                ? PressOwner::Hotbar : PressOwner::World);
    }
    if (!interact)
    {
        interactOwner = PressOwner::None;
    }
    // Grip is an optional empty-hand world interaction. A remains the
    // unconditional Interact control; a grip pressed while carrying an item
    // must be released before it can become an empty-hand interaction.
    if (leftGripPressed)
    {
        leftGripOwner = sample.leftHandEmpty && output.context == VrInputContext::World
            ? PressOwner::World : PressOwner::None;
    }
    if (!leftGrip || !sample.leftHandEmpty) leftGripOwner = PressOwner::None;
    if (rightGripPressed)
    {
        rightGripOwner = sample.rightHandEmpty && output.context == VrInputContext::World
            ? PressOwner::World : PressOwner::None;
    }
    if (!rightGrip || !sample.rightHandEmpty) rightGripOwner = PressOwner::None;

    auto ownerForContext = [&output]() {
        return output.context == VrInputContext::Tablet
            ? PressOwner::Tablet
            : (output.context == VrInputContext::HotbarRadial
                ? PressOwner::Hotbar : PressOwner::World);
    };
    if (cancelPressed)
    {
        cancelOwner = (cancelConsumedByHotbar || cancelOpensTablet || pausePressed)
            ? PressOwner::Hotbar : ownerForContext();
    }
    if (!cancel) cancelOwner = PressOwner::None;
    if (castPressed) castOwner = ownerForContext();
    if (!cast) castOwner = PressOwner::None;
    if (contextPressed) contextOwner = ownerForContext();
    if (!context) contextOwner = PressOwner::None;
    if (calloutPressed) calloutOwner = ownerForContext();
    if (!callout) calloutOwner = PressOwner::None;

    if (output.context != VrInputContext::Tablet || !sample.lockLocomotionWhileTablet)
    {
        output.moveX = sample.moveX;
        output.moveY = sample.moveY;
    }
    if (output.context == VrInputContext::World)
    {
        output.turnX = sample.turnX;
        output.primaryHeld = primary && primaryOwner == PressOwner::World;
        output.leftGripInteractHeld = leftGrip && sample.leftHandEmpty
            && leftGripOwner == PressOwner::World;
        output.rightGripInteractHeld = rightGrip && sample.rightHandEmpty
            && rightGripOwner == PressOwner::World;
        output.interactHeld = (interact && interactOwner == PressOwner::World)
            || output.leftGripInteractHeld || output.rightGripInteractHeld;
        output.castHeld = cast && castOwner == PressOwner::World;
        output.cancelHeld = cancel && cancelOwner == PressOwner::World
            && !pauseChordHeld;
        output.contextAlternateHeld = context && contextOwner == PressOwner::World
            && !pauseChordHeld;
        output.calloutHeld = callout && calloutOwner == PressOwner::World;
        output.defendValue = sample.defendValue;
    }
    else if (output.context == VrInputContext::Tablet)
    {
        // The inventory tablet is deliberately real-time.  Keep locomotion
        // and the off-hand Defend modifier available while the dominant hand
        // owns UI pointing, matching normal Barony multiplayer semantics.
        output.defendValue = sample.defendValue;
        output.uiPrimaryHeld = primary && primaryOwner == PressOwner::Tablet;
        output.uiConfirmHeld = interact && interactOwner == PressOwner::Tablet;
        output.uiCancelHeld = cancel && cancelOwner == PressOwner::Tablet
            && !pauseChordHeld;
        output.uiCancelPressed = cancelPressed && cancelOwner == PressOwner::Tablet
            && !pauseChordHeld;
        output.uiContextHeld = context && contextOwner == PressOwner::Tablet
            && !pauseChordHeld;
    }

    previousPrimary = primary;
    previousInteract = interact;
    previousLeftGrip = leftGrip;
    previousRightGrip = rightGrip;
    previousCancel = cancel;
    previousCast = cast;
    previousContext = context;
    previousCallout = callout;
    previousTabletToggle = tabletToggle;
    previousHotbarToggle = hotbarToggle;
    return output;
}
}
