# Automatia GUI-assisted testing

Last verified against `HEAD` `17d226ce` on 2026-10-13.

GUI assistance is an opt-in local semantic layer. It exposes stable UI
identifiers, state telemetry, allowlisted commands, evidence requests, and
capsule requests through local stdin/control paths. It is not a remote debug
server and does not execute arbitrary code.

## Safety and launch boundary

The game must be launched with the explicit Automatia debug/UI option. Without
that option there is no UI control channel. Evidence and screenshots require
their corresponding explicit result/screenshot options. Malformed or unknown
commands are rejected.

## Interactive keyboard control

For a disposable local gameplay session, pass both
`--automatia-debug-ui` and `--automatia-debug-keyboard`. The keyboard bridge is
off by default and uses the same process-local stdin channel; it does not use
OS-wide input injection, a network listener, or arbitrary code. Keyboard
commands are accepted only when both debug options are active.

Commands:

```text
key_down <SDL key name>
key_up <SDL key name>
key_tap <SDL key name>
key_release_all
```

Examples include `key_down W`, `key_up W`, `key_tap Space`, and
`key_down Left Shift`. SDL validates names at runtime; empty, over-32-character,
unknown, or malformed names are rejected. At most 32 distinct keys may be held
by the tool at once. `key_down` holds until an explicit release, release-all,
or process cleanup. `key_up` is idempotent. `key_tap` schedules release after
at least one event/simulation frame. Repeated down on an already tool-owned key
does not duplicate the state. When a key is physically held, injection is
rejected; physical and tool-held state are tracked separately so releasing the
tool's key cannot release the user's held key.

Injection is rejected while Barony has an active console/text-input field.
Responses distinguish queued events from already-observed held state. The
`get_automation_state` response includes `keyboard.held` entries with the
physical, Automatia, effective `Input::keys`, and `keystatus` state. When
evidence is active, accepted/rejected commands are recorded by the existing UI
command event, and consumed keyboard events are recorded with tick, canonical
key, phase, source, and effective state. `key_release_all` is also run on
controlled quit and application cleanup.

The tool shares the regular `SDL_KEYDOWN`/`SDL_KEYUP` queue and the same event
state update used by native keyboard events. The structural tests do not prove
live movement. Live acceptance still requires observed gameplay movement while
a key is held, stopped movement after release, and successful cleanup.

Example launch (use the repository's licensed data directory and a fresh
results directory):

```text
build-codex-master\Release\barony.exe --automatia-debug-ui --automatia-debug-keyboard --automatia-results automatia-tests\results\keyboard-session --automatia-screenshots -windowed -size=1280x720 --nosteam -nosound
```

Then send newline-terminated commands on the game's stdin, for example:

```text
get_automation_state
key_down W
capture_evidence
key_up W
key_release_all
capture_evidence
quit
```

For a verified hold interval, request `key_down`, allow several normal frames
to run, inspect `get_automation_state` and evidence, then issue `key_up`. Do
not treat a queued acknowledgment alone as proof that gameplay changed.

## Coverage

The semantic model supports menu/gameplay state reporting, stable identifiers,
local recovery commands, evidence/capsule requests, and editor/ZED telemetry
where the current UI exposes it. Keyboard/navigation contracts are covered by
source/tests. Pointer-required, spatial editor, full graphical, and physical
VR workflows remain manual acceptance work.

## Current status

**STRUCTURALLY VERIFIED — LIVE GRAPHICAL ACCEPTANCE PENDING.** A current
display/audio-controlled GUI session was not run in this cycle. See
[TESTING.md](TESTING.md) and [VR.md](VR.md) for the live boundaries.

