# Automatia VR pose replay

Last verified against `HEAD` `17d226ce` on 2026-10-13.

## Runtime boundary

Pose replay injects at the application pose-provider boundary after a live
OpenXR pose has been converted to the runtime’s pose representation and before
consumers use it. It can feed HMD, left/right grip, and left/right aim poses.
It does not serialize GPU handles, final rendered transforms, or process memory.

Providers are `LIVE`, `RECORDED`, and `SYNTHETIC`. Playback uses the recorded
sample and does not silently fall back to a live controller pose.

## Version 1 format

The JSON document has version 1, a bounded sample array, timestamps/ticks, and
pose arrays with finite-value and shape validation. The parser accepts at most
1,000,000 samples and 128 MiB on disk. Missing/malformed fields, invalid
vectors/quaternions, oversized files, and future versions reject.

## Capture and replay

Use the native VR record/replay options only in an explicit VR run. A capsule
may carry the pose replay manifest/data; evidence can include pose-related
timeline and assertion information. `vr_pose_replay` and `vr-synthetic` pass in
the current automated gate.

## Acceptance boundary

Synthetic replay is not physical-headset acceptance. A live test still needs a
Windows OpenXR runtime, headset, tracked controllers, the target SteamVR/OpenXR
configuration where applicable, and a controlled session. The current cycle
did not perform that run.

