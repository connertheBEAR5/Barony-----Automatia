#pragma once

struct framebuffer;

#if defined(AUTOMATIA_OPENXR)
struct XrPosef;
struct XrVector2f;
#endif

namespace AutomatiaVR
{
struct RenderTarget;

// Called around the existing Frame draw. Input and widget callbacks still run
// once; only the finished transparent surface is reused by the two XR eyes.
bool wantsInterfaceCapture();
void captureInterface(const framebuffer& source);
void renderInterface(const RenderTarget& target);
void recenterInterface();
// Invalidates frame/widget-derived rectangles during map and GUI teardown
// without destroying OpenGL resources owned by the live XR session.
void resetInterfaceCapture();
void shutdownInterface();

#if defined(AUTOMATIA_OPENXR)
// The right Touch controller uses this finite tablet plane as a mouse surface.
// It deliberately has no relationship to the world camera or player entity.
bool isTabletInterfaceVisible();
bool persistentHotbarEnabled();
void setPersistentHotbarEnabled(bool enabled);
float statusEffectUiScale();
void setStatusEffectUiScale(float scale);
bool pointInterface(const XrPosef& rayPose, XrVector2f& uv);
bool touchInterface(const XrPosef& controllerPose, XrVector2f& uv,
    float& signedDistanceMeters);
#endif
}
