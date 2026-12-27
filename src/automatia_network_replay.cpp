#include "automatia_network_replay.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <utility>

#include "late_join_state.hpp"

namespace AutomatiaNetworkReplay
{
namespace
{
constexpr std::size_t MAX_EVENTS = 1000000;
constexpr std::size_t MAX_INPUTS = 1000000;
constexpr std::size_t MAX_PARTICIPANTS = 256;
constexpr std::uintmax_t MAX_FILE_BYTES = 128U * 1024U * 1024U;
constexpr std::size_t MAX_METADATA_BYTES = 64U * 1024U * 1024U;

bool unsignedValue(const Json& object, const char* name, std::uint64_t& value,
    std::string& error)
{
    if (!object.contains(name) || !object[name].is_number_integer())
    {
        error = std::string("network replay field '") + name + "' must be an unsigned integer";
        return false;
    }
    const Json& field = object[name];
    if (!field.is_number_unsigned() && field.get<std::int64_t>() < 0)
    {
        error = std::string("network replay field '") + name + "' cannot be negative";
        return false;
    }
    value = field.get<std::uint64_t>();
    return true;
}

bool stringValue(const Json& object, const char* name, std::string& value,
    std::size_t maximum, bool allowEmpty, std::string& error)
{
    if (!object.contains(name) || !object[name].is_string())
    {
        error = std::string("network replay string '") + name + "' is required";
        return false;
    }
    value = object[name].get<std::string>();
    if ((!allowEmpty && value.empty()) || value.size() > maximum
        || value.find('\0') != std::string::npos)
    {
        error = std::string("network replay string '") + name + "' is invalid";
        return false;
    }
    return true;
}

bool boolValue(const Json& object, const char* name, bool& value, std::string& error)
{
    if (!object.contains(name) || !object[name].is_boolean())
    {
        error = std::string("network replay boolean '") + name + "' is required";
        return false;
    }
    value = object[name].get<bool>();
    return true;
}

bool parseDirection(const Json& object, Direction& direction, std::string& error)
{
    std::string name;
    if (!stringValue(object, "direction", name, 32, false, error)) return false;
    if (name == "CLIENT_TO_SERVER") direction = Direction::CLIENT_TO_SERVER;
    else if (name == "SERVER_TO_CLIENT") direction = Direction::SERVER_TO_CLIENT;
    else { error = "unsupported network replay direction"; return false; }
    return true;
}

bool validDirection(Direction direction)
{
    return direction == Direction::CLIENT_TO_SERVER || direction == Direction::SERVER_TO_CLIENT;
}

std::uint64_t readWire(const std::uint8_t* data, std::size_t offset, int width)
{
    std::uint64_t value = 0;
    for (int byte = 0; byte < width; ++byte) value = (value << 8U) | data[offset + byte];
    return value;
}

void writeWire(std::vector<std::uint8_t>& data, std::size_t offset, int width, std::uint64_t value)
{
    for (int byte = width - 1; byte >= 0; --byte)
    {
        data[offset + byte] = static_cast<std::uint8_t>(value & 0xffU);
        value >>= 8U;
    }
}

// These field tables mirror the existing application protocol, preserving its
// quantized integer values. They contain no transport envelopes or addresses.
struct Field { const char* name; std::size_t offset; int width; bool signedValue; };
const Field moveFields[] = {
    {"player_slot",4,1,false}, {"level",5,1,false},
    {"x_q32",6,2,true}, {"y_q32",8,2,true},
    {"velocity_x_q128",10,2,true}, {"velocity_y_q128",12,2,true},
    {"yaw_q128",14,2,true}, {"pitch_q128",16,2,true}, {"secret_level",18,1,false}
};
const Field correctionFields[] = {{"x_q32",4,2,true}, {"y_q32",6,2,true}};
const Field slotFields[] = {{"player_slot",4,1,false}};
const Field entityFields[] = {
    {"entity_uid",4,4,false}, {"sprite",8,2,false},
    {"x_q32",10,2,true}, {"y_q32",12,2,true}, {"z_q32",14,2,true},
    {"size_x",16,1,true}, {"size_y",17,1,true},
    {"scale_x_q128",18,1,false}, {"scale_y_q128",19,1,false}, {"scale_z_q128",20,1,false},
    {"yaw_q256",21,2,true}, {"pitch_q256",23,2,true}, {"roll_q256",25,2,true},
    {"focal_x_q8",27,1,true}, {"focal_y_q8",28,1,true}, {"focal_z_q8",29,1,true},
    {"skill2_bits",30,4,false}, {"flags_0_15",34,2,false}, {"simulation_tick",36,4,false},
    {"velocity_x_q32",40,2,true}, {"velocity_y_q32",42,2,true}, {"velocity_z_q32",44,2,true},
    {"flags_16_23",46,1,false}, {"archetype",47,1,false}, {"playable_floor",48,2,true}
};
const Field joinFields[] = {
    {"class",36,4,false}, {"sex",40,4,false}, {"appearance_race",44,4,false},
    {"requested_slot",56,1,false}, {"map_seed",57,4,false},
    {"game_key",61,4,false}, {"lobby_key",65,4,false}
};
const Field rosterJoinFields[] = {
    {"player_slot",4,1,false}, {"class",5,1,false}, {"sex",6,1,false},
    {"appearance",7,1,false}, {"race",8,1,false}
};
const Field startFields[] = {{"server_flags",4,4,false}, {"game_key",8,4,false}, {"lobby_key",13,4,false}};
const Field rosterFields[] = {
    {"disconnected",0,1,false}, {"locked",1,1,false}, {"class",2,1,false},
    {"sex",3,1,false}, {"appearance",4,1,false}, {"race",5,1,false}
};

template<std::size_t N>
void decodeFields(const std::uint8_t* data, const Field (&fields)[N], Json& payload)
{
    for (const Field& field : fields)
    {
        const std::uint64_t value = readWire(data, field.offset, field.width);
        if (field.signedValue)
        {
            const std::uint64_t sign = std::uint64_t{1} << (field.width * 8 - 1);
            const std::int64_t decoded = value >= sign
                ? static_cast<std::int64_t>(value) - static_cast<std::int64_t>(sign * 2U)
                : static_cast<std::int64_t>(value);
            payload[field.name] = decoded;
        }
        else payload[field.name] = value;
    }
}

template<std::size_t N>
bool encodeFields(const Json& payload, const Field (&fields)[N],
    std::vector<std::uint8_t>& packet, std::string& error)
{
    for (const Field& field : fields)
    {
        std::uint64_t wireValue = 0;
        if (field.signedValue)
        {
            if (!payload.contains(field.name) || !payload[field.name].is_number_integer())
            { error = std::string("missing signed protocol field: ") + field.name; return false; }
            if (payload[field.name].is_number_unsigned()
                && payload[field.name].get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            { error = std::string("signed protocol field overflows: ") + field.name; return false; }
            const std::int64_t value = payload[field.name].get<std::int64_t>();
            const std::int64_t maximum = (std::int64_t{1} << (field.width * 8 - 1)) - 1;
            if (value < -maximum - 1 || value > maximum)
            { error = std::string("protocol field is outside wire range: ") + field.name; return false; }
            wireValue = static_cast<std::uint64_t>(value);
        }
        else
        {
            if (!unsignedValue(payload, field.name, wireValue, error)) return false;
            const std::uint64_t maximum = (std::uint64_t{1} << (field.width * 8)) - 1;
            if (wireValue > maximum)
            { error = std::string("protocol field is outside wire range: ") + field.name; return false; }
        }
        writeWire(packet, field.offset, field.width, wireValue);
    }
    return true;
}

template<std::size_t N>
bool knownFields(const Json& payload, const Field (&fields)[N],
    std::initializer_list<const char*> extras, std::string& error)
{
    std::set<std::string> allowed;
    for (const Field& field : fields) allowed.insert(field.name);
    for (const char* name : extras) allowed.insert(name);
    for (auto field = payload.begin(); field != payload.end(); ++field)
    {
        if (!allowed.count(field.key()))
        { error = "unknown normalized protocol field: " + field.key(); return false; }
    }
    return true;
}

std::string fixedString(const std::uint8_t* data, std::size_t offset, std::size_t length)
{
    std::size_t used = 0;
    while (used < length && data[offset + used] != 0) ++used;
    return std::string(reinterpret_cast<const char*>(data + offset), used);
}

bool encodeString(const Json& payload, const char* name, std::size_t offset,
    std::size_t length, std::vector<std::uint8_t>& packet, std::string& error)
{
    std::string value;
    if (!stringValue(payload, name, value, length, true, error)) return false;
    std::copy(value.begin(), value.end(), packet.begin() + offset);
    return true;
}

bool logicalFrameToJson(const AutomatiaReplay::Frame& frame, Json& output, std::string& error)
{
    AutomatiaReplay::Log logical;
    logical.checkpointTick = logical.failureTick = frame.tick;
    logical.frames.push_back(frame);
    Json document;
    if (!AutomatiaReplay::serialize(logical, document, error)) return false;
    output = document["frames"][0];
    return true;
}

bool logicalFrameFromJson(const Json& input, AutomatiaReplay::Frame& output, std::string& error)
{
    std::uint64_t tick = 0;
    if (!input.is_object() || !unsignedValue(input, "tick", tick, error)) return false;
    Json document = {
        {"format", "barony-automatia-logical-replay"},
        {"replay_version", AutomatiaReplay::CURRENT_VERSION},
        {"checkpoint_tick", tick}, {"failure_tick", tick},
        {"frames", Json::array({input})}
    };
    AutomatiaReplay::Log logical;
    if (!AutomatiaReplay::deserialize(document, logical, error)) return false;
    output = logical.frames[0];
    return true;
}

bool validate(const Log& log, std::string& error)
{
    if (log.version != CURRENT_VERSION) { error = "unsupported network replay version"; return false; }
    if (log.failureTick < log.checkpointTick) { error = "network replay interval is reversed"; return false; }
    if (log.tickRate == 0 || log.tickRate > 1000) { error = "network replay tick rate is invalid"; return false; }
    if (log.map.size() > 512 || log.mapInstance.size() > 512)
    { error = "network replay map identity is too long"; return false; }
    if (!log.session.is_object() || log.session.dump().size() > MAX_METADATA_BYTES)
    { error = "network replay session metadata is invalid or too large"; return false; }
    if (log.participants.size() < 2 || log.participants.size() > MAX_PARTICIPANTS)
    { error = "network replay requires one server and at least one bounded client"; return false; }
    std::map<std::string, Role> roles;
    std::set<std::int32_t> slots;
    std::size_t servers = 0;
    for (const Participant& participant : log.participants)
    {
        if (participant.playerSlot < 0 || participant.playerSlot > 255
            || participant.id != participantId(participant.playerSlot)
            || (participant.role != Role::SERVER_ROLE && participant.role != Role::CLIENT_ROLE)
            || (participant.role == Role::SERVER_ROLE) != (participant.playerSlot == 0)
            || !roles.emplace(participant.id, participant.role).second
            || !slots.insert(participant.playerSlot).second)
        { error = "network replay participant identity, role or slot is invalid/duplicate"; return false; }
        if (participant.role == Role::SERVER_ROLE) ++servers;
    }
    if (servers != 1) { error = "network replay needs exactly one authoritative SERVER"; return false; }
    if (log.events.size() > MAX_EVENTS || log.clientInputs.size() > MAX_INPUTS)
    { error = "network replay has too many events or input frames"; return false; }
    std::uint64_t previousTick = 0, previousOrder = 0;
    bool first = true;
    for (const Event& event : log.events)
    {
        if (event.serverTick < log.checkpointTick || event.serverTick > log.failureTick)
        { error = "network event is outside the authoritative replay interval"; return false; }
        if (!first && (event.serverTick < previousTick || event.order <= previousOrder))
        { error = "network event tick/order is not strictly captured in deterministic order"; return false; }
        previousTick = event.serverTick; previousOrder = event.order; first = false;
        if (!validDirection(event.direction)
            || (event.reliability != Reliability::RELIABLE && event.reliability != Reliability::UNRELIABLE))
        { error = "network event direction or reliability is unsupported"; return false; }
        const auto sender = roles.find(event.sender);
        const auto recipient = roles.find(event.recipient);
        const bool clientToServer = event.direction == Direction::CLIENT_TO_SERVER;
        const bool broadcast = event.recipient == "BROADCAST" && !clientToServer;
        if (sender == roles.end() || (!broadcast && recipient == roles.end())
            || (clientToServer && (sender->second != Role::CLIENT_ROLE || recipient->second != Role::SERVER_ROLE))
            || (!clientToServer && (sender->second != Role::SERVER_ROLE || (!broadcast && recipient->second != Role::CLIENT_ROLE))))
        { error = "network event participant/direction mapping is invalid"; return false; }
        std::vector<std::uint8_t> packet;
        if (!encodeMessage(event.messageType, event.payload, event.direction, packet, error)) return false;
        if (clientToServer && event.payload.contains("player_slot")
            && event.payload["player_slot"].get<std::int32_t>() !=
                std::stoi(event.sender.substr(7)))
        { error = "network event payload slot disagrees with its sender"; return false; }
    }
    std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> latestInput;
    std::uint64_t previousInputTick = 0;
    first = true;
    for (const ClientInput& input : log.clientInputs)
    {
        const auto role = roles.find(input.participant);
        if (role == roles.end() || role->second != Role::CLIENT_ROLE
            || input.serverTick < log.checkpointTick || input.serverTick > log.failureTick
            || (!first && input.serverTick < previousInputTick))
        { error = "client logical input participant or server tick is invalid"; return false; }
        const auto previous = latestInput.find(input.participant);
        if (previous != latestInput.end()
            && (input.frame.tick <= previous->second.second || input.serverTick < previous->second.first))
        { error = "client logical input local/server tick mapping is not increasing"; return false; }
        Json frame;
        if (!logicalFrameToJson(input.frame, frame, error)) return false;
        latestInput[input.participant] = {input.serverTick, input.frame.tick};
        previousInputTick = input.serverTick; first = false;
    }
    error.clear();
    return true;
}
} // namespace

const char* directionName(Direction direction)
{
    if (direction == Direction::CLIENT_TO_SERVER) return "CLIENT_TO_SERVER";
    if (direction == Direction::SERVER_TO_CLIENT) return "SERVER_TO_CLIENT";
    return "INVALID";
}
const char* reliabilityName(Reliability reliability)
{
    if (reliability == Reliability::UNRELIABLE) return "UNRELIABLE";
    if (reliability == Reliability::RELIABLE) return "RELIABLE";
    return "INVALID";
}
std::string participantId(std::int32_t playerSlot)
{
    if (playerSlot < 0 || playerSlot > 255) return {};
    return playerSlot == 0 ? "SERVER" : "CLIENT_" + std::to_string(playerSlot);
}

bool isSupportedMessage(const std::string& type, Direction direction)
{
    if (!validDirection(direction)) return false;
    if (type == "PMOV" || type == "KPAL" || type == "DISC" || type == "JOIN") return true;
    return direction == Direction::SERVER_TO_CLIENT
        && (type == "ENTU" || type == "HELO" || type == "STRT" || type == "RSTR");
}

bool decodeMessage(const std::uint8_t* data, std::size_t size, Direction direction,
    std::string& messageType, Json& payload, std::string& error)
{
    try
    {
        if (!data || size < 4) { error = "missing or truncated application network message"; return false; }
        const std::string type(reinterpret_cast<const char*>(data), 4);
        if (!isSupportedMessage(type, direction))
        { error = "unsupported application message for replay: " + type; return false; }
        Json decoded = Json::object();
        bool valid = false;
        if (type == "PMOV")
        {
            valid = size == (direction == Direction::CLIENT_TO_SERVER ? 19U : 8U);
            if (valid && direction == Direction::CLIENT_TO_SERVER) decodeFields(data, moveFields, decoded);
            else if (valid) decodeFields(data, correctionFields, decoded);
        }
        else if (type == "KPAL" || type == "DISC")
        { valid = size == 5; if (valid) decodeFields(data, slotFields, decoded); }
        else if (type == "ENTU")
        {
            valid = size == 58;
            if (valid)
            {
                decodeFields(data, entityFields, decoded);
                decoded["spatial_revision"] = readWire(data, 50, 4) | (readWire(data, 54, 4) << 32U);
            }
        }
        else if (type == "JOIN" && direction == Direction::CLIENT_TO_SERVER)
        {
            valid = size == 69 || size == 70 || size == 70 + ReconnectToken::length;
            if (valid && size > 70)
            {
                for (std::size_t byte = 70; byte < size; ++byte)
                    if (data[byte] != 0) { error = "reconnect credentials are excluded from network replay"; return false; }
            }
            if (valid)
            {
                decodeFields(data, joinFields, decoded);
                decoded["name"] = fixedString(data, 4, 32);
                decoded["game_version"] = fixedString(data, 48, 8);
                decoded["wire_length"] = static_cast<std::uint64_t>(size);
                if (size >= 70) decoded["capabilities"] = static_cast<std::uint64_t>(data[69]);
            }
        }
        else if (type == "JOIN")
        {
            valid = size == 41;
            if (valid) { decodeFields(data, rosterJoinFields, decoded); decoded["name"] = fixedString(data, 9, 32); }
        }
        else if (type == "HELO")
        {
            if (size >= 8)
            {
                std::size_t rosterBytes = size - 8;
                const bool extension = rosterBytes >= 2 && rosterBytes % 38 == 2;
                if (extension) rosterBytes -= 2;
                valid = rosterBytes % 38 == 0 && rosterBytes / 38 <= 255;
                if (valid)
                {
                    decoded["assigned_slot"] = readWire(data, 4, 4);
                    decoded["roster"] = Json::array();
                    for (std::size_t slot = 0; slot < rosterBytes / 38; ++slot)
                    {
                        Json player = Json::object();
                        decodeFields(data + 8 + slot * 38, rosterFields, player);
                        player["player_slot"] = static_cast<std::uint64_t>(slot);
                        player["name"] = fixedString(data, 8 + slot * 38 + 6, 32);
                        decoded["roster"].push_back(std::move(player));
                    }
                    if (extension)
                    {
                        if (data[size - 2] > 1) { error = "invalid HELO runtime-join flag"; return false; }
                        decoded["runtime_join"] = data[size - 2] != 0;
                        decoded["character_save_mode"] = static_cast<std::uint64_t>(data[size - 1]);
                    }
                }
            }
        }
        else if (type == "STRT" || type == "RSTR")
        {
            valid = size == 17;
            if (valid)
            {
                if (data[12] > 1) { error = "invalid game-start save flag"; return false; }
                decodeFields(data, startFields, decoded); decoded["load_save"] = data[12] != 0;
            }
        }
        if (!valid) { error = "unsupported/truncated application message layout: " + type; return false; }
        messageType = type; payload = std::move(decoded); error.clear(); return true;
    }
    catch (const std::exception& exception)
    { error = "malformed application message: " + std::string(exception.what()); return false; }
}

bool encodeMessage(const std::string& type, const Json& payload, Direction direction,
    std::vector<std::uint8_t>& packet, std::string& error)
{
    try
    {
        if (!payload.is_object() || !isSupportedMessage(type, direction))
        { error = "unsupported normalized application message: " + type; return false; }
        std::vector<std::uint8_t> encoded;
        bool valid = false;
        if (type == "PMOV")
        {
            encoded.resize(direction == Direction::CLIENT_TO_SERVER ? 19U : 8U);
            if (direction == Direction::CLIENT_TO_SERVER)
                valid = knownFields(payload, moveFields, {}, error) && encodeFields(payload, moveFields, encoded, error);
            else valid = knownFields(payload, correctionFields, {}, error) && encodeFields(payload, correctionFields, encoded, error);
        }
        else if (type == "KPAL" || type == "DISC")
        {
            encoded.resize(5); valid = knownFields(payload, slotFields, {}, error) && encodeFields(payload, slotFields, encoded, error);
        }
        else if (type == "ENTU")
        {
            encoded.resize(58);
            std::uint64_t revision = 0;
            valid = knownFields(payload, entityFields, {"spatial_revision"}, error)
                && encodeFields(payload, entityFields, encoded, error)
                && unsignedValue(payload, "spatial_revision", revision, error);
            if (valid) { writeWire(encoded, 50, 4, revision); writeWire(encoded, 54, 4, revision >> 32U); }
        }
        else if (type == "JOIN" && direction == Direction::CLIENT_TO_SERVER)
        {
            std::uint64_t length = 0;
            if (!unsignedValue(payload, "wire_length", length, error)) return false;
            if (length != 69 && length != 70 && length != 70 + ReconnectToken::length)
            { error = "unsupported JOIN wire length"; return false; }
            encoded.resize(static_cast<std::size_t>(length), 0);
            valid = knownFields(payload, joinFields, {"name", "game_version", "wire_length", "capabilities"}, error)
                && encodeFields(payload, joinFields, encoded, error)
                && encodeString(payload, "name", 4, 32, encoded, error)
                && encodeString(payload, "game_version", 48, 8, encoded, error);
            if (valid && length >= 70)
            {
                std::uint64_t capabilities = 0;
                valid = unsignedValue(payload, "capabilities", capabilities, error) && capabilities <= 7;
                if (valid) encoded[69] = static_cast<std::uint8_t>(capabilities);
                else if (error.empty()) error = "unsupported JOIN capabilities";
            }
            else if (valid && payload.contains("capabilities"))
            { error = "legacy JOIN cannot contain capabilities"; valid = false; }
            // The new-session reconnect field is always zero; credentials are never persisted.
        }
        else if (type == "JOIN")
        {
            encoded.resize(41);
            valid = knownFields(payload, rosterJoinFields, {"name"}, error)
                && encodeFields(payload, rosterJoinFields, encoded, error)
                && encodeString(payload, "name", 9, 32, encoded, error);
        }
        else if (type == "HELO")
        {
            if (!payload.contains("roster") || !payload["roster"].is_array() || payload["roster"].size() > 255)
            { error = "HELO roster is missing or too large"; return false; }
            const bool extension = payload.contains("runtime_join") || payload.contains("character_save_mode");
            encoded.resize(8 + payload["roster"].size() * 38 + (extension ? 2 : 0));
            const Field assigned[] = {{"assigned_slot",4,4,false}};
            valid = knownFields(payload, assigned, {"roster", "runtime_join", "character_save_mode"}, error)
                && encodeFields(payload, assigned, encoded, error);
            std::size_t slot = 0;
            for (const Json& player : payload["roster"])
            {
                if (!valid) break;
                std::uint64_t declaredSlot = 0;
                std::vector<std::uint8_t> chunk(38);
                valid = player.is_object() && knownFields(player, rosterFields, {"player_slot", "name"}, error)
                    && unsignedValue(player, "player_slot", declaredSlot, error)
                    && declaredSlot == slot && encodeFields(player, rosterFields, chunk, error)
                    && encodeString(player, "name", 6, 32, chunk, error);
                if (valid) std::copy(chunk.begin(), chunk.end(), encoded.begin() + 8 + slot * 38);
                else if (error.empty()) error = "HELO roster slots are not canonical";
                ++slot;
            }
            if (valid && extension)
            {
                bool runtimeJoin = false; std::uint64_t mode = 0;
                valid = boolValue(payload, "runtime_join", runtimeJoin, error)
                    && unsignedValue(payload, "character_save_mode", mode, error) && mode <= 255;
                if (valid) { encoded[encoded.size()-2] = runtimeJoin ? 1 : 0; encoded.back() = static_cast<std::uint8_t>(mode); }
                else if (error.empty()) error = "invalid HELO character-save mode";
            }
        }
        else if (type == "STRT" || type == "RSTR")
        {
            encoded.resize(17); bool loadSave = false;
            valid = knownFields(payload, startFields, {"load_save"}, error)
                && encodeFields(payload, startFields, encoded, error)
                && boolValue(payload, "load_save", loadSave, error);
            if (valid) encoded[12] = loadSave ? 1 : 0;
        }
        if (!valid) { if (error.empty()) error = "invalid normalized application payload: " + type; return false; }
        std::copy(type.begin(), type.end(), encoded.begin());
        packet = std::move(encoded); error.clear(); return true;
    }
    catch (const std::exception& exception)
    { error = "malformed normalized application payload: " + std::string(exception.what()); return false; }
}

bool serialize(const Log& log, Json& document, std::string& error)
{
    try
    {
        if (!validate(log, error)) return false;
        Json output = {
            {"format", "barony-automatia-network-replay"},
            {"automatia_network_replay_version", log.version},
            {"session", {{"checkpoint_tick",log.checkpointTick}, {"failure_tick",log.failureTick},
                {"server_tick_origin",log.serverTickOrigin}, {"tick_rate",log.tickRate},
                {"map",log.map}, {"map_instance",log.mapInstance}, {"metadata",log.session}}},
            {"participants",Json::array()}, {"events",Json::array()}, {"client_inputs",Json::array()}
        };
        for (const Participant& participant : log.participants)
            output["participants"].push_back({{"id",participant.id}, {"role",participant.role == Role::SERVER_ROLE ? "SERVER" : "CLIENT"}, {"player_slot",participant.playerSlot}});
        for (const Event& event : log.events)
        {
            Json value = {{"server_tick",event.serverTick}, {"order",event.order},
                {"sender",event.sender}, {"recipient",event.recipient}, {"direction",directionName(event.direction)},
                {"message_type",event.messageType}, {"reliability",reliabilityName(event.reliability)}, {"payload",event.payload}};
            if (event.hasProtocolSequence) value["protocol_sequence"] = event.protocolSequence;
            output["events"].push_back(std::move(value));
        }
        for (const ClientInput& input : log.clientInputs)
        {
            Json frame;
            if (!logicalFrameToJson(input.frame, frame, error)) return false;
            output["client_inputs"].push_back({{"participant",input.participant}, {"server_tick",input.serverTick}, {"frame",std::move(frame)}});
        }
        if (output.dump().size() > MAX_FILE_BYTES) { error = "network replay exceeds the 128 MiB limit"; return false; }
        document = std::move(output); error.clear(); return true;
    }
    catch (const std::exception& exception)
    { error = "malformed network replay: " + std::string(exception.what()); return false; }
}

bool deserialize(const Json& document, Log& log, std::string& error)
{
    try
    {
        if (!document.is_object() || document.value("format",std::string{}) != "barony-automatia-network-replay")
        { error = "unrecognized network replay format"; return false; }
        std::uint64_t version = 0;
        if (!unsignedValue(document,"automatia_network_replay_version",version,error)) return false;
        if (version > CURRENT_VERSION) { error = "network replay was created by a newer unsupported version"; return false; }
        if (version == 0) { error = "network replay version 0 is unsupported"; return false; }
        if (!document.contains("session") || !document["session"].is_object())
        { error = "network replay session is required"; return false; }
        const Json& session = document["session"];
        Log parsed; parsed.version = static_cast<std::uint32_t>(version);
        std::uint64_t tickRate = 0;
        if (!unsignedValue(session,"checkpoint_tick",parsed.checkpointTick,error)
            || !unsignedValue(session,"failure_tick",parsed.failureTick,error)
            || !unsignedValue(session,"server_tick_origin",parsed.serverTickOrigin,error)
            || !unsignedValue(session,"tick_rate",tickRate,error)
            || !stringValue(session,"map",parsed.map,512,true,error)
            || !stringValue(session,"map_instance",parsed.mapInstance,512,true,error)) return false;
        if (tickRate > 1000) { error = "network replay tick rate is unsupported"; return false; }
        parsed.tickRate = static_cast<std::uint32_t>(tickRate);
        parsed.session = session.value("metadata", Json::object());
        if (!document.contains("participants") || !document["participants"].is_array()
            || document["participants"].size() > MAX_PARTICIPANTS)
        { error = "network replay participants are missing or too large"; return false; }
        for (const Json& value : document["participants"])
        {
            Participant participant; std::string role; std::uint64_t slot = 0;
            if (!value.is_object() || !stringValue(value,"id",participant.id,32,false,error)
                || !stringValue(value,"role",role,16,false,error)
                || !unsignedValue(value,"player_slot",slot,error)) return false;
            if (slot > 255) { error = "network replay player slot exceeds protocol range"; return false; }
            participant.playerSlot = static_cast<std::int32_t>(slot);
            if (role == "SERVER") participant.role = Role::SERVER_ROLE;
            else if (role == "CLIENT") participant.role = Role::CLIENT_ROLE;
            else { error = "network replay participant role is unsupported"; return false; }
            parsed.participants.push_back(std::move(participant));
        }
        if (!document.contains("events") || !document["events"].is_array() || document["events"].size() > MAX_EVENTS)
        { error = "network replay events are missing or too large"; return false; }
        for (const Json& value : document["events"])
        {
            Event event; std::string reliability;
            if (!value.is_object() || !unsignedValue(value,"server_tick",event.serverTick,error)
                || !unsignedValue(value,"order",event.order,error)
                || !stringValue(value,"sender",event.sender,32,false,error)
                || !stringValue(value,"recipient",event.recipient,32,false,error)
                || !stringValue(value,"message_type",event.messageType,4,false,error)
                || !parseDirection(value,event.direction,error)
                || !stringValue(value,"reliability",reliability,16,false,error)) return false;
            if (reliability == "RELIABLE") event.reliability = Reliability::RELIABLE;
            else if (reliability == "UNRELIABLE") event.reliability = Reliability::UNRELIABLE;
            else { error = "network replay reliability is unsupported"; return false; }
            if (value.contains("protocol_sequence"))
            {
                std::uint64_t sequence = 0;
                if (!unsignedValue(value,"protocol_sequence",sequence,error)) return false;
                if (sequence > std::numeric_limits<std::uint32_t>::max()) { error = "protocol sequence overflows"; return false; }
                event.hasProtocolSequence = true; event.protocolSequence = static_cast<std::uint32_t>(sequence);
            }
            if (!value.contains("payload")) { error = "normalized network payload is required"; return false; }
            event.payload = value["payload"];
            parsed.events.push_back(std::move(event));
        }
        if (!document.contains("client_inputs") || !document["client_inputs"].is_array() || document["client_inputs"].size() > MAX_INPUTS)
        { error = "network client logical inputs are missing or too large"; return false; }
        for (const Json& value : document["client_inputs"])
        {
            ClientInput input;
            if (!value.is_object() || !stringValue(value,"participant",input.participant,32,false,error)
                || !unsignedValue(value,"server_tick",input.serverTick,error)) return false;
            if (!value.contains("frame") || !logicalFrameFromJson(value["frame"],input.frame,error)) return false;
            parsed.clientInputs.push_back(std::move(input));
        }
        if (!validate(parsed,error)) return false;
        log = std::move(parsed); error.clear(); return true;
    }
    catch (const std::exception& exception)
    { error = "malformed network replay: " + std::string(exception.what()); return false; }
}

bool save(const std::string& filename, const Log& log, std::string& error)
{
    Json document;
    if (!serialize(log,document,error)) return false;
    try
    {
        const std::filesystem::path target(filename);
        std::error_code ec;
        if (!target.parent_path().empty()) std::filesystem::create_directories(target.parent_path(),ec);
        if (ec) { error = "unable to create network replay directory: " + ec.message(); return false; }
        const std::filesystem::path temporary(target.string() + ".tmp");
        std::ofstream output(temporary,std::ios::binary | std::ios::trunc);
        if (!output) { error = "unable to open network replay output"; return false; }
        output << document.dump() << '\n'; output.close();
        if (!output) { error = "unable to flush network replay output"; return false; }
        std::filesystem::remove(target,ec); ec.clear();
        std::filesystem::rename(temporary,target,ec);
        if (ec) { error = "unable to publish network replay output: " + ec.message(); return false; }
        error.clear(); return true;
    }
    catch (const std::exception& exception)
    { error = "unable to save network replay: " + std::string(exception.what()); return false; }
}

bool load(const std::string& filename, Log& log, std::string& error)
{
    try
    {
        std::error_code ec;
        const auto size = std::filesystem::file_size(filename,ec);
        if (ec) { error = "missing/unreadable network replay file"; return false; }
        if (size > MAX_FILE_BYTES) { error = "network replay file exceeds the 128 MiB limit"; return false; }
        std::ifstream input(filename,std::ios::binary);
        if (!input) { error = "unable to open network replay file"; return false; }
        return deserialize(Json::parse(input),log,error);
    }
    catch (const std::exception& exception)
    { error = "malformed network replay file: " + std::string(exception.what()); return false; }
}

bool RecordedSource::begin(const Log& log, std::string& error)
{
    try
    {
        if (!validate(log,error)) return false;
        recording = log; nextEvent = 0; hasTick = false; active = true; error.clear(); return true;
    }
    catch (const std::exception& exception)
    { error = "invalid recorded network source: " + std::string(exception.what()); return false; }
}

bool RecordedSource::takeTick(std::uint64_t tick, std::vector<Event>& events, std::string& error)
{
    if (!active) { error = "recorded network source has not begun"; return false; }
    if (hasTick && tick <= lastTick) { error = "recorded network tick must advance exactly once"; return false; }
    if (nextEvent < recording.events.size() && recording.events[nextEvent].serverTick < tick)
    { error = "recorded network replay skipped a tick containing an event"; return false; }
    std::vector<Event> delivered;
    while (nextEvent < recording.events.size() && recording.events[nextEvent].serverTick == tick)
        delivered.push_back(recording.events[nextEvent++]);
    events = std::move(delivered); lastTick = tick; hasTick = true; error.clear(); return true;
}
bool RecordedSource::finished() const { return active && nextEvent == recording.events.size(); }
} // namespace AutomatiaNetworkReplay
