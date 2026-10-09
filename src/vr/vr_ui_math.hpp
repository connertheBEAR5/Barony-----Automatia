#pragma once

#include <openxr/openxr.h>
#include <cmath>

namespace AutomatiaVR { namespace UiMath {
constexpr float radians = 0.017453292519943295f;

inline XrQuaternionf inverse(const XrQuaternionf& q)
{
    return { -q.x, -q.y, -q.z, q.w };
}

inline XrVector3f rotate(const XrQuaternionf& q, const XrVector3f& v)
{
    const XrVector3f t{ 2.f * (q.y*v.z - q.z*v.y),
        2.f * (q.z*v.x - q.x*v.z), 2.f * (q.x*v.y - q.y*v.x) };
    return { v.x + q.w*t.x + q.y*t.z - q.z*t.y,
        v.y + q.w*t.y + q.z*t.x - q.x*t.z,
        v.z + q.w*t.z + q.x*t.y - q.y*t.x };
}

inline XrVector3f eyePoint(const XrPosef& eye, const XrVector3f& point)
{
    return rotate(inverse(eye.orientation), { point.x - eye.position.x,
        point.y - eye.position.y, point.z - eye.position.z });
}

inline XrQuaternionf yawOnly(const XrQuaternionf& q)
{
    const auto forward = rotate(q, { 0.f, 0.f, -1.f });
    if (forward.x * forward.x + forward.z * forward.z < .000001f)
    {
        return { 0.f, 0.f, 0.f, 1.f };
    }
    const float yaw = std::atan2(-forward.x, -forward.z);
    return { 0.f, std::sin(yaw * .5f), 0.f, std::cos(yaw * .5f) };
}

// Plane is in meters, +Y up, -Z forward, with its normal facing the viewer.
struct Panel
{
    XrVector3f center;
    XrVector3f right;
    XrVector3f up;
};

inline Panel panel(const XrQuaternionf& anchor, float x, float elevationDegrees,
    float distance, float width, float aspect)
{
    const float angle = elevationDegrees * radians;
    return { rotate(anchor, { x, distance * std::sin(angle), -distance * std::cos(angle) }),
        rotate(anchor, { width * .5f, 0.f, 0.f }),
        rotate(anchor, { 0.f, width * .5f / aspect * std::cos(angle),
            width * .5f / aspect * std::sin(angle) }) };
}

// Head-locked HUD elements must follow both the HMD orientation and its
// room-scale position.  The quaternion-only overload remains useful for
// world-anchored tablet panels whose origin is intentionally stationary.
inline Panel panel(const XrPosef& anchor, float x, float elevationDegrees,
    float distance, float width, float aspect)
{
    Panel result = panel(anchor.orientation, x, elevationDegrees,
        distance, width, aspect);
    result.center.x += anchor.position.x;
    result.center.y += anchor.position.y;
    result.center.z += anchor.position.z;
    return result;
}

inline float dot(const XrVector3f& a, const XrVector3f& b)
{
    return a.x*b.x + a.y*b.y + a.z*b.z;
}

// Used by the tracked controller pointer. Output is the original UI's
// normalized top-left coordinates, so existing widget hit testing still works.
inline bool intersect(const Panel& p, const XrPosef& ray, XrVector2f& uv)
{
    const auto direction = rotate(ray.orientation, { 0.f, 0.f, -1.f });
    const XrVector3f normal{ p.right.y*p.up.z - p.right.z*p.up.y,
        p.right.z*p.up.x - p.right.x*p.up.z, p.right.x*p.up.y - p.right.y*p.up.x };
    const float denominator = dot(direction, normal);
    if (denominator >= -.000001f) return false;
    const XrVector3f delta{ p.center.x - ray.position.x,
        p.center.y - ray.position.y, p.center.z - ray.position.z };
    const float distance = dot(delta, normal) / denominator;
    if (distance <= 0.f) return false;
    const XrVector3f hit{ ray.position.x + distance*direction.x - p.center.x,
        ray.position.y + distance*direction.y - p.center.y,
        ray.position.z + distance*direction.z - p.center.z };
    uv = { .5f + .5f * dot(hit, p.right) / dot(p.right, p.right),
        .5f - .5f * dot(hit, p.up) / dot(p.up, p.up) };
    return uv.x >= 0.f && uv.x <= 1.f && uv.y >= 0.f && uv.y <= 1.f;
}

// Projects only the controller's forward tip onto a finite panel. This is
// deliberately different from ray intersection: direct-touch ownership is
// granted only when the physical tip is within maxDistanceMeters of the
// tablet plane, irrespective of controller pointing angle. signedDistance is
// positive on the viewer side and negative after the tip pokes through.
inline bool touch(const Panel& p, const XrPosef& controller, float tipLengthMeters,
    float maxDistanceMeters, XrVector2f& uv, float& signedDistance)
{
    const auto tipOffset = rotate(controller.orientation, { 0.f, 0.f, -tipLengthMeters });
    const XrVector3f tip{ controller.position.x + tipOffset.x,
        controller.position.y + tipOffset.y, controller.position.z + tipOffset.z };
    const XrVector3f normal{ p.right.y*p.up.z - p.right.z*p.up.y,
        p.right.z*p.up.x - p.right.x*p.up.z, p.right.x*p.up.y - p.right.y*p.up.x };
    const float normalLengthSquared = dot(normal, normal);
    if (normalLengthSquared <= .0000001f) return false;
    const XrVector3f delta{ tip.x - p.center.x, tip.y - p.center.y, tip.z - p.center.z };
    signedDistance = dot(delta, normal) / std::sqrt(normalLengthSquared);
    if (std::fabs(signedDistance) > maxDistanceMeters) return false;
    uv = { .5f + .5f * dot(delta, p.right) / dot(p.right, p.right),
        .5f - .5f * dot(delta, p.up) / dot(p.up, p.up) };
    return uv.x >= 0.f && uv.x <= 1.f && uv.y >= 0.f && uv.y <= 1.f;
}
} }
