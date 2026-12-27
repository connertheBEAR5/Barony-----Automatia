# VR

Last verified against `HEAD` `17d226ce` on 2026-10-13.

## Runtime architecture

The optional Windows VR path uses the official OpenXR loader. SteamVR can be
the OpenXR runtime/provider; it is not a separate Automatia pose format.

The runtime path includes:

- HMD pose flow into eye transforms and stereo projection;
- configurable IPD and world-scale handling;
- left/right grip and aim controller actions;
- hand, weapon, held-item, projectile, and particle transforms;
- wrist hotbar, hot wheel, tablet/HUD surfaces, and status presentation;
- audio-listener alignment and tracking/out-of-bounds recovery;
- JSON item/model profiles and per-item/controller tuning hooks.

The exact behavior still depends on the OpenXR runtime, device, display,
tracking state, assets, and live input. OpenXR compilation is not headset
acceptance.

## Automation

The pose replay format is version 1 and supports HMD, left/right grip, and
left/right aim samples. Providers are `LIVE`, `RECORDED`, and `SYNTHETIC`.
Application-level pose-boundary injection feeds the same consumer boundary
used by runtime code; Bug Capsules and evidence can include pose replay data.
Synthetic record/replay and VR unit tests pass in the current Release gate.

## Historical issue status

| Area | Current status | Evidence |
| --- | --- | --- |
| HMD/eye projection and IPD plumbing | STRUCTURALLY VERIFIED | OpenXR source and VR math tests |
| Controller grip/aim and item tuning | STRUCTURALLY VERIFIED | VR controls, gestures, item-pose, and model-profile tests |
| HUD/hotbar/tablet integration | STRUCTURALLY VERIFIED | Source contracts and UI math tests |
| Projectile/held-particle transforms | STRUCTURALLY VERIFIED | Source path and pose tests |
| Tracking boundary/recovery/audio listener | STRUCTURALLY IMPLEMENTED — LIVE ACCEPTANCE PENDING | Runtime source; no physical headset run |
| World stretching/distortion reports | UNKNOWN for all device/runtime combinations | Requires live target runtime |
| Hotbar distance and recovery | UNKNOWN in live hardware | Synthetic replay does not prove device behavior |
| Physical headset replay | BLOCKED | No headset acceptance was performed |

Historical reports about world stretching, invisible projectile walls, audio
after out-of-bounds, HUD sizing, and hotbar recovery are not copied into the
current issue list as unconditional defects. Their live status requires the
actual headset/runtime sequence.

See [AUTOMATIA_VR_REPLAY.md](AUTOMATIA_VR_REPLAY.md) for the file format and
record/replay workflow.
