#pragma once

#include <array>

namespace AutomatiaVR
{
namespace ItemPoses
{
struct Transform
{
    // Controller-local metres: +X right, +Y up, -Z forward.
    std::array<float, 3> positionMeters{};
    // Controller-local X, Y and Z corrections in degrees. These are composed
    // before the OpenXR grip orientation instead of being added to world Euler
    // angles after the fact.
    std::array<float, 3> rotationDegrees{};
    // Existing voxel focal coordinates, applied before model scale.
    std::array<float, 3> focal{};
    // Controller-local direction from the handle toward the usable end of an
    // equipped item, plus its face/up direction. Bare hands retain the legacy
    // +X/+Y interpretation; equipped first-person item models are authored
    // lengthwise on voxel Z and are converted by the renderer.
    std::array<float, 3> modelForward{ 0.f, 0.f, -1.f };
    std::array<float, 3> modelUp{ 0.f, 1.f, 0.f };
    // Normalized point inside the voxel bounds that must coincide with the
    // OpenXR grip origin. This gives mods a model-independent handle anchor.
    std::array<float, 3> gripPoint{ .5f, .5f, .5f };
    bool useGripPoint = false;
    float scale = 1.f;
};

// Convert a normalized point inside a voxel model into Barony focal offsets
// that place that exact point at the entity/controller origin. glDrawVoxel's
// focal translation is not multiplied by model scale and maps focal (x,y,z)
// onto render axes (x,z,-y), hence the half-scale conversion below.
inline std::array<float, 3> focalForGripPoint(
    const std::array<float, 3>& gripPoint,
    const std::array<float, 3>& modelSize, float modelScale)
{
    const float pointX = (gripPoint[0] - .5f) * modelSize[0];
    const float pointY = (gripPoint[1] - .5f) * modelSize[1];
    const float pointZ = (gripPoint[2] - .5f) * modelSize[2];
    return { -.5f * modelScale * pointX,
        -.5f * modelScale * pointZ,
        .5f * modelScale * pointY };
}

// Checks source path, modification time, and size periodically so a mod or
// developer can tune the PHYSFS-visible vr_hand_items.json without restarting.
void updateConfiguration();
Transform resolve(bool equipped, int itemType, int category, int model,
    bool rightHand, const char* interactionProfile = nullptr);
}
}
