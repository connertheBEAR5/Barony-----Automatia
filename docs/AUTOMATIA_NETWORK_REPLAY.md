# Automatia multiplayer replay

Last verified against `HEAD` `17d226ce` on 2026-10-13.

Network replay is an application-level deterministic record of server ticks,
typed network events, logical client inputs, participants, and session
metadata. It is not a packet capture and does not claim control over external
network timing.

## Current behavior

- The authoritative server drives the recorded tick timeline.
- Typed JOIN/HELO/roster/snapshot/catch-up/movement/disconnect and related
  messages are validated against their wire layouts.
- Playback injects validated recorded events at the application boundary while
  preserving the server-authoritative path. Live inbound movement is suppressed
  where the replay contract requires it.
- Late join records admission, snapshot/catch-up, live roster state, and
  participant persistence.
- Fault simulation supports deterministic latency, jitter, loss, and a named
  fault seed.
- Server/client manifests, timelines, evidence, and shutdown events are
  required before a run can pass.

## Scale evidence

The accepted local deterministic scale coverage is 2, 4, 8, and 14 remote
clients, including slot 14, with record/repeat/playback at 14. The 14-remote
dedicated topology is not a 15-active-player listen-server test. A later
interrupted scale attempt is retained as partial evidence and is not counted as
a complete suite result.

## Format boundary

Network replay version is 1. It accepts at most 1,000,000 events and inputs,
256 participants, a 128 MiB file, and 64 MiB of metadata. Map and map-instance
names are bounded by the parser. Unknown/future versions, malformed fields,
invalid wire lengths, oversized documents, and inconsistent participants are
rejected.

## What this does not prove

Local replay does not prove Steam P2P behavior, a second-machine LAN session,
WAN/NAT/IPv6 behavior, discovery, or real wall-clock packet scheduling. Those
are separate acceptance tracks described in
[AUTOMATIA_NETWORK_EXTERNAL.md](AUTOMATIA_NETWORK_EXTERNAL.md) and
[AUTOMATIA_STEAM.md](AUTOMATIA_STEAM.md).

