#pragma once

#include <array>
#include <cstddef>

namespace AutomatiaVR
{
namespace Gestures
{
struct Vec3
{
    float x = 0.f;
    float y = 0.f;
    float z = 0.f;
};

struct HandSample
{
    Vec3 position{};
    bool valid = false;
};

struct Input
{
    HandSample left{};
    HandSample right{};
    bool dominantLeft = false;
    bool meleeEquipped = false;
    bool shieldEquipped = false;
    bool primaryButtonHeld = false;
    bool gameplayAvailable = false;
    double timeSeconds = 0.0;
};

struct Output
{
    bool unchargedAttack = false;
    bool shieldRaised = false;
    bool spellCircleActive = false;
    bool castPreparedSpell = false;
};

// Converts tracked hand motion into short pulses for Barony's existing
// Attack/Defend/Cast actions. It deliberately contains no game state so the
// recognizer is deterministic and can be characterized without OpenXR.
class Recognizer
{
public:
    Output update(const Input& input);
    void reset();

private:
    struct MotionState
    {
        Vec3 previous{};
        Vec3 filteredVelocity{};
        bool valid = false;
        float filteredSpeed = 0.f;
        float swingTravel = 0.f;
        bool swingArmed = true;
    };

    static constexpr std::size_t kCircleCapacity = 48;
    std::array<Vec3, kCircleCapacity> circlePoints{};
    std::size_t circleCount = 0;
    MotionState hands[2]{};
    double previousTime = 0.0;
    double lastSwingTime = -10.0;
    double lastCastTime = -10.0;
    bool shieldLatched = false;
};
}
}
