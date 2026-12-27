# Multiplayer

Last verified against `HEAD` `17d226ce` on 2026-10-13.

## Slots and topology

With `BARONY_SUPER_MULTIPLAYER=ON`, `MAXPLAYERS` is 15 and valid slots are
`0..14`. The legacy configuration remains four slots.

The accepted automation topology is a dedicated authoritative server with no
local player character and remote clients in slots 1..14. That topology has
passed local deterministic connection, movement, record/repeat/playback,
late-join, fault, soak, capsule, and scale checks through 14 remote clients,
including slot 14.

This is distinct from a listen server with a slot-0 host player plus fourteen
remote active players. A genuine 15-active-player listen-server run remains
pending and must not be inferred from the 14-remote-client result.

## Transport and state

- The server is authoritative for tick progression, session state, roster,
  snapshots, and catch-up.
- Local test transport is deterministic application-level UDP orchestration.
  It supports typed replay events, logical client input, late join, snapshots,
  deterministic latency/jitter/loss, and network Bug Capsules.
- Party state, character/world persistence, map-instance metadata, and player
  identity are represented in application state and tested by focused suites.
- Steam transport is compiled and capability-gated when the SDK is present;
  live two-party gameplay is a separate blocked acceptance.
- External LAN/WAN roles use explicit host/client descriptors and an opt-in
  IPv4 UDP path. They do not expose a remote test-control service.

## Local automation evidence

The current cycle has accepted:

| Area | Result |
| --- | --- |
| Connection and smoke | PASS |
| 2/4/8/14 remote-client scale | PASS in the accepted complete local scale artifact |
| Slot 14 | Exercised and PASS |
| Movement record/repeat/playback | PASS at scale |
| Late join and catch-up | PASS |
| Latency, jitter, loss | PASS independently |
| 1000-tick soak and fault soak | PASS |
| Controlled server/client crash fixtures | Expected classifications observed |
| Multiplayer capsules | PASS |

The runner’s expected-negative crash suite is not a claim of an ordinary game
crash. A later interrupted scale attempt is intentionally not counted as a
complete suite result.

## External and Steam limits

The exact live statuses are:

```text
BLOCKED — LIVE SECOND STEAM PARTICIPANT REQUIRED
BLOCKED — SECOND NETWORK MACHINE REQUIRED
```

No Steam login, account switching, credential capture, Steam Guard automation,
firewall change, router change, UPnP, VPN, or public exposure is part of the
runner. See [AUTOMATIA_STEAM.md](AUTOMATIA_STEAM.md) and
[AUTOMATIA_NETWORK_EXTERNAL.md](AUTOMATIA_NETWORK_EXTERNAL.md).
