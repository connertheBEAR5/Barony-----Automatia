#pragma once
#include <cstdint>

// Stateless schedule: application tick and per-tick message ordinal, never an
// OS arrival time or a transport sequence allocated during lobby startup.
namespace AutomatiaNetworkFault
{
struct Settings
{
    std::uint32_t latencyMs = 0;
    std::uint32_t jitterMs = 0;
    std::uint32_t lossPartsPerMillion = 0;
    std::uint32_t seed = 730007;
    bool enabled() const { return latencyMs || jitterMs || lossPartsPerMillion; }
};
struct Decision { std::uint64_t deliveryTick; bool dropped; };
inline std::uint64_t mix(std::uint64_t value)
{
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}
inline Decision schedule(const Settings& settings, std::uint64_t sourceTick,
    std::uint64_t ordinal, std::uint32_t ticksPerSecond = 50)
{
    const auto random = mix(settings.seed ^ mix(sourceTick) ^ mix(ordinal));
    const int jitter = settings.jitterMs ? static_cast<int>(random %
        (2ULL * settings.jitterMs + 1)) - static_cast<int>(settings.jitterMs) : 0;
    const int milliseconds = static_cast<int>(settings.latencyMs) + jitter;
    const auto delayTicks = milliseconds > 0 ?
        (static_cast<std::uint64_t>(milliseconds) * ticksPerSecond + 999) / 1000 : 0;
    return {sourceTick + delayTicks,
        mix(random) % 1000000 < settings.lossPartsPerMillion};
}
}
