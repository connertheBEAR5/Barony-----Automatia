#include "vr/vr_actions.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "vr_controls_tests: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

AutomatiaVR::VrRoutedInputFrame settle(
    AutomatiaVR::VrActionRouter& router,
    AutomatiaVR::VrSemanticInputSample& sample)
{
    router.update(sample, 10);
    return router.update(sample, 10);
}
}

int main()
{
    using namespace AutomatiaVR;
    VrActionRouter router;
    VrSemanticInputSample input{};
    input.sessionFocused = true;
    auto frame = settle(router, input);
    require(frame.context == VrInputContext::World, "focused input starts in world context");

    input.turnX = .8f;
    frame = router.update(input, 10);
    require(frame.turnX == .8f, "right stick turns while radial is closed");

    input.hotbarToggle = true;
    frame = router.update(input, 10);
    require(frame.hotbarOpened && frame.hotbarOpen, "right stick click opens radial once");
    require(frame.turnX == 0.f, "radial owns right stick instead of turning");
    input.hotbarToggle = false;
    frame = router.update(input, 10);
    require(frame.hotbarOpen, "releasing stick click does not close radial");

    input.radialX = 1.f;
    input.radialY = 0.f;
    frame = router.update(input, 10);
    require(frame.hotbarSelection >= 0 && frame.hotbarSelection < 10,
        "radial deflection highlights one of ten slots");
    require(!frame.hotbarActivated, "highlighting never auto-activates a slot");
    input.radialX = 0.f;
    input.radialY = 0.f;
    frame = router.update(input, 10);
    require(!frame.hotbarActivated, "returning stick to center never auto-activates");

    input.radialX = 1.f;
    frame = router.update(input, 10);
    const int selected = frame.hotbarSelection;
    input.contextAlternate = true;
    input.primaryValue = 1.f;
    frame = router.update(input, 10);
    require(frame.hotbarActivated && frame.hotbarClosed,
        "fresh trigger explicitly activates highlighted slot");
    require(frame.hotbarSelection == selected, "activation reports the highlighted slot");
    require(frame.hotbarActivationAlternate, "Y/context modifier accompanies activation");
    require(!frame.primaryHeld, "hotbar confirm cannot leak into world primary action");

    input.primaryValue = 0.f;
    input.contextAlternate = false;
    input.radialX = 0.f;
    input.hotbarToggle = true;
    router.update(input, 10);
    input.hotbarToggle = false;
    input.radialX = -1.f;
    frame = router.update(input, 10);
    require(frame.hotbarOpen, "radial reopened for cancel test");
    input.cancel = true;
    frame = router.update(input, 10);
    require(frame.hotbarClosed && !frame.hotbarActivated, "B cancels without activation");
    input.cancel = false;

    input.hotbarToggle = true;
    router.update(input, 10);
    input.hotbarToggle = false;
    input.radialY = 1.f;
    frame = router.update(input, 10);
    require(frame.hotbarOpen && frame.hotbarSelection >= 0,
        "radial reopened for A confirm test");
    input.interact = true;
    frame = router.update(input, 10);
    require(frame.hotbarActivated && !frame.interactHeld,
        "A confirms radial without leaking world interact");
    input.interact = false;
    input.radialY = 0.f;

    input.hotbarToggle = true;
    router.update(input, 10);
    input.hotbarToggle = false;
    frame = router.update(input, 10);
    require(frame.hotbarOpen, "radial reopened for toggle-close test");
    input.hotbarToggle = true;
    frame = router.update(input, 10);
    require(frame.hotbarClosed && !frame.hotbarActivated,
        "right-stick click closes radial without activation");
    input.hotbarToggle = false;
    router.update(input, 10);

    input.hotbarToggle = true;
    router.update(input, 10);
    input.hotbarToggle = false;
    input.hotbarAvailable = false;
    frame = router.update(input, 10);
    require(frame.hotbarClosed && !frame.hotbarOpen,
        "controller pose loss closes the radial without activation");
    input.hotbarAvailable = true;

    input.tabletVisible = true;
    input.primaryValue = 1.f;
    frame = router.update(input, 10);
    require(frame.context == VrInputContext::Tablet, "visible tablet owns input context");
    require(!frame.primaryHeld, "held trigger crossing into tablet cannot attack");
    input.primaryValue = 0.f;
    router.update(input, 10);
    input.primaryValue = 1.f;
    frame = router.update(input, 10);
    require(frame.uiPrimaryHeld && !frame.primaryHeld,
        "fresh tablet trigger belongs exclusively to UI");
    input.moveY = .75f;
    input.defendValue = .8f;
    frame = router.update(input, 10);
    require(frame.moveY == .75f && frame.defendValue == .8f,
        "real-time tablet preserves locomotion and Defend by policy");
    input.lockLocomotionWhileTablet = true;
    frame = router.update(input, 10);
    require(frame.moveY == 0.f && frame.defendValue == .8f,
        "tablet locomotion lock does not disable Defend");
    input.lockLocomotionWhileTablet = false;

    input.menuScrollY = .24f;
    frame = router.update(input, 10);
    require(frame.menuScrollY == 0.f,
        "right-stick drift inside deadzone does not scroll tablet UI");
    input.menuScrollY = .75f;
    frame = router.update(input, 10);
    require(frame.menuScrollY > .6f && frame.turnX == 0.f,
        "right stick scrolls only the tablet and does not turn");
    input.tabletVisible = false;
    frame = router.update(input, 10);
    require(frame.menuScrollY == 0.f,
        "gameplay context never receives UI scrolling");
    require(normalizedVrMenuScroll(.24f) == 0.f,
        "shared menu-scroll helper rejects thumbstick drift");
    require(normalizedVrMenuScroll(.75f) > .6f
            && normalizedVrMenuScroll(-.75f) < -.6f,
        "shared menu-scroll helper normalizes both directions");
    require(clampVrMenuScroll(20.f, -50.f, 100.f) == 0.f,
        "production menu-scroll clamp holds the lower bound");
    require(clampVrMenuScroll(80.f, 50.f, 100.f) == 100.f,
        "production menu-scroll clamp holds the upper bound");
    input.tabletVisible = true;
    input.menuScrollY = 0.f;

    input.sessionFocused = false;
    frame = router.update(input, 10);
    require(frame.context == VrInputContext::Unavailable, "focus loss disables routing");
    input.tabletVisible = false;
    input.sessionFocused = true;
    frame = router.update(input, 10);
    require(!frame.primaryHeld, "held trigger does not resume after focus return");
    input.primaryValue = 0.f;
    router.update(input, 10);
    input.primaryValue = 1.f;
    frame = router.update(input, 10);
    require(frame.primaryHeld, "fresh trigger press works after focus return");

    input.primaryValue = 0.f;
    input.loading = true;
    frame = router.update(input, 10);
    require(frame.context == VrInputContext::Loading && frame.moveY == 0.f
            && frame.defendValue == 0.f,
        "loading owns all controls and clears held gameplay actions");
    input.cast = true;
    frame = router.update(input, 10);
    input.loading = false;
    frame = router.update(input, 10);
    require(!frame.castHeld, "held Cast cannot leak out of loading");
    input.cast = false;
    router.update(input, 10);
    input.cast = true;
    frame = router.update(input, 10);
    require(frame.castHeld, "fresh Cast works after loading");
    input.cast = false;
    input.moveY = 0.f;
    input.defendValue = 0.f;
    router.update(input, 10);

    input.tabletToggle = true;
    frame = router.update(input, 10);
    require(frame.tabletTogglePressed, "menu action emits one tablet-toggle edge");
    frame = router.update(input, 10);
    require(!frame.tabletTogglePressed, "held menu action does not repeat");

    // A held world press must not resume after briefly visiting another
    // context. This was a real click-through path when a tablet closed.
    router.reset();
    input = VrSemanticInputSample{};
    input.sessionFocused = true;
    settle(router, input);
    input.primaryValue = 1.f;
    frame = router.update(input, 10);
    require(frame.primaryHeld, "fresh world trigger starts world primary");
    input.tabletVisible = true;
    frame = router.update(input, 10);
    require(!frame.primaryHeld && !frame.uiPrimaryHeld,
        "entering tablet cancels a world-owned held trigger");
    input.tabletVisible = false;
    frame = router.update(input, 10);
    require(!frame.primaryHeld, "closing tablet cannot resume held world trigger");
    input.primaryValue = 0.f;
    router.update(input, 10);
    input.primaryValue = 1.f;
    frame = router.update(input, 10);
    require(frame.primaryHeld, "fresh world trigger works after tablet transition");

    input.hotbarToggle = true;
    frame = router.update(input, 10);
    require(frame.hotbarOpen && !frame.primaryHeld,
        "opening radial cancels a world-owned held trigger");
    input.hotbarToggle = false;
    router.update(input, 10);
    input.hotbarToggle = true;
    frame = router.update(input, 10);
    require(frame.hotbarClosed && !frame.primaryHeld,
        "closing radial cannot resume held world trigger");
    input.primaryValue = 0.f;
    input.hotbarToggle = false;
    router.update(input, 10);
    input.primaryValue = 1.f;
    frame = router.update(input, 10);
    require(frame.primaryHeld, "fresh trigger works after radial transition");
    input.primaryValue = 0.f;
    input.cancel = true;
    frame = router.update(input, 10);
    require(frame.cancelHeld && !frame.uiCancelHeld,
        "B reaches Barony's world cancel semantics outside the radial and tablet");

    // Quest left Menu is reserved by SteamVR. World B must open inventory,
    // but not cancel a callout or click through after the tablet appears.
    router.reset();
    input = VrSemanticInputSample{};
    input.sessionFocused = true;
    input.worldCancelOpensTablet = true;
    settle(router, input);
    input.cancel = true;
    frame = router.update(input, 10);
    require(frame.tabletTogglePressed && !frame.cancelHeld,
        "world B opens inventory without also sending MenuCancel");
    input.tabletVisible = true;
    frame = router.update(input, 10);
    require(!frame.uiCancelHeld && !frame.uiCancelPressed,
        "held B cannot close inventory immediately after opening it");
    input.cancel = false;
    router.update(input, 10);
    input.cancel = true;
    frame = router.update(input, 10);
    require(frame.uiCancelPressed && frame.uiCancelHeld,
        "a fresh B press in the tablet can close inventory or back out");

    input.cancel = false;
    router.update(input, 10);
    input.contextAlternate = true;
    input.cancel = true;
    frame = router.update(input, 10);
    require(frame.pausePressed && !frame.uiCancelHeld && !frame.uiContextHeld
            && !frame.tabletTogglePressed,
        "Y+B pauses without closing inventory, right-clicking or opening another tablet");

    router.reset();
    input = VrSemanticInputSample{};
    input.sessionFocused = true;
    input.tabletVisible = true;
    settle(router, input);
    input.cancel = true;
    frame = router.update(input, 10);
    require(!frame.pausePressed, "B alone remains inventory/back");
    input.contextAlternate = true;
    frame = router.update(input, 10);
    require(frame.pausePressed && !frame.uiCancelHeld && !frame.uiContextHeld,
        "Y+B pauses when B is pressed before Y as well");

    router.reset();
    input = VrSemanticInputSample{};
    input.sessionFocused = true;
    input.pregame = true;
    input.tabletVisible = true;
    input.hotbarAvailable = false;
    settle(router, input);
    input.hotbarToggle = true;
    frame = router.update(input, 10);
    require(frame.menuStartPressed && !frame.hotbarOpened,
        "right-stick click confirms pregame Ready without opening hotbar");

    // Both empty hands may use the existing world Interact action, but a
    // grip already held on equipment cannot become an interaction on unequip.
    router.reset();
    input = VrSemanticInputSample{};
    input.sessionFocused = true;
    settle(router, input);
    input.leftHandEmpty = true;
    input.leftGripValue = 1.f;
    frame = router.update(input, 10);
    require(frame.leftGripInteractHeld && frame.interactHeld
            && !frame.rightGripInteractHeld,
        "left empty-hand grip drives world Interact");
    input.leftHandEmpty = false;
    frame = router.update(input, 10);
    require(!frame.interactHeld, "equipping the gripping hand stops Interact");
    input.leftHandEmpty = true;
    frame = router.update(input, 10);
    require(!frame.interactHeld,
        "a held grip cannot restart Interact when the hand becomes empty again");
    input.leftGripValue = 0.f;
    router.update(input, 10);
    input.rightHandEmpty = true;
    input.rightGripValue = 1.f;
    frame = router.update(input, 10);
    require(frame.rightGripInteractHeld && frame.interactHeld,
        "right empty-hand grip drives world Interact");
    input.tabletVisible = true;
    frame = router.update(input, 10);
    require(!frame.interactHeld && !frame.uiConfirmHeld,
        "grip crossing into tablet cannot click UI or interact through it");
    input.tabletVisible = false;
    frame = router.update(input, 10);
    require(!frame.interactHeld, "held tablet grip cannot click into the world");
    input.rightGripValue = 0.f;
    router.update(input, 10);
    input.rightHandEmpty = false;
    input.rightGripValue = 1.f;
    frame = router.update(input, 10);
    require(!frame.interactHeld, "occupied right hand grip is not Interact");
    input.rightHandEmpty = true;
    frame = router.update(input, 10);
    require(!frame.interactHeld, "unequipping while right grip is held needs a new press");
    input.rightGripValue = 0.f;
    router.update(input, 10);
    input.interact = true;
    frame = router.update(input, 10);
    require(frame.interactHeld,
        "A remains available for Interact even when both hands are occupied");

    return EXIT_SUCCESS;
}
