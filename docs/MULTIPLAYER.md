# Multiplayer, parties, and headless operation

Last verified against 7ee728300eb7451150fd12efc48e75b3342ddcc9 on 2026-10-09.

## Player capacity and transports

With BARONY_SUPER_MULTIPLAYER=ON, MAXPLAYERS is 15 and persistent party
membership is also capped at 15. Without that option the legacy four-player
configuration remains available. The expanded configuration must be selected
consistently by participating builds.

The ordinary network layer is in src/net.cpp and uses existing Barony UDP and
direct-connect paths. Optional Steamworks, EOS, and PlayFab integrations are
compile-time service/transport paths. The current audit verified the Steamworks
Windows compile and deterministic tests, not a Steam lobby or authenticated
online session.

## Server authority and persistence

The server owns world state, party membership, quest ownership, map-instance
occupancy, late-join snapshots, and durable identity bindings. A session slot
is not a durable identity. Depending on the character-save mode, dedicated
operation can use:

- none (default): legacy session-slot behavior;
- local: normalized character name as durable identity;
- steam: Steam ID as durable identity.

The world companion save uses the barony-automatia-world JSON envelope,
currently schema 4, with atomic temporary-file write, validation, and replace.
Unknown JSON fields and unresolved custom-item records are retained for forward
compatibility. Character and world saves are separate ownership boundaries.

## Parties and chat

PartyManager is a server/world-authoritative persistent backend. It supports
create, invite, accept, decline, leave, kick, promote, disband, invitation
expiry, online identity-to-slot binding, and persistent JSON serialization.
The wire protocol is version 2 and sends recipient-specific party and
invitation snapshots with sequence numbers. The client commits a matching pair
so out-of-order delivery cannot expose a half-updated party UI. Party chat
follows the server-authoritative recipient path.

Party and quest ownership are separate concepts: quests can be Personal, Party,
or World scoped, while rewards still target the actor where the quest defines
an actor reward. Legacy schema-1 dialogue remains Personal until an author
upgrades it to schema 2.

## Headless and LAN modes

The relevant command-line options are:

~~~text
--headless                 dedicated startup; plain mode opens no socket
--LAN / --lan              direct-LAN UDP listener on 0.0.0.0 by default
--port=<1..65535>          listener port (default 57165)
--bind=<address>           bind address
--server-name=<name>       advertised name
--late-join                experimental bounded late-join snapshots
--autostart[=<seconds>]    start after optional delay
--autosave=<seconds>       autosave interval, 0 through 604800
--save=<0..99>             save slot
--character-save=none|local|steam
--password=<value>         parsed, but safe password hosting is not enabled
--private / --public       parsed, but rejected by current safe startup logic
~~~

Plain headless mode remains idle and opens no socket. The current path still
initializes a hidden OpenGL context for engine compatibility and disables sound.
Direct LAN hosting is implemented. Password challenge-response and public
listing are rejected until their authentication paths are safe.

## Late join and reconnect

The late-join protocol is versioned and bounded. It transfers an instance
snapshot in chunks, checks CRCs and exact lengths, binds the transfer to an
instance revision/session key, authorizes spawn only after assembly, and rejects
stale, conflicting, oversized, or incomplete records. The current limits are
20,000 chunks, 900 payload bytes per chunk, and 16 MiB per snapshot. Map
packets are deferred until snapshot and authorization state is ready.

Reconnect restoration uses durable identity, map instance, playable floor,
authored layer, local position, and transformation state. Packet scope filters
updates by instance occupancy rather than assuming one active map for everyone.

## Testing and limitations

Deterministic tests cover party operations, protocol snapshots, chat models,
quest ownership, save validation, player movement, and Playable-Z state. The
repository also contains Unix-only live probes for late join and cross-map
party behavior plus a two-client manual quest procedure in
docs/custom_dialogue_shared_quest_two_client_test.md.

The current audit did not run a live server, two-client session, Steam lobby,
15-player session, reconnect, headless LAN process, or public/private hosting
acceptance. These are implemented paths requiring manual/host-environment
validation, not stable claims from CTest alone.
