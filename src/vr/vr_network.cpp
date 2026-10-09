#include "vr/vr_network.hpp"

#if defined(AUTOMATIA_OPENXR)

#include "main.hpp"
#include "net.hpp"
#include "player.hpp"
#include "vr/vr_ui_math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace AutomatiaVR
{
namespace NetworkHands
{
namespace
{
std::array<RemoteState, MAXPLAYERS> remoteHands{};
std::uint32_t lastPublishTick = 0;
bool publishedAtLeastOnce = false;

std::int16_t quantize(float value, float scale)
{
    const float scaled = std::round(value * scale);
    return static_cast<std::int16_t>(std::max(-32767.f, std::min(32767.f, scaled)));
}

float dequantize(std::int16_t value, float scale)
{
    return static_cast<float>(value) / scale;
}

void writeSigned16(std::uint8_t* destination, std::int16_t value)
{
    SDLNet_Write16(static_cast<Uint16>(value), destination);
}

std::int16_t readSigned16(const std::uint8_t* source)
{
    return static_cast<std::int16_t>(SDLNet_Read16(source));
}

XrQuaternionf multiply(const XrQuaternionf& a, const XrQuaternionf& b)
{
    return {
        a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
        a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
        a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w,
        a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z
    };
}

XrPosef bodyLocalPose(const XrPosef& pose, float bodyHeadYawRadians)
{
    const float half = -.5f * bodyHeadYawRadians;
    const XrQuaternionf inverseBodyYaw{ 0.f, std::sin(half), 0.f, std::cos(half) };
    XrPosef result{};
    result.position = UiMath::rotate(inverseBodyYaw, pose.position);
    result.orientation = multiply(inverseBodyYaw, pose.orientation);
    return result;
}

void encodePose(std::uint8_t* destination, const XrPosef& pose)
{
    writeSigned16(destination + 0, quantize(pose.position.x, 1000.f));
    writeSigned16(destination + 2, quantize(pose.position.y, 1000.f));
    writeSigned16(destination + 4, quantize(pose.position.z, 1000.f));
    writeSigned16(destination + 6, quantize(pose.orientation.x, 32767.f));
    writeSigned16(destination + 8, quantize(pose.orientation.y, 32767.f));
    writeSigned16(destination + 10, quantize(pose.orientation.z, 32767.f));
    writeSigned16(destination + 12, quantize(pose.orientation.w, 32767.f));
}

XrPosef decodePose(const std::uint8_t* source)
{
    XrPosef pose{};
    pose.position = { dequantize(readSigned16(source + 0), 1000.f),
        dequantize(readSigned16(source + 2), 1000.f),
        dequantize(readSigned16(source + 4), 1000.f) };
    pose.orientation = { dequantize(readSigned16(source + 6), 32767.f),
        dequantize(readSigned16(source + 8), 32767.f),
        dequantize(readSigned16(source + 10), 32767.f),
        dequantize(readSigned16(source + 12), 32767.f) };
    const float norm = std::sqrt(pose.orientation.x * pose.orientation.x
        + pose.orientation.y * pose.orientation.y + pose.orientation.z * pose.orientation.z
        + pose.orientation.w * pose.orientation.w);
    if (norm > .001f)
    {
        pose.orientation.x /= norm; pose.orientation.y /= norm;
        pose.orientation.z /= norm; pose.orientation.w /= norm;
    }
    else pose.orientation.w = 1.f;
    return pose;
}

void sendPacketTo(int player)
{
    net_packet->address.host = net_clients[player - 1].host;
    net_packet->address.port = net_clients[player - 1].port;
    net_packet->len = static_cast<int>(kPacketBytes);
    sendPacketSafe(net_sock, -1, net_packet, player - 1);
}
}

void publishLocal(const XrPosef hands[2], const bool valid[2],
    bool dominantLeft, float bodyHeadYawRadians)
{
    if (multiplayer == SINGLE || intro || !net_packet || clientnum < 0
        || clientnum >= MAXPLAYERS || !players[clientnum]
        || !players[clientnum]->entity)
    {
        return;
    }
    constexpr std::uint32_t interval = std::max(1, TICKS_PER_SECOND / 20);
    if (publishedAtLeastOnce && ticks - lastPublishTick < interval) return;
    publishedAtLeastOnce = true;
    lastPublishTick = ticks;

    std::memcpy(net_packet->data, "VRHP", 4);
    net_packet->data[4] = static_cast<Uint8>(clientnum);
    net_packet->data[5] = static_cast<Uint8>((valid[0] ? 1 : 0)
        | (valid[1] ? 2 : 0) | (dominantLeft ? 4 : 0));
    net_packet->data[6] = 1;
    for (int hand = 0; hand < 2; ++hand)
    {
        const XrPosef local = bodyLocalPose(hands[hand], bodyHeadYawRadians);
        encodePose(&net_packet->data[7 + hand * 14], local);
    }
    net_packet->len = static_cast<int>(kPacketBytes);

    if (multiplayer == CLIENT)
    {
        net_packet->address = net_server;
        sendPacketSafe(net_sock, -1, net_packet, 0);
    }
    else if (multiplayer == SERVER)
    {
        receive(net_packet->data, kPacketBytes, clientnum);
        for (int player = 1; player < MAXPLAYERS; ++player)
        {
            if (!client_disconnected[player]) sendPacketTo(player);
        }
    }
}

bool receive(const std::uint8_t* packet, std::size_t length, int expectedPlayer)
{
    if (!packet || length != kPacketBytes || std::memcmp(packet, "VRHP", 4) != 0
        || packet[6] != 1) return false;
    const int player = packet[4];
    if (player < 0 || player >= MAXPLAYERS
        || (expectedPlayer >= 0 && player != expectedPlayer)) return false;
    auto& state = remoteHands[player];
    state.valid[0] = (packet[5] & 1) != 0;
    state.valid[1] = (packet[5] & 2) != 0;
    state.dominantLeft = (packet[5] & 4) != 0;
    state.hands[0] = decodePose(packet + 7);
    state.hands[1] = decodePose(packet + 21);
    state.lastUpdateTick = ticks;
    return true;
}

bool remoteState(int player, RemoteState& state)
{
    if (player < 0 || player >= MAXPLAYERS || player == clientnum) return false;
    const auto& stored = remoteHands[player];
    if ((!stored.valid[0] && !stored.valid[1])
        || ticks - stored.lastUpdateTick > TICKS_PER_SECOND) return false;
    state = stored;
    return true;
}

void clear()
{
    remoteHands = {};
    lastPublishTick = 0;
    publishedAtLeastOnce = false;
}
}
}

#endif
