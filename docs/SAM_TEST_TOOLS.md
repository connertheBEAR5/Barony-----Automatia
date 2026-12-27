# SAM testing tools

These tools complement the existing per-mod crash/load/hang runner in
`tools/sam_workshop_acceptance.py`.

## Package audit

Run the read-only structural audit before mounting third-party mods:

```powershell
python tools/sam_mod_audit.py "C:\path\to\mod" --json "C:\path\to\audit.json"
```

It checks `mod.json`, declared file paths, referenced JSON syntax, namespaced
ID formatting and duplicates, and JSON files elsewhere in the package. It
does not claim schema or engine compatibility and never modifies the mod.

## SAM 3.8 scripted-input acceptance

Run with the Automatia executable and a game asset directory:

```powershell
python tools/sam_38_input_acceptance.py `
  --barony "C:\path\to\barony.exe" `
  --datadir "C:\path\to\BaronyAutomatia-Windows-x64" `
  --results "C:\path\to\new-results-folder"
```

The fixture is copied into an isolated run profile and starts with Steam and
sound disabled. It exercises Lua `sam_set_facing`, `sam_get_facing`,
`sam_hold_input`, `sam_is_action_held`, `sam_release_input`, and
`sam_press_input`. The report separates API checks, real position-change
evidence, process result, and logs. It does not establish multiplayer input
behavior or JavaScript parity.

Generated files include `acceptance.json`, `process.log`, the SAM session log
when available, and the disposable profile. The result path must not already
exist so prior evidence cannot be overwritten.

## Further useful checks

- Add a paired JavaScript fixture for SAM 3.8 input parity.
- Add focused save/load round-trip fixtures for custom items, entities, and
  Playable-Z ownership.
- Extend workshop runs to assert mod-specific expected events or world-state
  changes, alongside their existing crash, hang, and load checks.
- Add comparative screenshot capture for visual-only mod regressions; image
  comparison should remain a review aid rather than an automatic pass gate.
