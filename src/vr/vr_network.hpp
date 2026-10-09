#pragma once

#include <cstddef>
#include <cstdint>

#if defined(AUTOMATIA_OPENXR)
#include <openxr/openxr.h>

namespace AutomatiaVR
{
namespace NetworkHands
{
constexpr std::size_t kPacketBytes = 35;

struct RemoteState
{
    XrPosef hands[2]{};
    bool valid[2]{ false, false };
    bool dominantLeft = false;
    std::uint32_t lastUpdateTick = 0;
};

// Called once per located XR frame. Network transmission is rate-limited
// internally and poses are converted into player-body-local coordinates.
void publishLocal(const XrPosef hands[2], const bool valid[2],
    bool dominantLeft, float bodyHeadYawRadians);
bool receive(const std::uint8_t* packet, std::size_t length, int expectedPlayer = -1);
bool remoteState(int player, RemoteState& state);
void clear();
}
}
#endif
