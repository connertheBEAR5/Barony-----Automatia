#include "vr/vr_ui_math.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace
{
constexpr float kEpsilon = .0001f;

bool near(float left, float right)
{
    return std::fabs(left - right) <= kEpsilon;
}

void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "vr_ui_math_tests: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

XrQuaternionf yaw(float degrees)
{
    constexpr float radians = .017453292519943295f;
    const float half = degrees * radians * .5f;
    return { 0.f, std::sin(half), 0.f, std::cos(half) };
}

XrQuaternionf pitch(float degrees)
{
    constexpr float radians = .017453292519943295f;
    const float half = degrees * radians * .5f;
    return { std::sin(half), 0.f, 0.f, std::cos(half) };
}

XrQuaternionf roll(float degrees)
{
    constexpr float radians = .017453292519943295f;
    const float half = degrees * radians * .5f;
    return { 0.f, 0.f, std::sin(half), std::cos(half) };
}

XrQuaternionf multiply(const XrQuaternionf& a, const XrQuaternionf& b)
{
    return { a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
        a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
        a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w,
        a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z };
}
}

int main()
{
    using namespace AutomatiaVR::UiMath;
    const XrQuaternionf identity{ 0.f, 0.f, 0.f, 1.f };

    // A straight controller ray reaches the center of an unrotated tablet.
    const Panel tablet = panel(identity, 0.f, 0.f, 1.f, 1.f, 1.f);
    XrPosef ray{};
    ray.orientation = identity;
    XrVector2f uv{};
    require(intersect(tablet, ray, uv), "center ray must hit tablet");
    require(near(uv.x, .5f) && near(uv.y, .5f), "center ray must map to center UI coordinate");

    ray.position.x = .25f;
    require(intersect(tablet, ray, uv), "offset ray must hit tablet");
    require(near(uv.x, .75f) && near(uv.y, .5f), "tablet pointer uses top-left UI coordinates");

    // The same finite-depth panel seen by the two IPD-separated eyes must have
    // opposite horizontal eye-space offsets, not a per-eye stretched surface.
    const XrVector3f panelCenter{ 0.f, 0.f, -1.f };
    XrPosef leftEye{};
    leftEye.orientation = identity;
    leftEye.position.x = -.032f;
    XrPosef rightEye = leftEye;
    rightEye.position.x = .032f;
    const XrVector3f leftPoint = eyePoint(leftEye, panelCenter);
    const XrVector3f rightPoint = eyePoint(rightEye, panelCenter);
    require(near(leftPoint.x, .032f) && near(rightPoint.x, -.032f),
        "stereo panel eye offsets must be equal and opposite");
    require(near(leftPoint.z, -1.f) && near(rightPoint.z, -1.f),
        "stereo panel must retain its finite depth");

    // A pitch-only HMD movement never rotates the gameplay HUD anchor. This
    // keeps the hotbar centered on horizontal head direction while looking up.
    const XrQuaternionf pitchOnly = pitch(35.f);
    const XrQuaternionf horizon = yawOnly(pitchOnly);
    const XrVector3f horizonForward = rotate(horizon, { 0.f, 0.f, -1.f });
    require(near(horizonForward.x, 0.f) && near(horizonForward.y, 0.f)
            && near(horizonForward.z, -1.f),
        "pitch must not rotate the yaw-locked HUD anchor");

    const XrQuaternionf tiltedStart = multiply(yaw(40.f), multiply(pitch(28.f), roll(-23.f)));
    const XrQuaternionf startupOrigin = yawOnly(tiltedStart);
    const XrVector3f startupUp = rotate(startupOrigin, { 0.f, 1.f, 0.f });
    require(near(startupUp.x, 0.f) && near(startupUp.y, 1.f) && near(startupUp.z, 0.f),
        "startup tracking origin must never inherit headset pitch or roll");
    require(near(rotate(yawOnly(pitch(90.f)), { 0.f, 1.f, 0.f }).y, 1.f),
        "a vertical initial view must leave the world upright");

    // The controller ray and the tablet move together under recentered yaw.
    const XrQuaternionf quarterTurn = yaw(90.f);
    const Panel turnedTablet = panel(quarterTurn, 0.f, 0.f, 1.f, 1.f, 1.f);
    ray = {};
    ray.orientation = quarterTurn;
    require(intersect(turnedTablet, ray, uv), "recentered controller ray must hit recentered tablet");
    require(near(uv.x, .5f) && near(uv.y, .5f), "recentered tablet hit remains centered");

    // Direct touch uses the controller tip's physical proximity, not its ray
    // angle. A sideways-facing controller whose tip is at the panel center is
    // still a valid poke, while a distant palm cannot press it.
    XrPosef direct{};
    direct.orientation = yaw(90.f);
    direct.position = { .09f, 0.f, -1.f };
    float touchDepth = 0.f;
    require(touch(tablet, direct, .09f, .05f, uv, touchDepth),
        "controller tip near tablet must enter direct-touch mode");
    require(near(uv.x, .5f) && near(uv.y, .5f),
        "direct controller tip maps to tablet center");
    direct.position.z = -.8f;
    require(!touch(tablet, direct, .09f, .05f, uv, touchDepth),
        "distant controller body must not touch tablet");

    return EXIT_SUCCESS;
}
