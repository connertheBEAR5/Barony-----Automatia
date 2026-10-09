#include "vr/vr_gestures.hpp"

#include <algorithm>
#include <cmath>

namespace AutomatiaVR
{
namespace Gestures
{
namespace
{
constexpr float kPi = 3.14159265358979323846f;

Vec3 subtract(const Vec3& a, const Vec3& b)
{
    return { a.x - b.x, a.y - b.y, a.z - b.z };
}

Vec3 scale(const Vec3& value, float amount)
{
    return { value.x * amount, value.y * amount, value.z * amount };
}

Vec3 add(const Vec3& a, const Vec3& b)
{
    return { a.x + b.x, a.y + b.y, a.z + b.z };
}

float length(const Vec3& value)
{
    return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
}
}

void Recognizer::reset()
{
    circleCount = 0;
    hands[0] = {};
    hands[1] = {};
    previousTime = 0.0;
    lastSwingTime = -10.0;
    lastCastTime = -10.0;
    shieldLatched = false;
}

Output Recognizer::update(const Input& input)
{
    Output output{};
    double dt = previousTime > 0.0 ? input.timeSeconds - previousTime : 0.0;
    previousTime = input.timeSeconds;
    if (dt <= 0.001 || dt > 0.15)
    {
        hands[0].valid = false;
        hands[1].valid = false;
        circleCount = 0;
        dt = 0.0;
    }

    const HandSample samples[2]{ input.left, input.right };
    for (int hand = 0; hand < 2; ++hand)
    {
        auto& motion = hands[hand];
        if (samples[hand].valid && motion.valid && dt > 0.0)
        {
            const Vec3 delta = subtract(samples[hand].position, motion.previous);
            const Vec3 velocity = scale(delta, 1.f / static_cast<float>(dt));
            motion.filteredVelocity = add(scale(motion.filteredVelocity, .55f),
                scale(velocity, .45f));
            motion.filteredSpeed = length(motion.filteredVelocity);
            if (motion.filteredSpeed > .35f)
            {
                motion.swingTravel = std::min(.40f,
                    motion.swingTravel + length(delta));
            }
            if (motion.filteredSpeed < .45f)
            {
                motion.swingArmed = true;
                motion.swingTravel = 0.f;
            }
        }
        else
        {
            motion.filteredVelocity = {};
            motion.filteredSpeed = 0.f;
            motion.swingTravel = 0.f;
            motion.swingArmed = true;
        }
        motion.previous = samples[hand].position;
        motion.valid = samples[hand].valid;
    }

    if (!input.gameplayAvailable)
    {
        circleCount = 0;
        shieldLatched = false;
        return output;
    }

    const int dominant = input.dominantLeft ? 0 : 1;
    const int offhand = dominant == 0 ? 1 : 0;
    const bool armsForward = input.left.valid && input.right.valid
        && input.left.position.z < -.20f && input.right.position.z < -.20f
        && input.left.position.y > -.55f && input.right.position.y > -.55f
        && length(subtract(input.left.position, input.right.position)) > .25f;
    output.spellCircleActive = armsForward;

    auto& dominantMotion = hands[dominant];
    const float swingPlaneSpeed = std::sqrt(
        dominantMotion.filteredVelocity.x * dominantMotion.filteredVelocity.x
        + dominantMotion.filteredVelocity.y * dominantMotion.filteredVelocity.y);
    if (input.primaryButtonHeld)
    {
        // Trigger owns charged attacks. Require the hand to settle before a
        // later physical swing can arm, preventing release recoil from firing.
        dominantMotion.swingArmed = false;
        dominantMotion.swingTravel = 0.f;
    }
    if (input.meleeEquipped && !input.primaryButtonHeld && !armsForward
        && samples[dominant].valid
        && dominantMotion.swingArmed
        && dominantMotion.filteredSpeed >= 1.25f
        && swingPlaneSpeed >= .85f
        && dominantMotion.swingTravel >= .12f
        && input.timeSeconds - lastSwingTime >= .32)
    {
        output.unchargedAttack = true;
        lastSwingTime = input.timeSeconds;
        dominantMotion.swingArmed = false;
        dominantMotion.swingTravel = 0.f;
    }

    if (input.shieldEquipped && samples[offhand].valid)
    {
        // The recentered tracking origin is at the head. A shield must be both
        // forward and away from the torso; hysteresis prevents defend flicker.
        const Vec3& p = samples[offhand].position;
        const bool raise = p.z < (shieldLatched ? -.19f : -.26f)
            && p.y > -.58f && p.y < .32f;
        shieldLatched = raise;
        output.shieldRaised = raise;
    }
    else
    {
        shieldLatched = false;
    }

    if (!armsForward || input.timeSeconds - lastCastTime < .75)
    {
        circleCount = 0;
        return output;
    }

    const Vec3 point = samples[dominant].position;
    if (circleCount == 0 || length(subtract(point, circlePoints[circleCount - 1])) >= .012f)
    {
        if (circleCount == kCircleCapacity)
        {
            std::move(circlePoints.begin() + 1, circlePoints.end(), circlePoints.begin());
            --circleCount;
        }
        circlePoints[circleCount++] = point;
    }
    if (circleCount < 12) return output;

    Vec3 center{};
    for (std::size_t i = 0; i < circleCount; ++i)
    {
        center.x += circlePoints[i].x;
        center.y += circlePoints[i].y;
    }
    center.x /= static_cast<float>(circleCount);
    center.y /= static_cast<float>(circleCount);

    float averageRadius = 0.f;
    float minRadius = 100.f;
    float maxRadius = 0.f;
    float angularTravel = 0.f;
    float pathLength = 0.f;
    float previousAngle = 0.f;
    for (std::size_t i = 0; i < circleCount; ++i)
    {
        const float dx = circlePoints[i].x - center.x;
        const float dy = circlePoints[i].y - center.y;
        const float radius = std::sqrt(dx * dx + dy * dy);
        averageRadius += radius;
        minRadius = std::min(minRadius, radius);
        maxRadius = std::max(maxRadius, radius);
        const float angle = std::atan2(dy, dx);
        if (i > 0)
        {
            float delta = angle - previousAngle;
            while (delta > kPi) delta -= 2.f * kPi;
            while (delta < -kPi) delta += 2.f * kPi;
            angularTravel += std::fabs(delta);
            pathLength += length(subtract(circlePoints[i], circlePoints[i - 1]));
        }
        previousAngle = angle;
    }
    averageRadius /= static_cast<float>(circleCount);
    const bool roundEnough = averageRadius >= .075f && averageRadius <= .32f
        && maxRadius - minRadius <= averageRadius * .85f;
    if (roundEnough && angularTravel >= 5.15f && pathLength >= .42f)
    {
        output.castPreparedSpell = true;
        lastCastTime = input.timeSeconds;
        circleCount = 0;
    }
    return output;
}
}
}
