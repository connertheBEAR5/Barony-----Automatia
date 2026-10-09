#include "vr/vr_gestures.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace AutomatiaVR::Gestures;

static void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "vr_gestures_tests: " << message << '\n';
        std::exit(1);
    }
}

int main()
{
    Recognizer recognizer;
    Input input{};
    input.gameplayAvailable = true;
    input.meleeEquipped = true;
    input.right.valid = true;
    input.right.position = { .2f, -.2f, -.3f };
    input.timeSeconds = 1.0;
    recognizer.update(input);
    input.right.position.x += .18f;
    input.timeSeconds += .05;
    require(recognizer.update(input).unchargedAttack, "fast dominant-hand motion should attack");
    input.right.position.x += .18f;
    input.timeSeconds += .05;
    require(!recognizer.update(input).unchargedAttack,
        "one physical swing must not generate repeated attacks before settling");
    input.primaryButtonHeld = true;
    input.right.position.x += .18f;
    input.timeSeconds += .5;
    require(!recognizer.update(input).unchargedAttack, "trigger-owned charge must suppress swing gesture");

    input.primaryButtonHeld = false;
    input.right.position.x += .005f;
    input.timeSeconds += .05;
    require(!recognizer.update(input).unchargedAttack,
        "trigger release recoil must not become a motion attack");

    recognizer.reset();
    input = {};
    input.gameplayAvailable = true;
    input.shieldEquipped = true;
    input.left.valid = true;
    input.left.position = { -.3f, -.2f, -.30f };
    input.timeSeconds = 2.0;
    require(recognizer.update(input).shieldRaised, "extended offhand shield should defend");

    recognizer.reset();
    input = {};
    input.gameplayAvailable = true;
    input.left.valid = input.right.valid = true;
    input.left.position = { -.28f, -.10f, -.35f };
    bool cast = false;
    for (int i = 0; i < 40; ++i)
    {
        const float angle = i * 6.28318530718f / 36.f;
        input.right.position = { .20f + std::cos(angle) * .13f,
            -.10f + std::sin(angle) * .13f, -.35f };
        input.timeSeconds = 3.0 + i / 72.0;
        const auto output = recognizer.update(input);
        cast = cast || output.castPreparedSpell;
    }
    require(cast, "forward circular dominant-hand motion should cast");
    return 0;
}
