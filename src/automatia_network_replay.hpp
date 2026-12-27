#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "automatia_replay.hpp"

namespace AutomatiaNetworkReplay
{
using Json = nlohmann::json;
constexpr std::uint32_t CURRENT_VERSION = 1;

// WINDOWS headers expose CLIENT as a macro; keep enum values macro-safe.
enum class Role { SERVER_ROLE, CLIENT_ROLE };
enum class Direction { CLIENT_TO_SERVER, SERVER_TO_CLIENT };
enum class Reliability { UNRELIABLE, RELIABLE };
const char* directionName(Direction direction);
const char* reliabilityName(Reliability reliability);
std::string participantId(std::int32_t playerSlot);

struct Participant
{
    std::string id;
    Role role = Role::CLIENT_ROLE;
    std::int32_t playerSlot = 1;
};

struct Event
{
    std::uint64_t serverTick = 0;
    std::uint64_t order = 0;
    std::string sender;
    std::string recipient;
    Direction direction = Direction::CLIENT_TO_SERVER;
    std::string messageType;
    Reliability reliability = Reliability::UNRELIABLE;
    bool hasProtocolSequence = false;
    std::uint32_t protocolSequence = 0;
    Json payload = Json::object();
};

struct ClientInput
{
    std::string participant;
    std::uint64_t serverTick = 0;
    // Milestone 1 tick remains the client's local automation tick.
    AutomatiaReplay::Frame frame;
};

struct Log
{
    std::uint32_t version = CURRENT_VERSION;
    std::uint64_t checkpointTick = 0;
    std::uint64_t failureTick = 0;
    std::uint64_t serverTickOrigin = 0;
    std::uint32_t tickRate = 50;
    std::string map;
    std::string mapInstance;
    // Normalized scenario metadata, including optional expected server_hashes.
    // Stored under session.metadata; canonical clock fields cannot be overridden.
    Json session = Json::object();
    std::vector<Participant> participants;
    std::vector<Event> events;
    std::vector<ClientInput> clientInputs;
};

// Codecs represent existing application messages, after SAFE unwrapping.
// Unknown tags and unknown wire extensions are rejected, never replayed as bytes.
bool isSupportedMessage(const std::string& messageType, Direction direction);
bool decodeMessage(const std::uint8_t* data, std::size_t size,
    Direction direction, std::string& messageType, Json& payload, std::string& error);
bool encodeMessage(const std::string& messageType, const Json& payload,
    Direction direction, std::vector<std::uint8_t>& packet, std::string& error);

bool serialize(const Log& log, Json& document, std::string& error);
bool deserialize(const Json& document, Log& log, std::string& error);
bool save(const std::string& filename, const Log& log, std::string& error);
bool load(const std::string& filename, Log& log, std::string& error);

class RecordedSource
{
public:
    bool begin(const Log& log, std::string& error);
    // Skipping a tick containing an event is a replay error, not late delivery.
    bool takeTick(std::uint64_t serverTick, std::vector<Event>& events,
        std::string& error);
    bool finished() const;
private:
    Log recording;
    std::size_t nextEvent = 0;
    std::uint64_t lastTick = 0;
    bool hasTick = false;
    bool active = false;
};
} // namespace AutomatiaNetworkReplay
