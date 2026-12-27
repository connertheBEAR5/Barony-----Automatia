# Multiplayer | slots, authority and peers

`src/main.hpp#MAXPLAYERS` selects 15 with BARONY_SUPER_MULTIPLAYER, otherwise four. For Steamworks lobby setup see `src/steam.cpp#cpp_SteamMatchmaking_JoinLobby`, not test UDP. For roster and floor data see `src/net.cpp#clientAutomatiaPlayerSlotShouldHaveActor`. Distinguish an actor retained by map ownership from a connected participant. Validate identity, floor and revision across rejoin.

The local test server controls ticks and snapshots. Inspect `src/automatia_network_session.cpp#beforeSimulationTick` and `src/late_join_state.hpp` for progression and catch-up. `automatia-tests/definitions/multiplayer_14_clients.json` describes a test, not a result. [Local evidence](../../MULTIPLAYER.md) excludes a playing slot-zero host. No public lobbies or external runs. [Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) MP-01, MP-02. Reviewed: da21c6a57f49c425
