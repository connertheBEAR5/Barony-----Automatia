# Steam acceptance boundary

Last verified against `HEAD` `17d226ce` on 2026-10-13.

## Implemented boundary

The Steamworks build path supports SDK linkage, runtime DLL staging,
capability detection, private/invisible lobby lifecycle, a 15-member capacity,
and Steam-specific runner descriptors/results. The session path is intended for
an explicit private test and does not implement account login, password entry,
Steam Guard, account switching, auth-ticket persistence, or identity spoofing.

## Current live status

```text
BLOCKED — LIVE SECOND STEAM PARTICIPANT REQUIRED
```

The available environment’s capability probe reported `STEAM_USER_NOT_LOGGED_IN`.
The Steam smoke evidence therefore covers capability/lifecycle classification,
not two-party gameplay. A private lobby lifecycle is not proof of P2P gameplay,
roster synchronization, or live fault recovery.

## Running the gate

Use a separate `STEAMWORKS=ON` build and the Steam-specific runner suite only
when Steam is already available in the intended environment. Do not provide
credentials to the runner. Stop at login, 2FA, account, invite, or identity
boundaries and record the requirement-unavailable result.

## Required acceptance

A genuine acceptance requires two authorized Steam participants on the intended
build, a private/invisible session, join/roster/gameplay evidence, clean
shutdown, and no account or credential artifacts. That test was not performed
in this cycle because the user’s Steam account is in use on another device.

