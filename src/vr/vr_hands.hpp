#pragma once

#include "main.hpp"

#if defined(AUTOMATIA_OPENXR)
#include <openxr/openxr.h>
#endif

struct view_t;

#if defined(AUTOMATIA_OPENXR)
namespace AutomatiaVR
{
// Draw render-only controller hands/items into the active OpenXR eye. The
// entities are never inserted into the game map or network simulation.
void renderTrackedHands(view_t& camera, const mat4x4_t& neutralWorldToView,
    const XrPosef& headPose);
// Desktop peers call this after their normal entity pass so tracked hands from
// VR party members are visible in mixed VR/non-VR multiplayer sessions.
void renderRemoteTrackedHands(view_t& camera);
float handModelScale();
void setHandModelScale(float scale);
float heldItemModelScale();
void setHeldItemModelScale(float scale);
}
#endif
