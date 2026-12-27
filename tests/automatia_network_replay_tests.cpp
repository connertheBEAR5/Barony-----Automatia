#include "automatia_network_replay.hpp"
#include "automatia_network_fault.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <string>
#include <vector>

using namespace AutomatiaNetworkReplay;
#define REQUIRE(condition) do { if (!(condition)) { std::cerr << "line " << __LINE__ << ": " << #condition << " failed: " << error << '\n'; return 1; } } while (false)

static void wire(std::vector<std::uint8_t>& bytes, std::size_t offset, int width, std::uint64_t value)
{
    for (int index = width - 1; index >= 0; --index) { bytes[offset + index] = static_cast<std::uint8_t>(value); value >>= 8U; }
}
static void text(std::vector<std::uint8_t>& bytes, std::size_t offset, const std::string& value)
{ std::copy(value.begin(), value.end(), bytes.begin() + offset); }
static Log recording()
{
    Log log;
    log.checkpointTick = 100; log.failureTick = 103; log.serverTickOrigin = 900;
    log.map = "Start Map"; log.mapInstance = "Start Map#world";
    log.session = {{"server_hashes",Json::array({{{"server_tick",100}, {"SERVER_PLAYERS","0123456789abcdef"}}})}};
    log.participants = {{"SERVER",Role::SERVER_ROLE,0},{"CLIENT_1",Role::CLIENT_ROLE,1}};
    Event first;
    first.serverTick = 100; first.order = 7; first.sender = "CLIENT_1"; first.recipient = "SERVER";
    first.messageType = "KPAL"; first.reliability = Reliability::RELIABLE;
    first.hasProtocolSequence = true; first.protocolSequence = 4294967295U;
    first.payload = {{"player_slot",1}};
    log.events.push_back(first);
    Event second = first; second.order = 8; second.sender = "SERVER"; second.recipient = "CLIENT_1";
    second.direction = Direction::SERVER_TO_CLIENT; second.payload["player_slot"] = 0;
    log.events.push_back(second);
    first.serverTick = 103; first.order = 9; first.messageType = "DISC"; log.events.push_back(first);
    log.clientInputs = {{"CLIENT_1",100,{500,{{"MoveForward",1.0f,true}}}},
        {"CLIENT_1",103,{503,{{"MoveForward",0.0f,false},{"TurnRight",0.5f,true}}}}};
    return log;
}

int main()
{
    std::string error, messageType; Json payload; std::vector<std::uint8_t> encoded;
    // Physical arrival and startup sequences cannot affect the seeded tick schedule.
    AutomatiaNetworkFault::Settings faults;
    faults.latencyMs = 50;
    for (std::uint64_t tick = 0; tick < 100; ++tick)
        REQUIRE(AutomatiaNetworkFault::schedule(faults, tick, 0).deliveryTick == tick + 3);
    faults.jitterMs = 20;
    faults.lossPartsPerMillion = 10000;
    int lossCount = 0, changedSeed = 0;
    std::set<std::uint64_t> delays;
    for (std::uint64_t tick = 0; tick < 10000; ++tick)
    {
        const auto first = AutomatiaNetworkFault::schedule(faults, tick, 0);
        const auto repeated = AutomatiaNetworkFault::schedule(faults, tick, 0);
        REQUIRE(first.deliveryTick == repeated.deliveryTick && first.dropped == repeated.dropped);
        REQUIRE(first.deliveryTick >= tick + 2 && first.deliveryTick <= tick + 4);
        delays.insert(first.deliveryTick - tick);
        lossCount += first.dropped;
        auto other = faults; ++other.seed;
        const auto changed = AutomatiaNetworkFault::schedule(other, tick, 0);
        changedSeed += changed.deliveryTick != first.deliveryTick || changed.dropped != first.dropped;
    }
    REQUIRE(delays.size() == 3 && lossCount > 0 && lossCount < 300 && changedSeed > 100);
    REQUIRE(CURRENT_VERSION == 1);
    REQUIRE(participantId(0) == "SERVER" && participantId(1) == "CLIENT_1" && participantId(15) == "CLIENT_15");
    REQUIRE(participantId(-1).empty() && participantId(256).empty());

    // Independent byte fixtures prove the normalized codecs preserve existing protocol quantization.
    std::vector<std::uint8_t> move(19,0); text(move,0,"PMOV"); move[4]=1; move[5]=2;
    wire(move,6,2,static_cast<std::uint16_t>(-123)); wire(move,8,2,456);
    wire(move,10,2,static_cast<std::uint16_t>(-32768)); wire(move,12,2,32767);
    wire(move,14,2,1234); wire(move,16,2,static_cast<std::uint16_t>(-2345)); move[18]=1;
    REQUIRE(decodeMessage(move.data(),move.size(),Direction::CLIENT_TO_SERVER,messageType,payload,error));
    REQUIRE(messageType == "PMOV" && payload["x_q32"] == -123 && payload["pitch_q128"] == -2345);
    REQUIRE(encodeMessage(messageType,payload,Direction::CLIENT_TO_SERVER,encoded,error) && encoded == move);
    Json invalidPayload = payload; invalidPayload["yaw_q128"] = 32768;
    REQUIRE(!encodeMessage("PMOV",invalidPayload,Direction::CLIENT_TO_SERVER,encoded,error));
    invalidPayload = payload; invalidPayload["x_q32"] = 1.25;
    REQUIRE(!encodeMessage("PMOV",invalidPayload,Direction::CLIENT_TO_SERVER,encoded,error));
    invalidPayload = payload; invalidPayload["raw_bytes"] = "abcdef";
    REQUIRE(!encodeMessage("PMOV",invalidPayload,Direction::CLIENT_TO_SERVER,encoded,error));
    REQUIRE(!decodeMessage(move.data(),18,Direction::CLIENT_TO_SERVER,messageType,payload,error));
    REQUIRE(!decodeMessage(move.data(),19,Direction::SERVER_TO_CLIENT,messageType,payload,error));
    std::vector<std::uint8_t> correction(8,0); text(correction,0,"PMOV"); wire(correction,4,2,123); wire(correction,6,2,65535);
    REQUIRE(decodeMessage(correction.data(),8,Direction::SERVER_TO_CLIENT,messageType,payload,error));
    REQUIRE(payload["y_q32"] == -1);
    REQUIRE(encodeMessage(messageType,payload,Direction::SERVER_TO_CLIENT,encoded,error) && encoded == correction);

    std::vector<std::uint8_t> entity(58,0); text(entity,0,"ENTU");
    for (std::size_t index=4;index<entity.size();++index) entity[index] = static_cast<std::uint8_t>(index*37);
    REQUIRE(decodeMessage(entity.data(),entity.size(),Direction::SERVER_TO_CLIENT,messageType,payload,error));
    REQUIRE(payload.contains("playable_floor") && payload.contains("spatial_revision") && payload.contains("simulation_tick"));
    REQUIRE(encodeMessage(messageType,payload,Direction::SERVER_TO_CLIENT,encoded,error) && encoded == entity);
    REQUIRE(!decodeMessage(entity.data(),57,Direction::SERVER_TO_CLIENT,messageType,payload,error));
    REQUIRE(!decodeMessage(entity.data(),58,Direction::CLIENT_TO_SERVER,messageType,payload,error));

    std::vector<std::uint8_t> join(102,0); text(join,0,"JOIN"); text(join,4,"Test Client"); text(join,48,"test-v1");
    wire(join,36,4,3); wire(join,40,4,1); wire(join,44,4,257); join[69]=7;
    REQUIRE(decodeMessage(join.data(),join.size(),Direction::CLIENT_TO_SERVER,messageType,payload,error));
    REQUIRE(!payload.contains("reconnect_token"));
    REQUIRE(encodeMessage(messageType,payload,Direction::CLIENT_TO_SERVER,encoded,error) && encoded == join);
    join[70]='a'; REQUIRE(!decodeMessage(join.data(),join.size(),Direction::CLIENT_TO_SERVER,messageType,payload,error));
    REQUIRE(error.find("credentials") != std::string::npos); join[70]=0;
    invalidPayload = payload; invalidPayload["reconnect_token"]="private";
    REQUIRE(!encodeMessage("JOIN",invalidPayload,Direction::CLIENT_TO_SERVER,encoded,error));

    // Roster dimension comes from the application payload, preserving fifteen-player support.
    std::vector<std::uint8_t> hello(8+15*38+2,0); text(hello,0,"HELO"); wire(hello,4,4,1);
    for (std::size_t slot=0;slot<15;++slot) { hello[8+slot*38]=slot>1?1:0; text(hello,8+slot*38+6,"Player "+std::to_string(slot)); }
    hello[hello.size()-2]=0; hello.back()=1;
    REQUIRE(decodeMessage(hello.data(),hello.size(),Direction::SERVER_TO_CLIENT,messageType,payload,error));
    REQUIRE(payload["roster"].size() == 15 && payload["roster"][14]["player_slot"] == 14);
    REQUIRE(encodeMessage(messageType,payload,Direction::SERVER_TO_CLIENT,encoded,error) && encoded == hello);
    invalidPayload = payload; invalidPayload["roster"][1]["player_slot"]=0;
    REQUIRE(!encodeMessage("HELO",invalidPayload,Direction::SERVER_TO_CLIENT,encoded,error));
    std::vector<std::uint8_t> start(17,0); text(start,0,"STRT"); wire(start,4,4,123); wire(start,8,4,456); wire(start,13,4,789);
    REQUIRE(decodeMessage(start.data(),start.size(),Direction::SERVER_TO_CLIENT,messageType,payload,error));
    REQUIRE(encodeMessage(messageType,payload,Direction::SERVER_TO_CLIENT,encoded,error) && encoded == start);
    const std::uint8_t unsupported[]={'F','U','T','R',0};
    REQUIRE(!decodeMessage(unsupported,5,Direction::SERVER_TO_CLIENT,messageType,payload,error));
    REQUIRE(!decodeMessage(nullptr,0,Direction::CLIENT_TO_SERVER,messageType,payload,error));

    Log original = recording(); Json document;
    REQUIRE(serialize(original,document,error));
    REQUIRE(document["automatia_network_replay_version"] == 1);
    REQUIRE(document["client_inputs"][0]["frame"]["actions"][0]["name"] == "MoveForward");
    Log restored; REQUIRE(deserialize(document,restored,error));
    REQUIRE(restored.clientInputs[0].frame.tick == 500 && restored.clientInputs[0].serverTick == 100);
    REQUIRE(restored.session == original.session && restored.events[0].hasProtocolSequence);
    REQUIRE(restored.events[0].protocolSequence == 4294967295U && restored.events[1].order == 8);
    Json same; REQUIRE(serialize(restored,same,error) && same == document);

    auto reject = [&](Json broken) { Log unchanged=original; std::string failure; const bool accepted=deserialize(broken,unchanged,failure); return !accepted && !failure.empty() && unchanged.events.size()==original.events.size() && unchanged.events[0].order==7; };
    Json broken=document; broken["automatia_network_replay_version"]=std::uint64_t{4294967297ULL};
    REQUIRE(reject(broken)); REQUIRE(!deserialize(broken,restored,error) && error.find("newer") != std::string::npos);
    broken=document; broken["automatia_network_replay_version"]=0; REQUIRE(reject(broken));
    broken=document; broken.erase("events"); REQUIRE(reject(broken));
    broken=document; broken["events"][1]["order"]=7; REQUIRE(reject(broken));
    broken=document; broken["events"][2]["server_tick"]=99; REQUIRE(reject(broken));
    broken=document; broken["events"][0]["direction"]="SOCKET"; REQUIRE(reject(broken));
    broken=document; broken["events"][0]["reliability"]="MAYBE"; REQUIRE(reject(broken));
    broken=document; broken["events"][0]["sender"]="CLIENT_2"; REQUIRE(reject(broken));
    broken=document; broken["events"][0]["payload"]["player_slot"]=2; REQUIRE(reject(broken));
    broken=document; broken["events"][0]["message_type"]="FUTR"; REQUIRE(reject(broken));
    broken=document; broken["events"][0]["protocol_sequence"]=std::uint64_t{4294967296ULL}; REQUIRE(reject(broken));
    broken=document; broken["participants"][1]["id"]="socket-123"; REQUIRE(reject(broken));
    broken=document; broken["participants"].push_back(broken["participants"][1]); REQUIRE(reject(broken));
    broken=document; broken["participants"][1]["player_slot"]=-1; REQUIRE(reject(broken));
    broken=document; broken["client_inputs"][1]["frame"]["tick"]=500; REQUIRE(reject(broken));
    broken=document; broken["client_inputs"][0]["frame"]["actions"][0]["analog"]=2.0; REQUIRE(reject(broken));
    broken=document; broken["session"]["tick_rate"]=0; REQUIRE(reject(broken));
    broken=document; broken["session"]["metadata"]=Json::array(); REQUIRE(reject(broken));

    RecordedSource source; std::vector<Event> delivered;
    REQUIRE(source.begin(original,error));
    REQUIRE(source.takeTick(100,delivered,error) && delivered.size()==2 && delivered[0].order==7 && delivered[1].order==8);
    REQUIRE(!source.finished()); REQUIRE(source.takeTick(101,delivered,error) && delivered.empty());
    REQUIRE(source.takeTick(102,delivered,error)); REQUIRE(source.takeTick(103,delivered,error) && delivered.size()==1 && source.finished());
    REQUIRE(!source.takeTick(103,delivered,error));
    REQUIRE(source.begin(original,error)); REQUIRE(!source.takeTick(101,delivered,error));

    const auto directory=std::filesystem::temp_directory_path()/"barony_automatia_network_replay_tests";
    std::filesystem::create_directories(directory); const auto filename=directory/"network_replay.json";
    REQUIRE(save(filename.string(),original,error)); REQUIRE(load(filename.string(),restored,error));
    { std::ofstream bad(filename,std::ios::trunc); bad << "{ invalid replay"; }
    REQUIRE(!load(filename.string(),restored,error));
    std::filesystem::remove(filename); REQUIRE(!load(filename.string(),restored,error));
    std::filesystem::remove(directory);
    std::cout << "Network replay v1 semantic codecs, strict validation, participant/input mapping and ordered provider PASS\n";
    return 0;
}
