#pragma once

#include "main.hpp"
#include "automatia_network_replay.hpp"

// Only explicit Automatia sessions use this transport and clock barrier.
// The ordinary LAN/Steam networking path remains selected when disabled.
namespace AutomatiaNetworkSession
{
using Json = nlohmann::json;
bool configure(int argc, char** argv, std::string& error);
bool enabled();
bool isServer();
bool isExternal();
bool isLateJoinClient();
bool simulationLocked();
bool completed();
bool passed();
const std::string& failureReason();
std::uint16_t port();
std::uint32_t seed();
int participantCount();
int expectedClientSlot();
std::uint64_t authoritativeTick();
const std::string& transport();
const std::string& bindAddress();
const std::string& serverAddress();
void updateStartup();
void prepareGameStart();
bool tracingSimulationTick();
void recordBehaviorTrace(const Json& fields);
bool beforeSimulationTick();
void afterSimulationTick();
void recordState(const Json& state);
void finish();
UDPsocket openConfigured(std::uint16_t port);
UDPsocket openLoopback(std::uint16_t port);
bool ownsSocket(UDPsocket socket);
int send(UDPsocket socket, const UDPpacket* packet);
int receive(UDPsocket socket, UDPpacket* packet);
void close(UDPsocket socket);
// Call before SAFE processing, then capture only if the real handler admits it.
void beginIncomingApplication(const UDPpacket* packet);
void captureIncomingApplication(const UDPpacket* packet);
void captureOutgoingApplication(const UDPpacket* packet, bool reliable,
    bool hasProtocolSequence = false, std::uint32_t protocolSequence = 0);
}
