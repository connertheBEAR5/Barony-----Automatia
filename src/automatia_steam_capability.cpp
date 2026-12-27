#include "automatia_steam_capability.hpp"

#include "main.hpp"

#include <chrono>
#include <iostream>
#include <thread>

#ifdef STEAMWORKS
#include <steam/steam_api.h>
#endif

namespace AutomatiaSteamCapability
{
namespace
{
struct RuntimeState
{
    bool runtimeAvailable = false;
    bool initialized = false;
    bool loggedIn = false;
    bool networkingAvailable = false;
    bool matchmakingAvailable = false;
};

void emitRuntimeState(const RuntimeState& state)
{
    std::cout << "STEAMWORKS_COMPILED=1\n";
    std::cout << "STEAM_RUNTIME_AVAILABLE=" << (state.runtimeAvailable ? 1 : 0) << "\n";
    std::cout << "STEAM_INITIALIZED=" << (state.initialized ? 1 : 0) << "\n";
    std::cout << "STEAM_LOGGED_IN=" << (state.loggedIn ? 1 : 0) << "\n";
    std::cout << "STEAM_NETWORKING_AVAILABLE=" << (state.networkingAvailable ? 1 : 0) << "\n";
    std::cout << "STEAM_MATCHMAKING_AVAILABLE=" << (state.matchmakingAvailable ? 1 : 0) << "\n";
    std::cout << "STEAM_LOBBY_MAX_MEMBERS=" << MAXPLAYERS << "\n";
    std::cout << "STEAM_TRANSPORT=ISteamNetworking_P2P\n";
    std::cout << "STEAM_PLAYER_SLOT_MAPPING=application_lobby_member_order_to_logical_slot\n";
    std::cout << "STEAM_INIT_READY=" << (state.initialized ? 1 : 0) << "\n";
    std::cout << "STEAM_SESSION_READY="
              << (state.initialized && state.loggedIn && state.networkingAvailable
                      && state.matchmakingAvailable ? 1 : 0)
              << "\n";
}

const char* unavailableReason(const RuntimeState& state)
{
    if (!state.runtimeAvailable)
    {
        return "STEAM_CLIENT_NOT_RUNNING";
    }
    if (!state.initialized)
    {
        return "STEAM_API_INIT_FAILED";
    }
    if (!state.loggedIn)
    {
        return "STEAM_USER_NOT_LOGGED_IN";
    }
    if (!state.networkingAvailable)
    {
        return "STEAM_NETWORKING_UNAVAILABLE";
    }
    if (!state.matchmakingAvailable)
    {
        return "STEAM_MATCHMAKING_UNAVAILABLE";
    }
    return "READY";
}

#ifdef STEAMWORKS
RuntimeState initializeRuntime()
{
    RuntimeState state;
    state.runtimeAvailable = SteamAPI_IsSteamRunning();
    state.initialized = SteamAPI_Init();
    if (!state.initialized)
    {
        return state;
    }

    SteamAPI_RunCallbacks();
    state.loggedIn = SteamUser() && SteamUser()->BLoggedOn();
    state.networkingAvailable = SteamNetworking() != nullptr;
    state.matchmakingAvailable = SteamMatchmaking() != nullptr;
    return state;
}

void emitRuntimeFailure(const RuntimeState& state)
{
    emitRuntimeState(state);
    std::cout << "STEAM_UNAVAILABLE_REASON=" << unavailableReason(state) << "\n";
}

struct LobbyCreateProbe
{
    CCallResult<LobbyCreateProbe, LobbyCreated_t> callResult;
    bool completed = false;
    bool ioFailure = false;
    bool succeeded = false;
    CSteamID lobby;

    void set(SteamAPICall_t call)
    {
        callResult.Set(call, this, &LobbyCreateProbe::onCreated);
    }

    void onCreated(LobbyCreated_t* callback, bool callbackIoFailure)
    {
        completed = true;
        ioFailure = callbackIoFailure;
        if (!callback || callbackIoFailure)
        {
            return;
        }
        succeeded = static_cast<EResult>(callback->m_eResult) == k_EResultOK;
        lobby = callback->m_ulSteamIDLobby;
    }
};

template <typename Predicate>
bool pumpUntil(Predicate predicate, int milliseconds)
{
    const auto deadline = std::chrono::steady_clock::now()
        + std::chrono::milliseconds(milliseconds);
    while (std::chrono::steady_clock::now() < deadline)
    {
        SteamAPI_RunCallbacks();
        if (predicate())
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    SteamAPI_RunCallbacks();
    return predicate();
}
#endif
}

int runCapabilityProbe()
{
#ifndef STEAMWORKS
    std::cout << "STEAMWORKS_COMPILED=0\n";
    std::cout << "STEAM_RUNTIME_AVAILABLE=0\n";
    std::cout << "STEAM_INITIALIZED=0\n";
    std::cout << "STEAM_LOGGED_IN=0\n";
    std::cout << "STEAM_NETWORKING_AVAILABLE=0\n";
    std::cout << "STEAM_MATCHMAKING_AVAILABLE=0\n";
    std::cout << "STEAM_LOBBY_MAX_MEMBERS=" << MAXPLAYERS << "\n";
    std::cout << "STEAM_TRANSPORT=ISteamNetworking_P2P\n";
    std::cout << "STEAM_PLAYER_SLOT_MAPPING=application_lobby_member_order_to_logical_slot\n";
    std::cout << "STEAM_INIT_READY=0\n";
    std::cout << "STEAM_SESSION_READY=0\n";
    std::cout << "STEAM_UNAVAILABLE_REASON=STEAMWORKS_NOT_COMPILED\n";
    return 0;
#else
    const RuntimeState state = initializeRuntime();
    emitRuntimeFailure(state);
    if (state.initialized)
    {
        SteamAPI_Shutdown();
    }
    return 0;
#endif
}

int runSessionLifecycleProbe()
{
#ifndef STEAMWORKS
    std::cout << "STEAMWORKS_COMPILED=0\n";
    std::cout << "STEAM_SESSION_CREATED=0\n";
    std::cout << "STEAM_SESSION_DESTROYED=0\n";
    std::cout << "STEAM_SESSION_VISIBILITY=INVISIBLE\n";
    std::cout << "STEAM_UNAVAILABLE_REASON=STEAMWORKS_NOT_COMPILED\n";
    return 0;
#else
    const RuntimeState state = initializeRuntime();
    emitRuntimeState(state);
    if (!state.initialized || !state.loggedIn || !state.networkingAvailable
        || !state.matchmakingAvailable)
    {
        std::cout << "STEAM_SESSION_CREATED=0\n";
        std::cout << "STEAM_SESSION_DESTROYED=0\n";
        std::cout << "STEAM_SESSION_VISIBILITY=INVISIBLE\n";
        std::cout << "STEAM_UNAVAILABLE_REASON=" << unavailableReason(state) << "\n";
        if (state.initialized)
        {
            SteamAPI_Shutdown();
        }
        return 0;
    }

    LobbyCreateProbe probe;
    const SteamAPICall_t call = SteamMatchmaking()->CreateLobby(
        k_ELobbyTypeInvisible, MAXPLAYERS);
    if (call != k_uAPICallInvalid)
    {
        probe.set(call);
    }
    const bool callbackReceived = call != k_uAPICallInvalid
        && pumpUntil([&probe]() { return probe.completed; }, 15000);
    if (!callbackReceived || !probe.succeeded)
    {
        std::cout << "STEAM_SESSION_CREATED=0\n";
        std::cout << "STEAM_SESSION_DESTROYED=0\n";
        std::cout << "STEAM_SESSION_VISIBILITY=INVISIBLE\n";
        std::cout << "STEAM_SESSION_ERROR=STEAM_SESSION_CREATE_ERROR\n";
        std::cout << "STEAM_UNAVAILABLE_REASON=STEAM_SESSION_CREATE_ERROR\n";
        SteamAPI_Shutdown();
        return 0;
    }

    const bool memberLimitSet = SteamMatchmaking()->SetLobbyMemberLimit(
        probe.lobby, MAXPLAYERS);
    const int memberLimit = SteamMatchmaking()->GetLobbyMemberLimit(probe.lobby);
    const int memberCount = SteamMatchmaking()->GetNumLobbyMembers(probe.lobby);
    std::cout << "STEAM_SESSION_CREATED=1\n";
    std::cout << "STEAM_SESSION_VISIBILITY=INVISIBLE\n";
    std::cout << "STEAM_LOBBY_MEMBER_COUNT=" << memberCount << "\n";
    std::cout << "STEAM_LOBBY_MEMBER_LIMIT=" << memberLimit << "\n";
    std::cout << "STEAM_MEMBER_LIMIT_SET=" << (memberLimitSet ? 1 : 0) << "\n";

    SteamMatchmaking()->LeaveLobby(probe.lobby);
    pumpUntil([]() { return false; }, 250);
    std::cout << "STEAM_SESSION_DESTROYED=1\n";
    std::cout << "STEAM_UNAVAILABLE_REASON=READY\n";
    SteamAPI_Shutdown();
    return 0;
#endif
}
}
