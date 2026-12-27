# S.A.M. 3.15.0 incorporation: scoping report (task 1, in progress)

Date: 2026-12-21. Status: SCOPING COMPLETE. No repository files changed for this task yet.

## What is in place

- Target framework: S.A.M. 3.15.0 from `C:\Users\conne\Downloads\SAM-Framework-3.15.0.zip`. Extracted to `%TEMP%\sam315` (outside the repo).
- Embedded framework in the worktree: `src\sam\framework`, `SAM_FRAMEWORK_VERSION` 3.8.0 (`sam_logger.hpp:33`).
- Committed framework in git HEAD: `SAM_FRAMEWORK_VERSION` 2.8.0.
- The 3.15.0 release notes describe engine-side hooks in `magic/castSpell.cpp`, `magic/actmagic.cpp` and `charclass.cpp`. Those files are not in the zip.

## Key finding: the worktree framework is a local fork, not a clean 3.8.0

- 28 tracked framework files are modified relative to HEAD (about 6,000 lines added). The change is not a version bump alone.
- 23 framework files are untracked local additions with no git history (for example `sam_net`, `sam_mp_*`, `sam_settings`, `sam_speed`, `sam_rules`, `sam_test`, `sam_music`, `sam_camera`, `sam_loot`). These are user or prior-agent work. A blind overwrite would delete them.
- Therefore a plain copy of 3.15.0 over `src\sam\framework` is NOT acceptable.

## Merge probe (read-only; `git merge-file`, base = HEAD 2.8.0)

| Category | Files | Meaning |
| --- | --- | --- |
| SAME | 71 | Already identical to 3.15.0 |
| MERGE | 58 | Differ and have a HEAD base. Conflicts counted by `git merge-file` |
| DIFFERS_NO_BASE | 23 | Untracked local files that also exist in 3.15.0. Need manual reconciliation |
| NEW_IN_315 | 9 | New in 3.15.0, to be added: `sam_ally_items`, `sam_lobby`, `sam_party`, `sam_party_loadouts.inc`, `sam_value` (.cpp/.hpp each) |

Conflict hot spots (count of conflict hunks): `sam_races.cpp` 6, `sam_spells.cpp` 6, `sam_world.cpp` 4, `sam_spells.hpp` 2, `sam_monsters.cpp` 1, plus about 40 files with 0 or 1.

Report file of the probe: `%TEMP%\sam315\merge_probe_report.txt`.

## Consequences

1. Three-way merge is the only safe route: base 2.8.0 (HEAD), ours = worktree, theirs = 3.15.0. The 2.8.0 to 3.15.0 jump is large, so many conflicts are expected.
2. The 23 untracked files need a reconciliation decision per file (keep local, take upstream, or combine). They must not be deleted.
3. The 3.15.0 features that need engine changes (refuse-cast event, race `starting_items`, real polymorph) need new code in `castSpell.cpp`, `actmagic.cpp` and `charclass.cpp`. These are not supplied by the zip.
4. Tests: the 3.15.0 notes list game-driven tests (`BeforeCastTest`, `RaceItemsTest`, `PolymorphTest`). They need Barony running, so they run one at a time with the game closed afterwards, per your rules.

## Proposed next steps (not started)

1. Build the merge in a staging folder outside the repo, not the worktree. Produce merged files and conflict lists per file.
2. Reconcile the 23 untracked files one by one and record each decision.
3. Compile the merged framework in a staging copy of the build, then in `build-codex-master-steam`.
4. Run offline checks first. Then run the 3.15.0 game-driven tests one at a time, closing Barony after each.
5. Fix framework issues found along the way. Record each issue in this document with its fix.

## Issues in the framework found so far

- None verified yet. The merge conflicts are not yet read, so no issue is claimed.

## Update: line-ending artefact found and corrected (2026-12-21)

- The local worktree copies are CRLF. The committed (git HEAD) and upstream copies are LF.
- Plain `git merge-file` therefore marks whole files as conflicts. The first staging run showed 57 hunks, with `sam_js_runtime.cpp` at 26,657 lines.
- The corrected staging (`%TEMP%\sam315\stage_merge2.ps1`) normalises both sides to LF for the merge and restores CRLF where the local file used CRLF. Result: 85 real conflict regions across 20 files. `sam_js_runtime.cpp` is now 11,829 lines with 13 regions.
- 13 STALE untracked files (camera, loot, mp_contracts.inc, mp_entities, mp_inventory, rules, speed) are taken from 3.15.0. Their differences were cosmetic or upstream additions.
- 4 AUTOMATIA_SPECIFIC files are kept local: sam_music and sam_settings (.cpp/.hpp). The settings rows are low confidence.
- 6 MIXED files need hand reconciliation: sam_mp_input, sam_net, sam_test (.cpp/.hpp).
- Lesson: check line endings of every input before any three-way merge.
- Snapshot of the pre-incorporation framework: `C:\Users\conne\Barony-Automatia-local-snapshots\sam_framework_pre_3.15_20261221`.

## Local history

- Checkpoint commits, if made, stay local. Nothing is pushed until a major issue is complete.
