# Zed | creation, not gameplay

`src/CMakeLists.txt#text_source_script_tester` includes the tester in the editor. `src/editor.cpp#openTextSourceScriptTester` wires the button to `src/text_source_script_tester.cpp#openTextSourceScriptTester`. It owns a working copy, registry filters and disposable session. `src/text_source_script.cpp#TestSession::run` evaluates @setvar, reports blocked world operations. Edit parser semantics there, not in the UI. See `tests/text_source_script_tests.cpp`. No game dispatcher or third-party script execution needed.

The editor owns the selected entity while editing. Inspect `src/buttons.cpp#buttonSpritePropertiesConfirm` case 41 and `src/editor_stair_properties.hpp#editorStairDelta` before changing stairs. Preview and confirm must agree. Fields 6..10 are numbers, never packed decoration text. Tile Stack shows layered tiles, not all sprites. Save via [map IO](world.md), not savegame code.

[Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) EDITOR-01, EDITOR-02, EDITOR-03. `tests/playable_z_characterization_tests.cpp#testAuthoredLayerStairFloorBounds` plus [Release checks](../../HISTORY_INDEX.md) do not cover pointer input. Reviewed: 0da226ef8b8489b1
