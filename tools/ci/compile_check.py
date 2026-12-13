#!/usr/bin/env python3
"""Compiles Dorgenark's own source files (src/) with the strict warnings, for the
GitHub check of each pull request: any warning or error fails it.

The game's generated code comes from the disc and never goes to GitHub, so this
configures the build with empty stand-ins for it and only checks the source files
of the roguegalaxy target (-fsyntax-only: nothing is linked and no game is built).

    python tools/ci/compile_check.py [build folder] [extra compiler flags...]

Needs clang, Ninja, CMake and the submodules. On Linux, libc++ (as the Windows
build uses) is asked for with -stdlib=libc++ by default.
"""

import json
import os
import shlex
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
GENERATED = ("main", "title", "insmenu", "normal", "factory", "insect")


def stand_ins(folder):
    """Empty generated-code folders, enough for the build to be configured."""
    for name in GENERATED:
        path = os.path.join(folder, name)
        os.makedirs(path, exist_ok=True)
        for file in ("overlay_info.h", "ps2_recompiled_functions.h", "ps2_recompiled_stubs.h"):
            open(os.path.join(path, file), "w").close()
        for file in ("register_functions.cpp", "stand_in.cpp"):
            with open(os.path.join(path, file), "w") as out:
                out.write("// stand-in for the generated code (CI)\n")


def check(entry, extra):
    file = entry["file"]
    args = shlex.split(entry["command"]) if "command" in entry else list(entry["arguments"])
    kept, skip = [], False
    for arg in args:
        if skip:
            skip = False
        elif arg in ("-o", "-MF", "-MT", "-MQ"):
            skip = True
        elif arg not in ("-c", "-MD", file):
            kept.append(arg)
    run = subprocess.run(kept + ["-fsyntax-only"] + extra + [file], cwd=entry["directory"],
                         capture_output=True, text=True)
    return file, run.returncode, run.stderr


def main():
    build = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "ci-check"))
    extra = sys.argv[2:] or (["-stdlib=libc++"] if sys.platform.startswith("linux") else [])
    generated = os.path.join(build, "generated")
    stand_ins(generated)
    subprocess.run(["cmake", "-S", ROOT, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                    "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++",
                    "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON", f"-DRG_GENERATED_DIR={generated}"], check=True)

    with open(os.path.join(build, "compile_commands.json")) as db:
        entries = json.load(db)
    src = os.path.join(ROOT, "src") + os.sep
    ours = [e for e in entries
            if os.path.abspath(os.path.join(e["directory"], e["file"])).startswith(src)
            and "roguegalaxy" in e.get("output", "")]
    if not ours:
        print("No source files of the roguegalaxy target found in compile_commands.json")
        return 1

    bad = 0
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        for file, code, errors in pool.map(lambda e: check(e, extra), ours):
            if code != 0 or errors.strip():
                bad += 1
                print(f"--- {os.path.relpath(file, ROOT)}")
                sys.stdout.write(errors)
    print(f"\n{len(ours)} files checked, {bad} with warnings or errors")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
