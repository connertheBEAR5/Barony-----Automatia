# Local atlas | reference

[Start](../START_HERE.md) → [task](../MOD_DEVELOPMENT_ROADMAP.md) → one card → inspect the actual function. The [tour](../architecture/README.md) explains why. The [register](../HISTORY_INDEX.md) identifies evidence. Cards refer to dirty master as reviewed on 2026-12-20, Windows Steam Release unless noted. Reviewed is a content stamp, not a certification.

| Change | First card | Then |
| --- | --- | --- |
| Tick, performance | [Engine](modules/engine.md) | [Build and deployment](modules/build.md) |
| Floor, light or sound | [World](modules/world.md) | [Presentation](modules/presentation.md) |
| Movement, UI or combat | [Input](modules/input.md) | [Actor ownership](modules/entities.md), [navigation](modules/navigation.md) |
| Map or scripts | [Editor](modules/editor.md) | [SAM](modules/sam.md), [persistence](modules/persistence.md) |
| Peer or headset | [Network](modules/network.md) | [VR](modules/vr.md) |
| Evidence | [Testing](modules/testing.md) | [Runner](../AUTOMATIA_TEST_RUNNER.md) |

## Commands

Python 3.9+ standard library, repository root. No service, credentials, MCP, installation, agent or model.

```bat
python -B tools/atlas.py build
python -B tools/atlas.py status
python -B tools/atlas.py module world --limit 6
python -B tools/atlas.py path playable_z
python -B tools/atlas.py symbol assignActions
python -B tools/atlas.py deps playable_z.hpp --limit 5
python -B tools/atlas.py task EDITOR-02
python -B tools/atlas.py test text_source
python -B tools/atlas.py target text_source_script_tester.cpp
python -B tools/atlas.py stamps
python -B tools/atlas.py refresh
python -B tools/atlas.py check
python -B tests/atlas_tests.py
```

Build reconstructs the ignored `generated/atlas.json`. Refresh hashes all scoped files but reuses unchanged extraction and atomically replaces the cache. Rename = deletion plus addition. No timestamps. Queries also hash current inputs, warn and use a fresh in-memory view on drift. Check fails on stale index, invalid schema, unresolved core relative file links, bad card anchors or duplicate IDs. It does not check external links, fragment anchors or truth of prose. Rebuild after tool/schema changes or suspected tampering. Treat the local cache as disposable, not a source of truth.

Each card lists inspected `path#spelling` anchors in backticks. Review changed sources and callers, correct prose and links, then manually set Reviewed to the relevant stamps value (first 16 SHA-256 hex digits of sorted referenced path-to-hash JSON). A refresh alone never approves a card. Unreferenced dependencies or changed policy require human review. Results default to 12 rows, max 50, 500 characters each, omissions reported. Search is case-insensitive substring. Test searches paths, not CTest registrations. Use CTest -N separately.

## Extraction contract

[Generator](../../tools/atlas.py) schema 1. File keys are normalized relative paths, values include byte count and SHA-256. Edge metadata under `edges` defines origin, confidence and row shape for each relation. Locator = parent path plus 1-based line, or target project plus line. A symbol occurrence is file + spelling + line, not a permanent overload identity. Tasks use stable IDs. Manual runtime sequences reside in cards. Includes try local directory, src, then root, without compiler resolution. No resolved calls, branch evaluation, macro expansion or guaranteed overload coverage. Regex may find declarations or initializers and miss templates, constructors or multiline signatures. Check the definition.

Reads selected root controls, src/test C-family and Python files, tools Python, docs Markdown, CMake, CI shell inventory and test suite/definition JSON. Includes untracked and ignored code within these scopes. Skips linked/reparse paths, files over 4 MiB in scanned directories, known vendor subtrees (ImGui, Lua, QuickJS, TypeScript, nlohmann), fixtures, assets, builds, results, dumps and logs. This is an engineering selection, not a license classifier. Content of documents and test definitions is not exported as a prompt. Local only.

No File API codemodel existed. Reads only whitelisted cache settings and root VS project ClCompile membership joined to known sources. Multi-config conditions not evaluated. Missing VS projects mean no target edges. Inspect root and src CMakeLists for actual registration. No generator changes. See [pilot and tool decisions](pilot.md).
