# External network acceptance

Last verified against `HEAD` `17d226ce` on 2026-10-13.

The external transport path is an explicit IPv4 UDP host/client mode. The
runner constructs a session descriptor with role, bind address, server address,
port, transport, scenario, and artifact directory. LAN/WAN transport is
rejected unless `--automatia-network-allow-external` is present.

## Relevant options

The native path accepts `--automatia-network-role=server|client`, port,
client count/index, scenario, transport, bind address, server address, output,
seed, tick/timeout limits, fault parameters, replay/capsule paths, and explicit
test-exit ticks. The normal headless launch does not open a listener.

## Current status

```text
BLOCKED — SECOND NETWORK MACHINE REQUIRED
```

The no-opt-in preflight confirmed `REQUIREMENT_NOT_AVAILABLE`, did not start a
process, and did not find a listener. No firewall, router, UPnP, VPN, or public
exposure change was made. A real two-machine run has not occurred.

## Not yet accepted

- Same-LAN host/client gameplay on two machines.
- Routed WAN gameplay and NAT behavior.
- IPv6 transport.
- LAN discovery.
- Firewall policy and port-forwarding behavior.
- Long-lived external fault/soak behavior.

The local deterministic multiplayer results are useful for application
semantics but are not substitutes for these checks.

