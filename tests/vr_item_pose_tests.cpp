#include "vr/vr_item_pose.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace
{
constexpr float kEpsilon = .0001f;

void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "vr_item_pose_tests: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool near(float left, float right)
{
    return std::fabs(left - right) <= kEpsilon;
}
}

int main()
{
    using AutomatiaVR::ItemPoses::focalForGripPoint;

    // Representative first-person sword: the grip sits high on voxel Z, near
    // the handle, rather than at the geometric center of the whole weapon.
    constexpr std::array<float, 3> grip{ .5f, .5f, .82f };
    constexpr std::array<float, 3> swordSize{ 8.f, 5.f, 28.f };
    constexpr float scale = .2964f;
    const auto focal = focalForGripPoint(grip, swordSize, scale);
    const std::array<float, 3> point{
        (grip[0] - .5f) * swordSize[0],
        (grip[1] - .5f) * swordSize[1],
        (grip[2] - .5f) * swordSize[2] };

    // Reconstruct glDrawVoxel's render-axis translation. The configured grip
    // must land exactly on the tracked controller origin on every axis.
    require(near(point[0] * scale + focal[0] * 2.f, 0.f),
        "grip anchor must cancel voxel X displacement");
    require(near(point[1] * scale - focal[2] * 2.f, 0.f),
        "grip anchor must cancel voxel Y displacement");
    require(near(point[2] * scale + focal[1] * 2.f, 0.f),
        "grip anchor must cancel voxel Z displacement");
    require(focal[1] < 0.f,
        "a high-Z weapon handle must shift the blade away from the controller");

    const auto centered = focalForGripPoint({ .5f, .5f, .5f }, swordSize, scale);
    require(near(centered[0], 0.f) && near(centered[1], 0.f)
            && near(centered[2], 0.f),
        "a centered grip must retain a zero focal offset");
    return EXIT_SUCCESS;
}
