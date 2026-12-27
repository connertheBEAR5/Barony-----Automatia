# Automatia | five-minute internal demonstration

**Opening:** Two people can stand in the same square on different floors. Should one arrow hit both? Automatia extends the Barony foundation so creators can describe connected spaces and players can travel between them. The interesting engineering problem is keeping movement, lighting and persistence in agreement. This is an unofficial development fork, not a product release.

`creator -> Zed map -> game simulation -> local views and optional peers`

## What to show

| Time | Action | Evidence and limit |
| --- | --- | --- |
| 0:00 | Show the [two-room sketch](../architecture/floors.md). Ask what the wall should do. | Original illustration, not a game capture. |
| 1:00 | Compare the two [recorded collision outcomes](../HISTORY_INDEX.md) verbally: stop near 92 versus pass 171. Describe the blocked return. | Historical offline observations of specific layouts. Not a fresh live run. |
| 2:00 | Draw the [lookout](../architecture/creation.md) and explain +2 from floor zero. If prepared, perform the local editor exercise below. | [EDITOR-01](../MOD_DEVELOPMENT_ROADMAP.md) build, parser and isolated edit check verified. Live editor behavior awaits observation. |
| 3:00 | Show the two @setvar writes and explain why the tester cannot activate live damage. | text_source_script CTest passed. Not external mod certification. |
| 4:00 | Internally, query `python -B tools/atlas.py module world --limit 4`, then show the [status matrix](../STATUS.md). | Local code locator only. Six synthetic VR tests are not a headset. Fourteen remotes do not prove fifteen simultaneous listen characters. |

## Optional supervised editor exercise | EDITOR-02

Prerequisites: Windows Release build and matching staged DLLs, authorized local data, display, separate disposable settings/output and original map copies. Prepare a stair on internal layer 1 with known existing interaction text in a test fixture, plus a one-floor control. If isolation, fixture or permissions cannot be established, stay with the diagrams. Do not point at a personal profile or save into a licensed installation.

1. Use an owned offline editor session with a five-minute timeout. Record build hash and initial map digest locally. Show the sidebar and Tile Stack. Check the dialogue floor picker switches preview and Cancel restores the old layer.
2. Change the model and type a lone minus in Floors, then -1. Confirm should keep the dialog open. Cancel and reopen: no change to the entity. Try +2 and a valid model. Preview should show 0 to 2. Confirm and verify undo, then reapply and save **as a new file**.
3. Reopen, check delta, model, offsets and original packed interaction text against the initial fixture. Check the ordinary map still opens. Note failures and unobserved steps separately. A preview cannot prove the runtime landing.
4. Exit normally without saving other changes. At timeout stop only the owned process. Retain isolated evidence, revert to the untouched copy by reopening it. Do not expose the desktop, personal paths, accounts, logs, proprietary assets or source in external materials.

**Close:** Next are spatial editor and cross-floor gameplay checks. Live Steam and headset validation need separate environments. Native deterministic replay work is deferred. No external publication or distribution rights implied. [Back to tour](../architecture/README.md).
