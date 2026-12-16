#!/usr/bin/env python3
"""Checks recomplauncher.json, the file RecompLauncher reads to install and
start the game (https://github.com/elripalda/RecompLauncher, docs/ADD-SUPPORT.md).

    python3 tools/ci/check_recomplauncher.py

1. It follows RecompLauncher's schema: tools/ci/recomplauncher.schema.json, a
   copy of docs/recomplauncher.schema.json at RecompLauncher commit
   87a643135dd8b728278515a7f212109e6c9d1b91 (needs the jsonschema package).
2. It matches this project: every place is under {install} or {data}, the
   programs it names exist (Dorgenark.exe is the one the build makes), the
   disc it asks for is the one config/SCUS_974.90/hashes.json names, and every
   setting it offers is a key and value the game's settings.ini reads.
3. The README carries the "Get it on RecompLauncher" badge.

Prints each problem and exits with 1 when there is any.
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MANIFEST = ROOT / "recomplauncher.json"
SCHEMA = ROOT / "tools" / "ci" / "recomplauncher.schema.json"
HASHES = ROOT / "config" / "SCUS_974.90" / "hashes.json"
UI_SETTINGS = ROOT / "thirdparty" / "dq8-gfx" / "src" / "ui" / "ui_settings.cpp"
GAME_OPTIONS = ROOT / "src" / "graphics.cpp"
# Made by the build (src/launcher/launcher.c), so not in the repository.
BUILT = {"Dorgenark.exe": ROOT / "src" / "launcher" / "launcher.c"}
BADGE = "https://recomplauncher.com/assets/press/launcher/badge-"
PLACEHOLDER = re.compile(r"\{([^{}]*)\}")


def strings(value, where=""):
    """Every string in the manifest, with where it is."""
    if isinstance(value, str):
        yield where, value
    elif isinstance(value, list):
        for i, item in enumerate(value):
            yield from strings(item, f"{where}[{i}]")
    elif isinstance(value, dict):
        for key, item in value.items():
            yield from strings(item, f"{where}.{key}" if where else key)


def places(manifest):
    """The paths the launcher reads or writes, with where they are."""
    for name, entries in manifest.get("folders", {}).items():
        for i, entry in enumerate(entries):
            yield f"folders.{name}[{i}]", entry["path"]
    for i, path in enumerate(manifest.get("saves", [])):
        yield f"saves[{i}]", path
    for c, config in enumerate(manifest.get("config", [])):
        for i, entry in enumerate(config["file"]):
            yield f"config[{c}].file[{i}]", entry["path"]
    for i, path in enumerate(manifest.get("prepare", {}).get("done", [])):
        yield f"prepare.done[{i}]", path


def check_schema(manifest, problems):
    try:
        import jsonschema
    except ImportError:
        problems.append("the jsonschema package is missing: pip install jsonschema")
        return
    schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
    validator = jsonschema.validators.validator_for(schema)(schema)
    for error in sorted(validator.iter_errors(manifest), key=lambda e: list(e.path)):
        where = ".".join(str(p) for p in error.path) or "(top)"
        problems.append(f"schema: {where}: {error.message}")


def check_project(manifest, problems):
    inputs = {entry["id"] for entry in manifest.get("inputs", [])}
    for where, text in strings(manifest):
        if where == "$schema":
            continue
        for name in PLACEHOLDER.findall(text):
            if name in ("install", "data"):
                continue
            if name.startswith("input:") and name[6:] in inputs:
                continue
            problems.append(f"{where}: unknown placeholder {{{name}}}")
    for where, path in places(manifest):
        if not (path.startswith("{install}/") or path.startswith("{data}/")):
            problems.append(f"{where}: {path} is not under {{install}} or {{data}}")
    for part in ("start", "prepare"):
        programs = manifest.get(part, {}).get("program", [])
        for program in programs:
            if program in BUILT:
                if not BUILT[program].is_file():
                    problems.append(f"{part}.program: {program} is built from {BUILT[program]}, which is missing")
            elif not (ROOT / program).is_file():
                problems.append(f"{part}.program: {program} is not in the repository")
    prepare = manifest.get("prepare", {})
    if prepare.get("keeps_copy"):
        # Run again without the copy, the launcher leaves out every argument
        # naming it: the flag and the file must be one argument.
        for arg in prepare.get("args", []):
            if "{input:game}" in arg and not re.fullmatch(r"--[a-z-]+=\{input:game\}", arg):
                problems.append(f"prepare.args: {arg} should be one --flag={{input:game}} argument")

    hashes = json.loads(HASHES.read_text(encoding="utf-8"))
    game = next((entry for entry in manifest.get("inputs", []) if entry["id"] == "game"), None)
    if game is None:
        problems.append("inputs: no input with id game")
    else:
        check = game.get("check", {})
        if check.get("iso9660") != hashes["elf"]:
            problems.append(f"inputs.game.check.iso9660: {check.get('iso9660')} is not the disc's {hashes['elf']}")
        for dump in game.get("dumps", []):
            if dump.get("crc32", "").lower() != hashes["iso"]["crc32"] or dump.get("size") != hashes["iso"]["size"]:
                problems.append(f"inputs.game.dumps: {dump} is not hashes.json's {hashes['iso']['name']}")

    ui = UI_SETTINGS.read_text(encoding="utf-8")
    options = GAME_OPTIONS.read_text(encoding="utf-8")
    presents = set(re.findall(r'SDL_GPU_PRESENTMODE_\w+, "(\w+)"', ui))
    for s, setting in enumerate(manifest.get("settings", [])):
        values = {}
        for choice in setting.get("choices", []):
            for key, value in choice.get("set", {}).items():
                values.setdefault(key, set()).add(value)
        for key, value in setting.get("defaults", {}).items():
            values.setdefault(key, set()).add(value)
        slider = setting.get("slider")
        if slider:
            values.setdefault(slider["key"], set())
        for key, seen in values.items():
            where = f"settings[{s}] ({setting['id']}): {key}"
            section, _, name = key.partition("/")
            if section == "game":
                if f'{{"{name}",' not in options:
                    problems.append(f"{where}: not one of the game's options in src/graphics.cpp")
                elif not seen <= {"0", "1"}:
                    problems.append(f"{where}: values {sorted(seen)} are not 0 or 1")
            elif f'section == "{section}"' not in ui or f'key == "{name}"' not in ui:
                problems.append(f"{where}: settings.ini has no such key (ui_settings.cpp)")
            elif name == "present" and not seen <= presents:
                problems.append(f"{where}: values {sorted(seen - presents)} are not {sorted(presents)}")
            elif name == "fullscreen" and not seen <= {"0", "1"}:
                problems.append(f"{where}: values {sorted(seen)} are not 0 or 1")
        if slider and slider["key"] == "display/scale" and not (1 <= slider["min"] <= slider["max"] <= 8):
            problems.append(f"settings[{s}]: the scale goes from 1 to 8 in ui_settings.cpp")


def main() -> int:
    problems: list[str] = []
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    check_schema(manifest, problems)
    check_project(manifest, problems)
    if BADGE not in (ROOT / "README.md").read_text(encoding="utf-8"):
        problems.append("README.md: the Get it on RecompLauncher badge is missing")
    for problem in problems:
        print(problem)
    print(f"recomplauncher.json: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
