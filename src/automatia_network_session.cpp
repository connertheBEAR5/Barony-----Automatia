#include "automatia_network_session.hpp"
#include "automatia_replay.hpp"
#include "automatia_network_fault.hpp"
#include "automatia_network_game.hpp"
#include "automatia_bug_capsule.hpp"
#include "net.hpp"
#include "game.hpp"
#include "player.hpp"
#include "stat.hpp"
#include "entity.hpp"
#include "input.hpp"
#include "items.hpp"
#include "ui/MainMenu.hpp"
#include "world_state.hpp"
#include "prng.hpp"
#ifdef STEAMWORKS
#include "steam.hpp"
#endif

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <set>
#include <thread>
#ifndef WINDOWS
#include <sys/socket.h>
#include <arpa/inet.h>
#include <fcntl.h>
#endif

namespace AutomatiaNetworkSession
{
namespace
{
using Clock = std::chrono::steady_clock;
using Replay = AutomatiaNetworkReplay::Log;
#ifdef WINDOWS
using NativeDescriptor = SOCKET;
constexpr NativeDescriptor invalidDescriptor = INVALID_SOCKET;
#else
using NativeDescriptor = int;
constexpr NativeDescriptor invalidDescriptor = -1;
#endif
struct NativeSocket { NativeDescriptor descriptor = invalidDescriptor; };
struct Packet
{
    std::vector<std::uint8_t> bytes;
    IPaddress sender{};
    std::uint64_t tick = 0;
    std::uint64_t sequence = 0;
    std::uint64_t deliveryTick = 0;
};
struct Configuration
{
    bool active = false;
    bool external = false;
    bool server = false;
    std::uint16_t port = 0;
    int clients = 1;
    int clientIndex = 1;
    std::uint64_t lateJoinAt = 0;
    std::uint32_t seed = 730007;
    std::uint64_t steps = 80;
    std::uint32_t timeoutMilliseconds = 15000;
    std::string scenario = "connection";
    std::string transport = "MULTIPLAYER_LOCAL";
    std::string bindAddress = "127.0.0.1";
    std::string serverAddress = "127.0.0.1";
    std::string output;
    std::string replayPath;
    std::string capsulePath;
    AutomatiaNetworkFault::Settings faults;
    std::uint64_t traceTick = ~std::uint64_t{0};
    std::int64_t testExitAtServerTick = -1;
    std::int64_t testExitAtClientTick = -1;
};
constexpr int kMaxRemoteClients = MAXPLAYERS - 1;
// Scale sessions can spend several minutes admitting real full-client
// processes one at a time. The runner still owns phase-specific deadlines;
// this is only the native wait ceiling that prevents a child from expiring
// before the runner reaches its next readiness phase.
constexpr std::uint32_t kMaxAutomationTimeoutMilliseconds = 1800000;
Configuration config;
std::unique_ptr<NativeSocket> socketOwner;
std::deque<Packet> incoming;
struct PeerState
{
    IPaddress address{};
    int slot = 1;
    std::uint64_t sentSequence = 0;
    std::uint64_t receivedFrontier = 0;
    std::set<std::uint64_t> receivedSequences;
    bool joined = false;
    bool connectionReported = false;
    bool joinReported = false;
    bool mapReady = false;
    bool hasDone = false;
    std::uint64_t doneTick = 0;
    std::uint64_t doneFence = 0;
    bool shutdownAck = false;
    std::uint64_t faultSourceTick = ~std::uint64_t{0};
    std::uint64_t faultOrdinal = 0;
};
std::deque<PeerState> peers;
PeerState* findPeer(const IPaddress& address)
{
    for (auto& remote : peers)
        if (remote.address.host == address.host && remote.address.port == address.port) return &remote;
    return nullptr;
}
std::string participant() { return config.server ? "SERVER" : AutomatiaNetworkReplay::participantId(config.clientIndex); }
std::uint64_t canonicalTick = 0;
bool lateJoinCompleted = false;
bool readyRequested = false;
bool allPeers(const std::function<bool(const PeerState&)>& predicate)
{
    const int expected = config.server ? (config.lateJoinAt && canonicalTick < config.lateJoinAt ? 1 : config.clients) : 1;
    return peers.size() == static_cast<std::size_t>(expected)
        && std::all_of(peers.begin(), peers.end(), predicate);
}
std::uint64_t eventOrder = 0;
std::uint64_t grantTick = 0;
std::uint64_t grantFence = 0;
bool hasGrant = false;
bool sentMapReady = false;
bool sentJoined = false;
bool startupInitialized = false;
bool connectedReported = false;
bool startRequested = false;
bool locked = false;
bool admission = false;
bool done = false;
bool successful = false;
bool resultWritten = false;
bool endRequested = false;
bool shutdownObserved = false;
bool disconnectSent = false;
bool disconnectObserved = false;
bool incomingReliable = false;
bool incomingHasSequence = false;
std::uint32_t incomingProtocolSequence = 0;
bool injecting = false;
std::uint64_t unsupportedEvents = 0;
std::string failure;
std::string lastEvent;
std::string lastEventDirection;
std::string lastEventSender;
std::string phase = "STARTUP";
Clock::time_point startupAt;
Replay recording;
Replay playback;
AutomatiaReplay::Log logicalRecording;
AutomatiaReplay::Frame currentInput;
Json currentState = Json::object();
Json initialPlayer = Json::object();
bool movementObserved = false;
bool turnObserved = false;
Json firstDivergence = Json::object();
Json serverCheckpoint = Json::object();
AutomatiaBugCapsule::LoadedCapsule loadedNetworkCapsule;
bool capsuleBoundaryVerified = false;
std::vector<Json> hashes;
std::ofstream progressStream;
std::ofstream timelineStream;
std::ofstream networkStream;
std::ofstream faultStream;
std::uint64_t faultCount = 0;
std::uint64_t droppedCount = 0;
Json faultMetadata()
{
    return {{"scope", "unreliable_CLIENT_TO_SERVER_PMOV"},
        {"latency_ms", config.faults.latencyMs}, {"jitter_ms", config.faults.jitterMs},
        {"loss_parts_per_million", config.faults.lossPartsPerMillion},
        {"seed", config.faults.seed}, {"tick_rate", 50},
        {"rounding", "ceil_to_simulation_tick"}, {"scheduled_messages", faultCount},
        {"dropped_messages", droppedCount}};
}

void closeDescriptor(NativeDescriptor descriptor)
{
#ifdef WINDOWS
    closesocket(descriptor);
#else
    ::close(descriptor);
#endif
}
void writeDocument(const std::string& filename, const Json& document)
{
    std::ofstream output(std::filesystem::path(config.output) / filename,
        std::ios::binary | std::ios::trunc);
    if (output) { output << document.dump(2) << '\n'; }
}
int playerCount()
{
    int count = 0;
    for (int slot = 1; slot < MAXPLAYERS; ++slot)
        if (!client_disconnected[slot]) ++count;
    return count;
}
void progress(const std::string& name, Json fields = Json::object())
{
    if (!config.active) return;
    fields["automatia_network_progress_version"] = 1;
    fields["event"] = name;
    fields["participant"] = participant();
    fields["server_tick"] = canonicalTick;
    fields["local_tick"] = ticks;
    fields["phase"] = phase;
    fields["player_slot"] = config.server ? 0 : clientnum;
    fields["players_connected"] = playerCount();
    fields["last_network_event"] = lastEvent;
    progressStream << fields.dump() << '\n';
    progressStream.flush();
    std::cout << fields.dump() << std::endl;
}
void fail(const std::string& reason)
{
    if (done) return;
    failure = reason;
    done = true;
    successful = false;
    progress("SESSION_FAILED", {{"reason", reason}});
}
void put64(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint64_t value)
{
    for (int byte = 7; byte >= 0; --byte)
    { bytes[offset + byte] = static_cast<std::uint8_t>(value); value >>= 8; }
}
std::uint64_t get64(const std::uint8_t* bytes)
{
    std::uint64_t value = 0;
    for (int byte = 0; byte < 8; ++byte) value = (value << 8) | bytes[byte];
    return value;
}
int transmit(const std::vector<std::uint8_t>& bytes, const IPaddress& destination)
{
    if (!socketOwner || (!config.external && destination.host != htonl(INADDR_LOOPBACK))) return 0;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = destination.host;
    address.sin_port = destination.port;
    const int result = static_cast<int>(sendto(socketOwner->descriptor,
        reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()),
        0, reinterpret_cast<const sockaddr*>(&address), sizeof(address)));
    return result == static_cast<int>(bytes.size()) ? 1 : 0;
}
void control(const std::string& type, Json fields = Json::object(), PeerState* target = nullptr)
{
    fields["type"] = type;
    fields["tick"] = canonicalTick;
    fields["participant"] = participant();
    for (auto& remote : peers)
    {
        if (target && target != &remote) continue;
        fields["fence"] = remote.sentSequence;
        const std::string body = fields.dump();
        std::vector<std::uint8_t> bytes{'A','M','7','C'};
        bytes.insert(bytes.end(), body.begin(), body.end());
        if (!transmit(bytes, remote.address)) { fail("LOCAL_CONTROL_SEND_FAILED"); return; }
    }
}
AutomatiaReplay::Frame parseInputFrame(const Json& document)
{
    AutomatiaReplay::Frame frame;
    frame.tick = document.at("tick").get<std::uint64_t>();
    for (const auto& action : document.at("actions"))
        frame.actions.push_back({action.at("action").get<std::string>(),
            action.at("analog").get<float>(), action.at("binary").get<bool>()});
    return frame;
}
Json inputFrame(const AutomatiaReplay::Frame& frame)
{
    Json actions = Json::array();
    for (const auto& action : frame.actions)
        actions.push_back({{"action", action.action}, {"analog", action.analog},
            {"binary", action.binary}});
    return {{"tick", frame.tick}, {"actions", std::move(actions)}};
}
void processControl(const Json& document, PeerState& remote)
{
    const std::string type = document.value("type", "");
    if (document.value("participant", "") != (config.server ? AutomatiaNetworkReplay::participantId(remote.slot) : "SERVER"))
    { fail("CONTROL_PARTICIPANT_MISMATCH"); return; }
    if (type == "JOINED") remote.joined = true;
    else if (type == "MAP_READY") remote.mapReady = true;
    else if (type == "GRANT")
    {
        grantTick = document.at("tick").get<std::uint64_t>();
        grantFence = document.at("fence").get<std::uint64_t>();
        hasGrant = true;
    }
    else if (type == "DONE")
    {
        remote.doneTick = document.at("tick").get<std::uint64_t>();
        remote.doneFence = document.at("fence").get<std::uint64_t>();
        remote.hasDone = true;
        if (config.server && document.contains("input"))
            recording.clientInputs.push_back({AutomatiaNetworkReplay::participantId(remote.slot), remote.doneTick,
                parseInputFrame(document.at("input"))});
    }
    else if (type == "END") endRequested = true;
    else if (type == "SHUTDOWN") shutdownObserved = true;
    else if (type == "SHUTDOWN_ACK") remote.shutdownAck = true;
}
void pump()
{
    if (!socketOwner) return;
    for (int count = 0; count < 4096; ++count)
    {
        std::uint8_t bytes[NET_PACKET_SIZE + 8192]{};
        sockaddr_in address{};
#ifdef WINDOWS
        int addressSize = sizeof(address);
#else
        socklen_t addressSize = sizeof(address);
#endif
        const int length = static_cast<int>(recvfrom(socketOwner->descriptor,
            reinterpret_cast<char*>(bytes), sizeof(bytes), 0,
            reinterpret_cast<sockaddr*>(&address), &addressSize));
        if (length < 0) break;
        if ((!config.external && address.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) || length < 4) continue;
        const IPaddress source{address.sin_addr.s_addr, address.sin_port};
        if (config.external && !config.server
            && (source.host != net_server.host || source.port != net_server.port)) continue;
        auto* remote = findPeer(source);
        if (!remote)
        {
            if (!config.server || peers.size() >= static_cast<std::size_t>(config.clients) || (!intro && !(config.lateJoinAt && canonicalTick == config.lateJoinAt && !lateJoinCompleted))) continue;
            PeerState added; added.address = source; added.slot = static_cast<int>(peers.size()) + 1;
            peers.push_back(std::move(added)); remote = &peers.back();
        }
        if (std::memcmp(bytes, "AM7C", 4) == 0)
        {
            try { processControl(Json::parse(bytes + 4, bytes + length), *remote); }
            catch (const std::exception&) { fail("INVALID_LOCAL_CONTROL"); }
        }
        else if (length >= 20 && std::memcmp(bytes, "AM7P", 4) == 0
            && length - 20 <= NET_PACKET_SIZE)
        {
            const std::uint64_t sequence = get64(bytes + 12);
            if (sequence == 0 || sequence <= remote->receivedFrontier
                || !remote->receivedSequences.insert(sequence).second) continue;
            while (remote->receivedSequences.erase(remote->receivedFrontier + 1)) ++remote->receivedFrontier;
            Packet packet;
            packet.bytes.assign(bytes + 20, bytes + length);
            packet.sender = source;
            packet.tick = get64(bytes + 4);
            packet.sequence = sequence;
            packet.deliveryTick = packet.tick;
            // SAFE/GOTP, lifecycle controls and authoritative server updates retain
            // their ordinary semantics. Only the test PMOV receive boundary faults.
            if (locked && config.server && config.faults.enabled()
                && packet.bytes.size() >= 4 && std::memcmp(packet.bytes.data(), "PMOV", 4) == 0)
            {
                if (remote->faultSourceTick != packet.tick) { remote->faultSourceTick = packet.tick; remote->faultOrdinal = 0; }
                const auto ordinal = remote->faultOrdinal++;
                const auto decision = AutomatiaNetworkFault::schedule(config.faults, packet.tick, ordinal);
                ++faultCount;
                if (decision.dropped) ++droppedCount;
                faultStream << Json({{"source_tick", packet.tick}, {"ordinal", ordinal},
                    {"delivery_tick", decision.deliveryTick}, {"dropped", decision.dropped},
                    {"participant", AutomatiaNetworkReplay::participantId(remote->slot)}, {"message_type", "PMOV"}}).dump() << '\n';
                faultStream.flush();
                if (decision.dropped) continue;
                packet.deliveryTick = decision.deliveryTick;
            }
            incoming.push_back(std::move(packet));
            if (incoming.size() > 4096) { fail("LOCAL_PACKET_QUEUE_LIMIT"); break; }
        }
    }
}
bool waitFor(const std::function<bool()>& condition, const std::string& timeout)
{
    const auto deadline = Clock::now() + std::chrono::milliseconds(config.timeoutMilliseconds);
    while (!done && !condition())
    {
        pump();
        if (Clock::now() >= deadline) { fail(timeout); break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return !done && condition();
}
void drainGameplay()
{
    admission = true;
    if (config.server) serverHandleMessages(50); else clientHandleMessages(50);
    admission = false;
}
void drainCurrentPhase()
{
    admission = true;
    if (intro) MainMenu::automatiaNetworkPollLobby(); else drainGameplay();
    admission = false;
}
void sendDisconnect(int slot)
{
    if (!net_packet || !net_sock || peers.empty()) { fail("DISCONNECT_WITHOUT_TRANSPORT"); return; }
    std::memcpy(net_packet->data, "DISC", 4);
    net_packet->data[4] = static_cast<Uint8>(slot);
    net_packet->len = 5;
    net_packet->address = peers.front().address;
    sendPacketSafe(net_sock, -1, net_packet, 0);
}
void finishClient()
{
    phase = "SHUTDOWN";
    if (!disconnectSent)
    {
        disconnectSent = true;
        sendDisconnect(clientnum);
        progress("DISCONNECT_SENT");
    }
    if (!waitFor([](){ return shutdownObserved; }, "SERVER_SHUTDOWN_TIMEOUT")) return;
    disconnectObserved = true; // server acknowledgement follows its real DISC handler
    progress("CLIENT_DISCONNECTED");
    control("SHUTDOWN_ACK");
    if (done) return;
    successful = connectedReported && sentJoined && disconnectObserved;
    done = true;
    progress("SESSION_COMPLETE", {{"status", successful ? "PASS" : "FAIL"}});
}
void finishServer()
{
    phase = "SHUTDOWN";
    control("END");
    if (!waitFor([](){ drainCurrentPhase(); return allPeers([](const PeerState& remote){ return client_disconnected[remote.slot]; }); }, "CLIENT_DISCONNECT_TIMEOUT")) return;
    disconnectObserved = true;
    progress("CLIENT_DISCONNECTED");
    control("SHUTDOWN");
    if (!waitFor([](){ return allPeers([](const PeerState& remote){ return remote.shutdownAck; }); }, "SHUTDOWN_TIMEOUT")) return;
    successful = connectedReported && sentJoined && disconnectObserved && allPeers([](const PeerState& remote){ return remote.shutdownAck; });
    done = true;
    progress("SERVER_SHUTDOWN");
    progress("SESSION_COMPLETE", {{"status", successful ? "PASS" : "FAIL"}});
}
void applyClientInput()
{
    currentInput = {};
    currentInput.tick = ticks;
    if (!config.replayPath.empty())
    {
        const auto found = std::find_if(playback.clientInputs.begin(), playback.clientInputs.end(),
            [](const AutomatiaNetworkReplay::ClientInput& input)
            { return input.participant == participant() && input.serverTick == canonicalTick; });
        if (found == playback.clientInputs.end()) { fail("MISSING_CLIENT_LOGICAL_REPLAY_TICK"); return; }
        currentInput = found->frame;
        if (currentInput.tick != ticks) { fail("CLIENT_TICK_MAPPING_MISMATCH"); return; }
    }
    else
    {
        // Existing semantic actions consumed by the ordinary Player movement path.
        const bool forward = canonicalTick >= 20 && canonicalTick < 50;
        const bool turn = canonicalTick >= 50 && canonicalTick < 60;
        currentInput.actions = {{"Move Forward", forward ? 1.0f : 0.0f, forward},
            {"Turn Right", turn ? 1.0f : 0.0f, turn}};
    }
    // Network player slots proxy their local controls through input slot zero.
    auto& input = Input::inputs[0];
    input.clearSemanticInputs();
    for (const auto& action : currentInput.actions)
        input.setSemanticInput(action.action, action.analog, action.binary);
    logicalRecording.frames.push_back(currentInput);
    recording.clientInputs.push_back({participant(), canonicalTick, currentInput});
}
void injectRecordedInputs()
{
    if (config.replayPath.empty() || !config.server) return;
    for (const auto& event : playback.events)
    {
        if (event.serverTick != canonicalTick || event.direction
            != AutomatiaNetworkReplay::Direction::CLIENT_TO_SERVER
            || event.messageType != "PMOV") continue;
        std::vector<std::uint8_t> bytes;
        std::string error;
        if (!AutomatiaNetworkReplay::encodeMessage(event.messageType, event.payload,
            event.direction, bytes, error)) { fail("REPLAY_MESSAGE_INVALID: " + error); return; }
        if (bytes.size() > static_cast<std::size_t>(net_packet->maxlen))
            { fail("REPLAY_MESSAGE_TOO_LARGE"); return; }
        std::memcpy(net_packet->data, bytes.data(), bytes.size());
        net_packet->len = static_cast<int>(bytes.size());
        const auto sender = std::find_if(playback.participants.begin(), playback.participants.end(),
            [&](const AutomatiaNetworkReplay::Participant& entry){ return entry.id == event.sender; });
        if (sender == playback.participants.end() || sender->playerSlot < 1 || sender->playerSlot >= MAXPLAYERS)
        { fail("REPLAY_PARTICIPANT_SLOT_INVALID"); return; }
        net_packet->address = net_clients[sender->playerSlot - 1];
        injecting = true;
        beginIncomingApplication(net_packet);
        incomingReliable = event.reliability == AutomatiaNetworkReplay::Reliability::RELIABLE;
        incomingHasSequence = event.hasProtocolSequence;
        incomingProtocolSequence = event.protocolSequence;
        serverHandlePacket();
        injecting = false;
    }
}
void capture(const UDPpacket* packet, bool outgoing, bool reliable,
    bool hasSequence, std::uint32_t sequence)
{
    if (!config.active || !packet || packet->len < 4 || injecting && outgoing) return;
    const auto direction = (config.server == outgoing)
        ? AutomatiaNetworkReplay::Direction::SERVER_TO_CLIENT
        : AutomatiaNetworkReplay::Direction::CLIENT_TO_SERVER;
    std::string tag;
    Json payload;
    std::string error;
    if (!AutomatiaNetworkReplay::decodeMessage(packet->data, packet->len, direction, tag, payload, error))
    {
        const std::string header(reinterpret_cast<const char*>(packet->data), 4);
        if (header == "SAFE" || header == "GOTP") return;
        ++unsupportedEvents;
        networkStream << Json({{"server_tick", canonicalTick}, {"order", eventOrder++},
            {"message_type", header}, {"diagnostic_only", true},
            {"payload_recorded", false}}).dump() << '\n';
        return;
    }
    AutomatiaNetworkReplay::Event event;
    event.serverTick = canonicalTick;
    event.order = eventOrder++;
    event.direction = direction;
    const auto* remote = findPeer(packet->address);
    const std::string clientIdentity = config.server && remote ? AutomatiaNetworkReplay::participantId(remote->slot) : participant();
    event.sender = direction == AutomatiaNetworkReplay::Direction::CLIENT_TO_SERVER ? clientIdentity : "SERVER";
    event.recipient = direction == AutomatiaNetworkReplay::Direction::CLIENT_TO_SERVER ? "SERVER" : clientIdentity;
    event.messageType = tag;
    event.payload = std::move(payload);
    event.reliability = reliable ? AutomatiaNetworkReplay::Reliability::RELIABLE
        : AutomatiaNetworkReplay::Reliability::UNRELIABLE;
    event.hasProtocolSequence = hasSequence;
    event.protocolSequence = sequence;
    recording.events.push_back(event);
    lastEvent = tag;
    lastEventDirection = AutomatiaNetworkReplay::directionName(direction);
    lastEventSender = event.sender;
    networkStream << Json({{"server_tick", canonicalTick}, {"order", event.order},
        {"sender", event.sender}, {"recipient", event.recipient}, {"message_type", tag},
        {"direction", AutomatiaNetworkReplay::directionName(direction)},
        {"reliability", AutomatiaNetworkReplay::reliabilityName(event.reliability)},
        {"payload", event.payload}}).dump() << '\n';
    networkStream.flush();
}
}

bool configure(int argc, char** argv, std::string& error)
{
    std::string role;
    try
    {
        for (int index = 1; index < argc; ++index)
        {
            const std::string arg = argv[index];
            auto value = [&](const std::string& prefix) { return arg.substr(prefix.size()); };
            if (arg.rfind("--automatia-network-role=", 0) == 0) role = value("--automatia-network-role=");
            else if (arg.rfind("--automatia-network-port=", 0) == 0)
            {
                const auto selected = std::stoul(value("--automatia-network-port="));
                if (selected < 1024 || selected > 65535) throw std::runtime_error("test port must be 1024..65535");
                config.port = static_cast<std::uint16_t>(selected);
            }
            else if (arg.rfind("--automatia-network-clients=", 0) == 0) config.clients = std::stoi(value("--automatia-network-clients="));
            else if (arg.rfind("--automatia-network-late-join-at=", 0) == 0) config.lateJoinAt = std::stoull(value("--automatia-network-late-join-at="));
            else if (arg.rfind("--automatia-network-client-index=", 0) == 0) config.clientIndex = std::stoi(value("--automatia-network-client-index="));
            else if (arg.rfind("--automatia-network-scenario=", 0) == 0) config.scenario = value("--automatia-network-scenario=");
            else if (arg.rfind("--automatia-network-transport=", 0) == 0)
            {
                const auto selected = value("--automatia-network-transport=");
                if (selected == "local") config.transport = "MULTIPLAYER_LOCAL";
                else if (selected == "lan") config.transport = "MULTIPLAYER_LAN";
                else if (selected == "wan") config.transport = "MULTIPLAYER_WAN";
                else throw std::runtime_error("network transport must be local, lan, or wan");
            }
            else if (arg == "--automatia-network-allow-external") config.external = true;
            else if (arg.rfind("--automatia-network-bind-address=", 0) == 0)
                config.bindAddress = value("--automatia-network-bind-address=");
            else if (arg.rfind("--automatia-network-server-address=", 0) == 0)
                config.serverAddress = value("--automatia-network-server-address=");
            else if (arg.rfind("--automatia-network-output=", 0) == 0) config.output = value("--automatia-network-output=");
            else if (arg.rfind("--automatia-network-seed=", 0) == 0) config.seed = static_cast<std::uint32_t>(std::stoul(value("--automatia-network-seed=")));
            else if (arg.rfind("--automatia-network-ticks=", 0) == 0) config.steps = std::stoull(value("--automatia-network-ticks="));
            else if (arg.rfind("--automatia-network-timeout-ms=", 0) == 0) config.timeoutMilliseconds = static_cast<std::uint32_t>(std::stoul(value("--automatia-network-timeout-ms=")));
            else if (arg.rfind("--automatia-network-latency-ms=", 0) == 0) config.faults.latencyMs = std::stoul(value("--automatia-network-latency-ms="));
            else if (arg.rfind("--automatia-network-jitter-ms=", 0) == 0) config.faults.jitterMs = std::stoul(value("--automatia-network-jitter-ms="));
            else if (arg.rfind("--automatia-network-loss-ppm=", 0) == 0) config.faults.lossPartsPerMillion = std::stoul(value("--automatia-network-loss-ppm="));
            else if (arg.rfind("--automatia-network-fault-seed=", 0) == 0) config.faults.seed = std::stoul(value("--automatia-network-fault-seed="));
            else if (arg.rfind("--automatia-network-trace-tick=", 0) == 0) config.traceTick = std::stoull(value("--automatia-network-trace-tick="));
            else if (arg.rfind("--automatia-network-capsule=", 0) == 0) config.capsulePath = value("--automatia-network-capsule=");
            else if (arg.rfind("--automatia-network-replay=", 0) == 0) config.replayPath = value("--automatia-network-replay=");
            else if (arg.rfind("--automatia-test-exit-at-server-tick=", 0) == 0)
                config.testExitAtServerTick = std::stoll(value("--automatia-test-exit-at-server-tick="));
            else if (arg.rfind("--automatia-test-exit-at-client-tick=", 0) == 0)
                config.testExitAtClientTick = std::stoll(value("--automatia-test-exit-at-client-tick="));
        }
        if (role.empty()) { error.clear(); return true; }
        if (role != "server" && role != "client") throw std::runtime_error("network role must be server or client");
        if (!config.port || config.output.empty()) throw std::runtime_error("network session requires a test port and output directory");
        if (config.external && config.transport == "MULTIPLAYER_LOCAL")
            throw std::runtime_error("external network sessions require lan or wan transport");
        if (!config.external && config.transport != "MULTIPLAYER_LOCAL")
            throw std::runtime_error("lan or wan transport requires --automatia-network-allow-external");
        if (config.external && config.clients != 1)
            throw std::runtime_error("external network acceptance supports exactly one remote client");
        if (config.external && config.serverAddress.empty())
            throw std::runtime_error("external network client requires a server address");
        if (config.bindAddress.empty()) throw std::runtime_error("network bind address cannot be empty");
        if (config.clients < 1 || config.clients > kMaxRemoteClients
            || config.clientIndex < 1 || config.clientIndex > config.clients)
            throw std::runtime_error("invalid participant count/index: dedicated automation permits 1.."
                + std::to_string(kMaxRemoteClients) + " remote player clients for MAXPLAYERS="
                + std::to_string(MAXPLAYERS));
        if (config.lateJoinAt && (config.clients != 2 || config.lateJoinAt >= config.steps || config.scenario != "movement"))
            throw std::runtime_error("late join requires two movement clients and an in-range join tick");
        if (config.scenario != "connection" && config.scenario != "movement") throw std::runtime_error("unknown multiplayer scenario");
        if (config.steps < 1 || config.steps > 10000 || config.timeoutMilliseconds < 100
            || config.timeoutMilliseconds > kMaxAutomationTimeoutMilliseconds)
            throw std::runtime_error("invalid multiplayer tick/timeout bounds");
        if (config.testExitAtServerTick < -1 || config.testExitAtClientTick < -1
            || config.testExitAtServerTick > static_cast<std::int64_t>(config.steps)
            || config.testExitAtClientTick > static_cast<std::int64_t>(config.steps))
            throw std::runtime_error("controlled test exit tick must be -1 or within the requested session");
        if (config.faults.latencyMs > 1000 || config.faults.jitterMs > 1000
            || config.faults.lossPartsPerMillion > 50000) throw std::runtime_error("invalid test fault bounds");
        if (!config.replayPath.empty() && !AutomatiaNetworkReplay::load(config.replayPath, playback, error)) return false;
        if (!config.capsulePath.empty())
        {
            if (!config.replayPath.empty()) throw std::runtime_error("choose either a network replay or capsule");
            if (!AutomatiaBugCapsule::load(config.capsulePath, loadedNetworkCapsule, error)) return false;
            if (!loadedNetworkCapsule.hasNetworkReplay || loadedNetworkCapsule.manifest.checkpointTick != 0
                || loadedNetworkCapsule.checkpoint.value("resume_scope", "") != "verified_initial_scene_reconstruction")
                throw std::runtime_error("network capsule requires a supported initial server checkpoint");
            playback = loadedNetworkCapsule.networkReplay;
            config.replayPath = (std::filesystem::path(config.capsulePath) / "network_replay.json").string();
            if (playback.session.value("seed", 0U) != config.seed || playback.session.value("scenario", "") != config.scenario
                || playback.failureTick != config.steps) throw std::runtime_error("network capsule session configuration mismatch");
        }
        config.active = true;
        config.server = role == "server";
        if (!config.server && config.clientIndex > 1 && config.lateJoinAt) canonicalTick = config.lateJoinAt;
        std::filesystem::create_directories(config.output);
        progressStream.open(std::filesystem::path(config.output) / "progress.jsonl", std::ios::trunc);
        timelineStream.open(std::filesystem::path(config.output) / "timeline.jsonl", std::ios::trunc);
        networkStream.open(std::filesystem::path(config.output) / "network_timeline.jsonl", std::ios::trunc);
        faultStream.open(std::filesystem::path(config.output) / "fault_schedule.jsonl", std::ios::trunc);
        if (!progressStream || !timelineStream || !networkStream || !faultStream) throw std::runtime_error("cannot create session evidence files");
        recording.participants = {{"SERVER", AutomatiaNetworkReplay::Role::SERVER_ROLE, 0}};
        for (int slot = 1; slot <= config.clients; ++slot)
            recording.participants.push_back({AutomatiaNetworkReplay::participantId(slot), AutomatiaNetworkReplay::Role::CLIENT_ROLE, slot});
        recording.session = {{"scenario", config.scenario}, {"seed", config.seed}, {"clients", config.clients},
            {"remote_clients", config.clients}, {"total_active_player_characters", config.clients},
            {"server_mode", "dedicated"}, {"server_player_slot", nullptr}, {"late_join_at", config.lateJoinAt},
            {"transport", config.transport}, {"bind_address", config.bindAddress},
            {"server_address", config.serverAddress}, {"port", config.port},
            {"network_replay_version", 1}, {"bug_capsule_version", 1},
            {"flame_visibility_culling", false}, {"item_uid_origin", 1000000},
            {"replay_scope", "typed_PMOV_authoritative_input"}, {"faults", faultMetadata()}};
        headless = true;
        no_sound = true;
        fullscreen = 0;
        borderless = false;
        xres = 320;
        yres = 200;
        headlessServerVisibility = HEADLESS_VISIBILITY_LAN;
        headlessServerPort = config.port;
        std::strncpy(headlessBindAddress, config.bindAddress.c_str(), sizeof(headlessBindAddress) - 1);
        headlessBindAddress[sizeof(headlessBindAddress) - 1] = '\0';
        headlessAutoStart = false;
        headlessAutosaveIntervalSeconds = 0;
        headlessCharacterSaveIntervalSeconds = 0;
#ifdef STEAMWORKS
        steamRuntimeDisableByCommandLine();
#endif
        error.clear();
        return true;
    }
    catch (const std::exception& exception) { error = exception.what(); return false; }
}
bool enabled() { return config.active; }
bool isServer() { return config.server; }
bool isExternal() { return config.active && config.external; }
bool isLateJoinClient() { return config.active && !config.server && config.lateJoinAt && config.clientIndex > 1; }
bool simulationLocked() { return config.active && locked; }
bool completed() { return done; }
bool passed() { return done && successful; }
const std::string& failureReason() { return failure; }
std::uint16_t port() { return config.port; }
std::uint32_t seed() { return config.seed; }
int participantCount() { return config.clients; }
int expectedClientSlot() { return config.clientIndex; }
std::uint64_t authoritativeTick() { return canonicalTick; }
const std::string& transport() { return config.transport; }
const std::string& bindAddress() { return config.bindAddress; }
const std::string& serverAddress() { return config.serverAddress; }
UDPsocket openConfigured(std::uint16_t requestedPort)
{
    if (!config.active) return nullptr;
    if (socketOwner) close(reinterpret_cast<UDPsocket>(socketOwner.get()));
    socketOwner = std::make_unique<NativeSocket>();
    socketOwner->descriptor = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socketOwner->descriptor == invalidDescriptor) { socketOwner.reset(); fail("LOOPBACK_SOCKET_CREATE_FAILED"); return nullptr; }
#ifdef WINDOWS
    BOOL exclusive = TRUE;
    setsockopt(socketOwner->descriptor, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
        reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));
#endif
    IPaddress resolved{};
    if (SDLNet_ResolveHost(&resolved, config.bindAddress.c_str(), requestedPort) == -1)
    {
        closeDescriptor(socketOwner->descriptor);
        socketOwner.reset();
        fail(config.external ? "EXTERNAL_BIND_ADDRESS_RESOLVE_FAILED" : "LOOPBACK_BIND_ADDRESS_RESOLVE_FAILED");
        return nullptr;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = resolved.host;
    address.sin_port = resolved.port;
    if (bind(socketOwner->descriptor, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0)
    { closeDescriptor(socketOwner->descriptor); socketOwner.reset(); fail(config.external ? "EXTERNAL_BIND_FAILED" : "LOOPBACK_BIND_FAILED"); return nullptr; }
#ifdef WINDOWS
    u_long nonblocking = 1;
    ioctlsocket(socketOwner->descriptor, FIONBIO, &nonblocking);
#else
    fcntl(socketOwner->descriptor, F_SETFL, O_NONBLOCK);
#endif
    sockaddr_in bound{};
#ifdef WINDOWS
    int boundSize = sizeof(bound);
#else
    socklen_t boundSize = sizeof(bound);
#endif
    if (getsockname(socketOwner->descriptor, reinterpret_cast<sockaddr*>(&bound), &boundSize) != 0
        || (!config.external && bound.sin_addr.s_addr != htonl(INADDR_LOOPBACK))
        || (requestedPort && bound.sin_port != htons(requestedPort)))
    {
        closeDescriptor(socketOwner->descriptor);
        socketOwner.reset();
        fail(config.external ? "EXTERNAL_BIND_VERIFICATION_FAILED" : "LOOPBACK_BIND_VERIFICATION_FAILED");
        return nullptr;
    }
    return reinterpret_cast<UDPsocket>(socketOwner.get());
}
UDPsocket openLoopback(std::uint16_t requestedPort)
{
    return openConfigured(requestedPort);
}
bool ownsSocket(UDPsocket socket) { return socketOwner && socket == reinterpret_cast<UDPsocket>(socketOwner.get()); }
int send(UDPsocket socket, const UDPpacket* packet)
{
    if (!ownsSocket(socket) || !packet || packet->len < 4 || packet->len > NET_PACKET_SIZE) return 0;
    std::vector<std::uint8_t> bytes(20 + packet->len);
    std::memcpy(bytes.data(), "AM7P", 4);
    put64(bytes, 4, canonicalTick);
    auto* remote = findPeer(packet->address);
    if (!remote && !config.server && peers.empty())
    { PeerState added; added.address = packet->address; added.slot = config.clientIndex; peers.push_back(std::move(added)); remote = &peers.back(); }
    if (!remote) return 0;
    put64(bytes, 12, ++remote->sentSequence);
    std::memcpy(bytes.data() + 20, packet->data, packet->len);
    return transmit(bytes, packet->address);
}
int receive(UDPsocket socket, UDPpacket* packet)
{
    if (!ownsSocket(socket)) return SDLNet_UDP_Recv(socket, packet);
    if (!packet) return 0;
    pump();
    if (locked && !admission) return 0;
    while (!incoming.empty())
    {
        const auto ready = std::find_if(incoming.begin(), incoming.end(), [](const Packet& queued)
            { return !locked || queued.deliveryTick <= canonicalTick; });
        if (ready == incoming.end()) return 0;
        Packet selected = std::move(*ready);
        incoming.erase(ready);
        if (locked && selected.tick > canonicalTick) { fail("FUTURE_TICK_APPLICATION_PACKET"); return 0; }
        if (config.server && locked && !config.replayPath.empty()
            && selected.bytes.size() >= 4 && std::memcmp(selected.bytes.data(), "PMOV", 4) == 0) continue;
        if (selected.bytes.size() > static_cast<std::size_t>(packet->maxlen)) continue;
        std::memcpy(packet->data, selected.bytes.data(), selected.bytes.size());
        packet->len = static_cast<int>(selected.bytes.size());
        packet->address = selected.sender;
        packet->channel = -1;
        return 1;
    }
    return 0;
}
void close(UDPsocket socket)
{
    if (!ownsSocket(socket)) return;
    closeDescriptor(socketOwner->descriptor);
    socketOwner.reset();
    incoming.clear();
}
void beginIncomingApplication(const UDPpacket* packet)
{
    incomingReliable = packet && packet->len >= 13 && std::memcmp(packet->data, "SAFE", 4) == 0;
    incomingHasSequence = incomingReliable;
    incomingProtocolSequence = incomingReliable ? SDLNet_Read32(packet->data + 5) : 0;
}
void captureIncomingApplication(const UDPpacket* packet)
{
    capture(packet, false, incomingReliable, incomingHasSequence, incomingProtocolSequence);
}
void captureOutgoingApplication(const UDPpacket* packet, bool reliable,
    bool hasProtocolSequence, std::uint32_t protocolSequence)
{
    capture(packet, true, reliable, hasProtocolSequence, protocolSequence);
}
void updateStartup()
{
    if (!config.active || done) return;
    if (!startupInitialized)
    {
        startupInitialized = true;
        startupAt = Clock::now();
        local_rng.seedBytes(&config.seed, sizeof(config.seed));
        net_rng.seedBytes(&config.seed, sizeof(config.seed));
        if (config.server)
        {
            progress("SERVER_STARTING");
            if (!MainMenu::headlessStartDedicatedServer()) { fail("SERVER_STARTUP_FAILED"); return; }
            progress("SERVER_READY", {{"transport", config.transport}, {"bind_address", config.bindAddress}, {"port", config.port}});
        }
        else
        {
            progress("CLIENT_CONNECTING", {{"transport", config.transport}, {"server_address", config.serverAddress}, {"port", config.port}});
            if (!MainMenu::automatiaNetworkConnect(config.serverAddress.c_str(), config.port)) { fail("CLIENT_CONNECT_FAILED"); return; }
            if (!findPeer(net_server))
            { PeerState server; server.address = net_server; server.slot = config.clientIndex; peers.push_back(std::move(server)); }
        }
    }
    pump();
    if (endRequested && !config.server) { finishClient(); return; }
    if (intro) MainMenu::automatiaNetworkPollLobby();
    if (config.server)
    {
        for (auto& remote : peers)
        {
            const bool realSlot = !client_disconnected[remote.slot] && net_clients
                && net_clients[remote.slot - 1].host == remote.address.host
                && net_clients[remote.slot - 1].port == remote.address.port;
            if (realSlot && !remote.connectionReported)
            { remote.connectionReported = true; progress("CLIENT_CONNECTED", {{"assigned_player_slot", remote.slot}, {"client_participant", AutomatiaNetworkReplay::participantId(remote.slot)}}); }
            if (realSlot && remote.joined && !remote.joinReported)
            { remote.joinReported = true; progress("CLIENT_JOINED", {{"assigned_player_slot", remote.slot}, {"client_participant", AutomatiaNetworkReplay::participantId(remote.slot)}}); }
        }
        connectedReported = allPeers([](const PeerState& remote){ return remote.connectionReported; });
        sentJoined = allPeers([](const PeerState& remote){ return remote.joinReported; });
    }
    else if (receivedclientnum)
    {
        if (clientnum != config.clientIndex) { fail("UNEXPECTED_PLAYER_SLOT"); return; }
        if (!connectedReported)
        { connectedReported = true; progress("CLIENT_CONNECTED", {{"assigned_player_slot", clientnum}}); }
        if (!sentJoined)
        { sentJoined = true; control("JOINED"); progress("CLIENT_JOINED"); }
        if (config.lateJoinAt && config.clientIndex > 1 && !readyRequested)
        { readyRequested = true; MainMenu::automatiaNetworkReadyClient(); progress("LATE_JOIN_CHARACTER_READY"); }
    }
    if (config.server && sentJoined && config.scenario == "connection") { finishServer(); return; }
    if (config.server && sentJoined && !startRequested)
    {
        startRequested = true;
        MainMenu::automatiaNetworkStartGame();
    }
    if (!locked && Clock::now() - startupAt > std::chrono::milliseconds(config.timeoutMilliseconds))
        fail(connectedReported ? "JOIN_OR_MAP_TIMEOUT" : "CLIENT_CONNECTION_TIMEOUT");
}
bool tracingSimulationTick()
{ return config.active && config.server && locked && canonicalTick == config.traceTick; }
void recordBehaviorTrace(const Json& fields)
{
    if (!tracingSimulationTick()) return;
    std::ofstream trace(std::filesystem::path(config.output) / "behavior_trace.jsonl", std::ios::app);
    Json line = fields;
    line["server_tick"] = canonicalTick;
    trace << line.dump() << '\n';
}
void prepareGameStart()
{
    if (!config.active) return;
    // Fresh test scenes recreate characters through ordinary doNewGame. Lobby
    // item allocations are excluded from the scene allocator origin, not hashes.
    itemuids = 1000000;
    for (auto* stream : {&local_rng, &net_rng, &map_rng, &map_server_rng, &map_sequence_rng})
        stream->seedBytes(&config.seed, sizeof(config.seed));
}
bool beforeSimulationTick()
{
    if (!config.active) return true;
    if (done) return false;
    if (intro || loading || config.scenario == "connection") return true;
    if (!sentMapReady)
    {
        sentMapReady = true;
        recording.map = map.filename;
        recording.mapInstance = worldState.activeIdentity() ? worldState.activeIdentity()->key() : "";
        recording.serverTickOrigin = ticks;
        control("MAP_READY");
        progress("MAP_LOADED", {{"map", recording.map}, {"map_instance", recording.mapInstance}});
    }
    if (!waitFor([](){ return allPeers([](const PeerState& remote){ return remote.mapReady; }); }, "MAP_READINESS_TIMEOUT")) return false;
    if (!locked)
    {
        locked = true;
        phase = "SIMULATION";
        canonicalTick = !config.server && config.clientIndex > 1 && config.lateJoinAt ? config.lateJoinAt : 0;
        ticks = static_cast<Uint32>(canonicalTick);
        // Reseed all replay-relevant global streams at the synchronized boundary.
        local_rng.seedBytes(&config.seed, sizeof(config.seed));
        net_rng.seedBytes(&config.seed, sizeof(config.seed));
        if (config.server)
        {
            std::string checkpointError;
            if (!automatiaNetworkCaptureCheckpoint((std::filesystem::path(config.output) / "bug-capsule").string(),
                serverCheckpoint, checkpointError))
            { fail("SERVER_CHECKPOINT_FAILED: " + checkpointError); return false; }
            if (!config.capsulePath.empty())
            {
                if (serverCheckpoint.at("boundary_hashes") != loadedNetworkCapsule.checkpoint.at("boundary_hashes"))
                { fail("CAPSULE_INITIAL_BOUNDARY_DIVERGENCE"); return false; }
                capsuleBoundaryVerified = true;
                progress("CHECKPOINT_RECONSTRUCTED");
            }
        }
        progress("GAME_STARTED");
        progress("REPLAY_STARTED", {{"mode", config.replayPath.empty() ? "record" : "playback"}});
        if (config.server) control("GRANT");
    }
    if (config.server)
    {
        if (!waitFor([](){ return allPeers([](const PeerState& remote){ return remote.hasDone && remote.doneTick == canonicalTick && remote.receivedFrontier >= remote.doneFence; }); }, "CLIENT_SIMULATION_TIMEOUT")) return false;
        for (auto& remote : peers) remote.hasDone = false;
        // Stable participant order at the application boundary; physical UDP
        // arrival order never decides which client movement handler runs first.
        std::stable_sort(incoming.begin(), incoming.end(), [](const Packet& a, const Packet& b)
        {
            const auto* pa = findPeer(a.sender); const auto* pb = findPeer(b.sender);
            if (a.deliveryTick != b.deliveryTick) return a.deliveryTick < b.deliveryTick;
            if (pa && pb && pa->slot != pb->slot) return pa->slot < pb->slot;
            return a.sequence < b.sequence;
        });
        drainGameplay();
        injectRecordedInputs();
    }
    else
    {
        if (!waitFor([](){ return endRequested || (hasGrant && grantTick == canonicalTick && !peers.empty() && peers.front().receivedFrontier >= grantFence); }, "SERVER_SIMULATION_TIMEOUT")) return false;
        if (endRequested) { finishClient(); return false; }
        hasGrant = false;
        drainGameplay();
        applyClientInput();
    }
    return !done;
}
void afterSimulationTick()
{
    if (!config.active || !locked || done) return;
    if (!config.server) control("DONE", {{"input", inputFrame(currentInput)}});
    if (canonicalTick % 25 == 0) progress("HEARTBEAT", {{"map", recording.map}});
    ++canonicalTick;
    const bool controlledServerExit = config.server && config.testExitAtServerTick >= 0
        && canonicalTick >= static_cast<std::uint64_t>(config.testExitAtServerTick);
    const bool controlledClientExit = !config.server && config.testExitAtClientTick >= 0
        && canonicalTick >= static_cast<std::uint64_t>(config.testExitAtClientTick);
    if (controlledServerExit || controlledClientExit)
    {
        failure = "CONTROLLED_TEST_EXIT";
        successful = false;
        done = true;
        progress("CONTROLLED_TEST_EXIT", {{"controlled_exit", true}, {"exit_tick", canonicalTick}});
        finish();
        std::exit(70);
    }
    if (config.server)
    {
        if (canonicalTick >= config.steps)
        {
            const bool stopped = currentState.contains("player")
                && currentState["player"]["velocity"][0] == 0.0
                && currentState["player"]["velocity"][1] == 0.0;
            if (!movementObserved || !turnObserved || !stopped)
            { fail("MOVEMENT_OR_TURN_NOT_OBSERVED"); return; }
            progress("REPLAY_COMPLETE"); finishServer();
        }
        else
        {
            if (config.lateJoinAt && canonicalTick == config.lateJoinAt && !lateJoinCompleted)
            {
                progress("LATE_JOIN_READY", {{"joining_participant", "CLIENT_2"}, {"world_changed", movementObserved}});
                if (!waitFor([]()
                    {
                        drainGameplay();
                        return allPeers([](const PeerState& remote)
                            { return remote.joined && remote.mapReady && serverPlayerCanReceiveGameplayUpdates(remote.slot); });
                    }, "LATE_JOIN_CATCHUP_TIMEOUT")) return;
                // Validate slot allocation against the real live roster after catch-up.
                for (auto& remote : peers)
                {
                    if (client_disconnected[remote.slot] || !players[remote.slot] || !players[remote.slot]->entity
                        || net_clients[remote.slot - 1].host != remote.address.host
                        || net_clients[remote.slot - 1].port != remote.address.port)
                    { fail("LATE_JOIN_ROSTER_OR_ENTITY_INVALID"); return; }
                    remote.connectionReported = true; remote.joinReported = true;
                    // The late joiner missed the initial server MAP_READY
                    // broadcast; replay the same typed barrier directly to
                    // that peer before issuing the next simulation grant.
                    if (remote.slot > 1)
                        control("MAP_READY", {}, &remote);
                }
                connectedReported = sentJoined = true;
                lateJoinCompleted = true;
                progress("LATE_JOIN_COMPLETE", {{"assigned_player_slot", 2}, {"map", recording.map}});
            }
            control("GRANT");
        }
    }
}
void recordState(const Json& state)
{
    if (!config.active || !locked || done) return;
    currentState = state;
    if (state.contains("player"))
    {
        const auto& player = state["player"];
        if (initialPlayer.empty()) initialPlayer = player;
        movementObserved = movementObserved || player.at("position")[0] != initialPlayer.at("position")[0]
            || player.at("position")[1] != initialPlayer.at("position")[1];
        turnObserved = turnObserved || player.at("rotation")[0] != initialPlayer.at("rotation")[0];
    }
    const Json hashesDocument = state.contains("hashes") && state["hashes"].is_object()
        ? state["hashes"] : Json::object();
    timelineStream << Json({
        {"record_type", "state"},
        {"automatia_network_state_version", 1},
        {"server_tick", canonicalTick},
        {"participant", participant()},
        {"root_hash", hashesDocument.value("root", "")},
        {"categories", hashesDocument.value("categories", Json::object())},
        {"diagnostic_root", hashesDocument.value("diagnostic_root", "")},
        {"state", state}
    }).dump() << '\n';
    timelineStream.flush();
    if (!config.server) return;
    const Json normalized = {{"root", hashesDocument.value("root", "")},
        {"categories", hashesDocument.value("categories", Json::object())}};
    hashes.push_back({{"server_tick", canonicalTick}, {"hashes", normalized}});
    if (config.replayPath.empty() || !playback.session.contains("server_hashes")) return;
    const auto& expected = playback.session["server_hashes"];
    const auto found = std::find_if(expected.begin(), expected.end(), [](const Json& sample)
        { return sample.value("server_tick", std::uint64_t{0}) == canonicalTick; });
    if (found == expected.end()) { fail("MISSING_AUTHORITATIVE_HASH_TICK"); return; }
    if (found->at("hashes") != normalized)
    {
        Json mismatches = Json::array();
        const auto& referenceCategories = found->at("hashes").at("categories");
        for (auto item = referenceCategories.begin(); item != referenceCategories.end(); ++item)
            if (!normalized["categories"].contains(item.key())
                || normalized["categories"][item.key()] != item.value()) mismatches.push_back(item.key());
        firstDivergence = {{"first_known_divergence_tick", canonicalTick}, {"participant", "SERVER"},
            {"last_network_event", lastEvent}, {"direction", lastEventDirection},
            {"last_event_participant", lastEventSender},
            {"subsystem_mismatches", mismatches}};
        fail("AUTHORITATIVE_STATE_DIVERGENCE");
    }
}
void finish()
{
    if (!config.active || resultWritten) return;
    resultWritten = true;
    if (!done) { done = true; successful = false; failure = "APPLICATION_EXIT_BEFORE_SESSION_COMPLETE"; }
    recording.failureTick = canonicalTick;
    std::stable_sort(recording.clientInputs.begin(), recording.clientInputs.end(),
        [](const AutomatiaNetworkReplay::ClientInput& a, const AutomatiaNetworkReplay::ClientInput& b)
        { return a.serverTick == b.serverTick ? a.participant < b.participant : a.serverTick < b.serverTick; });
    recording.session["server_hashes"] = hashes;
    recording.session["faults"] = faultMetadata();
    recording.session["unsupported_diagnostic_events"] = unsupportedEvents;
    logicalRecording.failureTick = canonicalTick;
    Json logicalDocument;
    std::string writeError;
    AutomatiaReplay::serialize(logicalRecording, logicalDocument, writeError);
    writeDocument("logical_replay.json", logicalDocument);
    if (!AutomatiaNetworkReplay::save((std::filesystem::path(config.output) / "network_replay.json").string(), recording, writeError))
        { successful = false; failure = "REPLAY_WRITE_FAILED: " + writeError; }
    bool capsuleWritten = false;
    if (config.server && !serverCheckpoint.empty())
    {
        AutomatiaReplay::Log clientTail;
        clientTail.failureTick = canonicalTick;
        for (const auto& input : recording.clientInputs)
            if (input.participant == "CLIENT_1") clientTail.frames.push_back(input.frame);
        AutomatiaBugCapsule::Manifest manifest;
        manifest.createdByBuild = VERSION;
        manifest.createdAt = "session-evidence";
        manifest.map = recording.map;
        manifest.mapInstance = recording.mapInstance;
        manifest.level = serverCheckpoint["timing"].value("current_level", 0);
        manifest.failureTick = canonicalTick;
        manifest.platform = "windows";
        manifest.featureFlags = {{"multiplayer", true}, {"playable_z", true}, {"raw_memory_snapshot", false}};
        manifest.automationConfig = recording.session;
        Json diagnostics = {{"authority", "SERVER"}, {"scope", "verified_initial_scene_reconstruction"},
            {"client_checkpoint", "reconstructed_by_real_server_synchronization"}, {"first_divergence", firstDivergence}};
        capsuleWritten = AutomatiaBugCapsule::save((std::filesystem::path(config.output) / "bug-capsule").string(),
            manifest, serverCheckpoint, clientTail, diagnostics, writeError, nullptr, &recording);
        if (!capsuleWritten) { successful = false; failure = "NETWORK_CAPSULE_WRITE_FAILED: " + writeError; }
    }
    const Json metadata = {{"automatia_network_session_version", 1}, {"participant", participant()},
        {"role", config.server ? "server" : "client"}, {"transport", config.transport},
        {"bind_address", config.bindAddress}, {"server_address", config.serverAddress}, {"port", config.port}, {"seed", config.seed},
        {"scenario", config.scenario}, {"clients", config.clients}, {"remote_clients", config.clients},
        {"total_active_player_characters", config.clients}, {"server_player_slot", nullptr},
        {"max_player_slots", MAXPLAYERS}, {"highest_valid_remote_slot", MAXPLAYERS - 1},
        {"requested_ticks", config.steps}, {"server_tick_origin", recording.serverTickOrigin},
        {"network_replay_version", AutomatiaNetworkReplay::CURRENT_VERSION}, {"hash_authority", config.server ? "SERVER" : "CLIENT_DIAGNOSTIC"},
        {"replay_scope", "typed_PMOV_authoritative_input"}, {"unsupported_diagnostic_events", unsupportedEvents},
        {"flame_visibility_culling", false}, {"item_uid_origin", 1000000}, {"faults", faultMetadata()}};
    writeDocument("metadata.json", metadata);
    writeDocument("result.json", {{"result_version", 1}, {"automatia_result_version", 1},
        {"status", successful ? "PASS" : "FAIL"},
        {"participant", participant()}, {"server_tick", canonicalTick},
        {"reason", failure}, {"phase", phase}, {"last_network_event", lastEvent},
        {"state", currentState}, {"first_divergence", firstDivergence},
        {"connection_verified", connectedReported}, {"join_verified", sentJoined},
        {"movement_verified", movementObserved}, {"turn_verified", turnObserved},
        {"late_join_verified", lateJoinCompleted}, {"network_capsule_written", capsuleWritten}, {"capsule_boundary_verified", capsuleBoundaryVerified},
        {"clean_disconnect", disconnectObserved}, {"shutdown_verified", config.server ? allPeers([](const PeerState& remote){ return remote.shutdownAck; }) : shutdownObserved},
        {"controlled_exit", failure == "CONTROLLED_TEST_EXIT"}, {"controlled_exit_tick", failure == "CONTROLLED_TEST_EXIT" ? canonicalTick : 0}});
    progressStream.flush(); timelineStream.flush(); networkStream.flush();
}
} // namespace AutomatiaNetworkSession
