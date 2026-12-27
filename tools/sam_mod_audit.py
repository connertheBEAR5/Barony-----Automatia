#!/usr/bin/env python3
"""Read-only structural audit for one or more SAM mod folders."""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path, PurePosixPath

MANIFEST_LISTS = (
    "classes", "races", "spells", "items", "monsters", "recipes",
    "workbenches", "sounds", "models", "maps", "scripts",
)
ID_PATTERN = re.compile(r"^[a-z0-9_.-]+:[a-z0-9_.-]+$")


def read_json(path: Path):
    try:
        return json.loads(path.read_text(encoding="utf-8-sig")), None
    except (OSError, UnicodeError, json.JSONDecodeError) as exc:
        return None, str(exc)


def audit_mod(root: Path) -> dict:
    root = root.resolve()
    errors: list[str] = []
    warnings: list[str] = []
    manifest_path = root / "mod.json"
    manifest, error = read_json(manifest_path)
    if error:
        return {"path": str(root), "status": "FAIL", "errors": [f"mod.json: {error}"], "warnings": []}
    if not isinstance(manifest, dict):
        return {"path": str(root), "status": "FAIL", "errors": ["mod.json root must be an object"], "warnings": []}

    for field in ("namespace", "name", "version"):
        if not isinstance(manifest.get(field), str) or not manifest[field].strip():
            errors.append(f"manifest field '{field}' must be a non-empty string")
    namespace = manifest.get("namespace", "")
    if namespace and not re.fullmatch(r"[a-z0-9_.-]+", namespace):
        errors.append("namespace should contain only lowercase letters, digits, _, ., and -")

    referenced: set[Path] = {manifest_path}
    seen_ids: dict[str, Path] = {}
    for field in MANIFEST_LISTS:
        entries = manifest.get(field, [])
        if entries is None:
            continue
        if not isinstance(entries, list):
            errors.append(f"manifest field '{field}' must be an array of relative paths")
            continue
        for value in entries:
            if not isinstance(value, str) or not value.strip():
                errors.append(f"manifest '{field}' contains a non-string or empty path")
                continue
            relative = PurePosixPath(value.replace("\\", "/"))
            if relative.is_absolute() or ".." in relative.parts:
                errors.append(f"manifest '{field}' path escapes the mod folder: {value}")
                continue
            target = (root / Path(*relative.parts)).resolve()
            if root not in target.parents:
                errors.append(f"manifest '{field}' path escapes the mod folder: {value}")
                continue
            if not target.is_file():
                errors.append(f"manifest '{field}' file is missing: {value}")
                continue
            referenced.add(target)
            if target.suffix.lower() == ".json":
                document, json_error = read_json(target)
                if json_error:
                    errors.append(f"{target.relative_to(root).as_posix()}: invalid JSON: {json_error}")
                    continue
                if isinstance(document, dict) and "id" in document:
                    item_id = document["id"]
                    if not isinstance(item_id, str) or not ID_PATTERN.fullmatch(item_id):
                        errors.append(f"{target.relative_to(root).as_posix()}: id must be a namespaced lowercase identifier")
                    elif item_id in seen_ids:
                        errors.append(f"duplicate id '{item_id}' in {seen_ids[item_id].relative_to(root).as_posix()} and {target.relative_to(root).as_posix()}")
                    else:
                        seen_ids[item_id] = target

    for path in root.rglob("*.json"):
        if path in referenced:
            continue
        _, json_error = read_json(path)
        if json_error:
            errors.append(f"{path.relative_to(root).as_posix()}: invalid JSON: {json_error}")

    for entry in root.rglob("*"):
        if entry.is_symlink():
            try:
                entry.resolve().relative_to(root)
            except ValueError:
                warnings.append(f"symlink points outside mod folder: {entry.relative_to(root).as_posix()}")

    return {
        "path": str(root), "name": manifest.get("name", root.name),
        "namespace": namespace, "version": manifest.get("version", ""),
        "status": "FAIL" if errors else "PASS", "errors": errors,
        "warnings": warnings, "manifest_files_checked": len(referenced) - 1,
        "namespaced_ids": len(seen_ids),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mods", nargs="+", type=Path, help="SAM mod folder(s), each containing mod.json")
    parser.add_argument("--json", dest="json_output", type=Path, help="write machine-readable report")
    args = parser.parse_args()
    results = []
    for path in args.mods:
        if not path.is_dir():
            results.append({"path": str(path), "status": "FAIL", "errors": ["mod folder does not exist"], "warnings": []})
        else:
            results.append(audit_mod(path))
    report = {"tool": "sam_mod_audit", "mods_checked": len(results), "results": results}
    for result in results:
        print(f"{result['status']}: {result.get('name', result['path'])} — {result['path']}")
        for issue in result.get("errors", []):
            print(f"  ERROR: {issue}")
        for issue in result.get("warnings", []):
            print(f"  WARNING: {issue}")
    if args.json_output:
        args.json_output.parent.mkdir(parents=True, exist_ok=True)
        args.json_output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(f"report: {args.json_output}")
    return 1 if any(result["status"] != "PASS" for result in results) else 0


if __name__ == "__main__":
    raise SystemExit(main())
