# Barony Automatia — authoritative master goal

> **USER-CONTROLLED — AGENTS MUST NOT MODIFY**
>
> This is the authoritative project objective, not a runtime progress report. Agents may identify issues and recommend revisions, but only the user may approve and apply changes to this file. This instruction does not technically prevent file modification; no file permissions are changed by this setup.

## Current primary objective

Complete **Phase 3E native deterministic Bug Capsule restoration and authoritative replay acceptance**.

Acceptance requires all of the following:

1. Complete native deterministic state capture.
2. Correct restoration of production `Player` and `Stat` state.
3. Correct `Entity` and `Item` identity preservation.
4. Correct map geometry and ownership reconstruction.
5. Correct Playable-Z floor restoration.
6. Correct inventory, equipment, and hotbar references.
7. Correct entity ages and simulation timers.
8. Correct RNG state and advancement.
9. Successful native startup initialization.
10. Verified genuine production simulation updates.
11. Deterministic replay of captured input events.
12. Matching canonical state against an independent source recording.
13. Passing authoritative Phase 3E acceptance.
14. Preservation of evidence and applicable regression coverage.

Intermediate fixture success, bounded production-path tests, and offline evaluator success are useful evidence but are not authoritative Phase 3E acceptance. Report them with their actual scope. Phase 3E is complete only when the authoritative acceptance requirements above pass against the independent source recording.

**Phase 3F and S6 are NOT TESTED and outside the current mission.** Do not expand this mission to those phases unless the user changes the master goal.

## Permanent engineering and preservation constraints

- Steamworks ON.
- `BARONY_SUPER_MULTIPLAYER` ON, preserving 15 total player slots.
- EOS OFF.
- PlayFab OFF.
- Preserve ordinary gameplay, VR, multiplayer, and Playable-Z behavior.
- Preserve historical evidence and recordings. Do not overwrite or discard them.
- Never weaken canonical hashes or acceptance rules to manufacture PASS.
- Never fabricate verification results. Distinguish verified evidence from inference and untested claims.
- Preserve the existing dirty working tree as authoritative. Do not discard, overwrite, or incorporate unrelated work.

### Autonomy and game-testing policy

The user authorizes autonomous development, compilation, offline testing, and controlled unattended Barony game testing when permitted by existing system and security controls. Game testing must use owned isolated sessions, bounded timeouts, evidence collection, and cleanup. Never bypass native restore capability checks, MCP security requirements, or other independent authorization controls. No public Steam lobbies, real-player interactions, purchases, or unrelated external actions are authorized. Do not create additional AI agents.

### Prohibited repository operations

Without further authorization, do not run:

- `git reset`
- `git clean`
- `git stash`
- `git checkout`
- `git commit`
- `git push`
- destructive cleanup

Do not change Windows ACLs or other file permissions without separate approval. Project instructions in Markdown are not technical access control and must not be represented as such.

## Goal governance

This master file remains separate from agent-generated progress. Agents may update `docs/AI_CHECKPOINT.md` with concise, verified progress and recommendations. Agents must not revise this objective when implementation problems are discovered. Only the user may approve and apply a master-goal change.
