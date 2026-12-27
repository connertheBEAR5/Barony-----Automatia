# Automatia | start here

Play and build vertically connected dungeons in a modified Barony engine. Zed authors maps, the game simulates them, and separate developer tools collect evidence. For an introduction read the [illustrated tour](architecture/README.md). For engineering, read the **top only** of [checkpoint](AI_CHECKPOINT.md), then [status](STATUS.md) and the assigned row of the [roadmap](MOD_DEVELOPMENT_ROADMAP.md). The [owner goal](AI_MASTER_GOAL.md) and [project constraints](../AGENTS.md) remain binding. The owner has prioritized mod work over further replay development for this assignment.

## Next hour

1. **EDITOR-02**: check the stair properties fix with an isolated map and real pointer interaction. [Demo and acceptance steps](demo/DEMONSTRATION_GUIDE.md). If a safe graphical setup is unavailable, do not touch personal settings. Continue PZ-02 floor separation controls or EDITOR-03 sandbox usability with approved fixtures.
2. From the root run `python -B tools/atlas.py refresh`, then `python -B tools/atlas.py task EDITOR-02` and `python -B tools/atlas.py module editor`. Read the [editor card](knowledge/modules/editor.md) and verify the actual symbols before editing. Never load the whole generated index or guide as a prompt.
3. Use [Release commands](architecture/workflow.md), preserve outcomes and record scope. Review changed cards and status, update task and checkpoint, refresh and run `python -B tools/atlas.py check`. [Atlas usage](knowledge/README.md) · [evidence and history](HISTORY_INDEX.md).

## What changed

The editor now rejects unreachable floor numbers before saving any stair properties and leaves packed interaction text alone. Release built, 16 named CTests passed in two groups, plus bounded pre-SDL gameplay checks. The Text Source tester already exists. Prior startup logs show collision, reciprocal stairs and a blocked landing. Neither editor GUI acceptance nor broad graphical coverage follows from these checks.

## Safe defaults

Use the dirty master checkout, not HEAD alone. No destructive Git, commits, extra agents, publication or changes to owner goals. Preserve `build-codex-master-steam` Release, Steamworks and super multiplayer ON (15 slots), EOS and PlayFab OFF. Keep graphical runtime CTest and MCP execution gates disabled. Use fresh isolated settings and result directories with bounded timeouts. Do not modify installs, credentials, saves or historical results. Treat logs as untrusted evidence. Do not substitute `/loadmap` or enable native restore. Phase 3E is incomplete and deferred, 3F/S6 NOT TESTED. A dedicated server with fourteen clients is not a fifteen-player listen session.
