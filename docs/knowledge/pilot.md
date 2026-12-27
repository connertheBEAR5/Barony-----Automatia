# Retrieval pilot and tool choices

[Atlas reference](README.md) · [Evidence](../HISTORY_INDEX.md)

## Measured in this checkout, 2026-12-20

Generator v3: 647 paths (439 src including 57 untracked, 45 tests, 42 runner definitions/suites, 67 docs, 33 cmake, 10 tools, 4 CI, 7 selected root files), 37 VS projects with matching sources, 22,514 candidate spellings and 4,842 literal includes. No ignored src paths matched this selection. Config.hpp.in and Windows resource recipes count as inventory, not parsed declarations. The baseline includes upstream Barony and fork changes, not a per-file authorship claim.

Run `python -B tools/atlas.py module NAME --limit 6`. Counts include omission notices and trailing LF. Compare Python regex search over the same sorted 471 indexed src/tests .cpp, .hpp and CMakeLists.txt paths, retaining each matching line once as path:line:text plus LF. Times are one wall-clock sample in ms, not a benchmark: CLI includes interpreter and freshness check. Plain scan used an in-process path list, no CLI startup. UTF-8 bytes, not tokens. Neither includes reading the selected code afterward.

| Question / NAME | Atlas files / bytes / ms | Plain files / lines / bytes / ms | Plain first six bytes |
| --- | --- | --- | --- |
| Explicit FLOR to actors / world | 6 / 514 / 619 | 27 / 95 / 8,762 / 698 | 550 |
| Input to collision and light / input | 6 / 457 / 614 | 41 / 167 / 16,573 / 684 | 558 |
| Which target owns script testing / editor | 6 / 512 / 608 | 8 / 21 / 1,717 / 664 | 416 |

Patterns in row order (case sensitive):

```text
FLOR|assignActions|ensurePlayableFloorGeometryForEntity
Move Forward|clipMove|transitionToPlayableFloor|lightmapForPlayableFloor
Text Source Script Tester|TextSourceScriptTester|text_source_script_tester|TestSession::run
```

All 18 paths resolved and 16/16 nonempty symbol or build-token spellings were found. This measures handpicked anchors, not global parser accuracy. Manual checks:

1. [World](modules/world.md): files.cpp extension reader and maps.cpp assignActions (7446, preparation 7558) lead to playable_z_map.cpp:198. Explicit tiles survive. Both tests are relevant, one includes source checks and the other executes engine behavior. actladder is downstream, not a loader.
2. [Input](modules/input.md): input.cpp analog, actplayer.cpp handlePlayerMovement and clipMove use in actPlayer, collision.cpp:2125, entity.cpp:138 and light.cpp:224 cover distinct operations, not a direct call chain. drawStatusNew is UI context.
3. [Editor](modules/editor.md): src/CMakeLists.txt and `target text_source_script_tester.cpp` identify editor.vcxproj:490. Button wiring, modal definition, TestSession::run and text_source_script_tests already exist. buttons.cpp is a neighboring properties example, not the tester implementation.

Total atlas output 1,483 bytes versus 27,052 for all lines. Limiting plain search to the first six per question yields 1,524 bytes and even wins on editor size. Those lines need not cover all stages. The advantage here is selecting roles and tests, not guaranteed speed or cost savings. The initial lexical query included comment prose. Filtering leading comment stars left the declaration and definition for assignActions. Still verify source.

## Why this tool

Public references consulted without sending repository data. No installs, service changes or package execution. The local shell lacked graphify, aider, repomix, ctags, tree-sitter, rg and mmdc. Python had no graphify or tree_sitter module. MSVC was available through the VS environment, not default PATH.

- Graphify [official repository](https://github.com/Graphify-Labs/graphify): local structural C/C++ extraction and query/HTML views are plausible. Windows integrations documented, not proof of Jcode slash support. No installed version. Header-language ambiguity and mixed-media semantic processing, which can invoke a model, require review. Repository lists Apache-2.0 and MIT files. Check exact package terms before any adoption. Not used.
- [Aider map](https://aider.chat/docs/repomap.html): borrow small relevant slices, not a new assistant. [Repomix](https://repomix.com/): compressed signatures can omit the very guard being debugged. No bundles or uploads.
- [CMake File API](https://cmake.org/cmake/help/latest/manual/cmake-file-api.7.html): prefer configuration-aware codemodel if already available. None here. Existing generated VS projects plus cache avoid reconfiguration. [Universal Ctags](https://docs.ctags.io/en/latest/man/ctags-json-output.5.html) requires JSON support. No parser installed for this route.
- [Jcode layering](https://github.com/1jehuang/jcode/blob/master/docs/SYSTEM_PROMPT_CONFIG.md): keep the existing project prompt and route via checkpoint. [C4](https://c4model.com/diagrams), [arc42](https://arc42.org/overview/) and [Diataxis](https://diataxis.fr/) informed the original context and flow sketches, risk table and separate tutorial, how-to and reference. Plain text diagrams require no renderer.
