#!/usr/bin/env python3
"""Build and run host-side unit tests for pure firmware modules.

Compiles src/lunar.c and src/ui.c (+ ui_font_data.c) against the test mains in
this directory. Needs a host C compiler in PATH (cc/gcc/clang, or MSVC cl in
a Developer Command Prompt / pico-env environment).
"""

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
TESTS = ROOT / "tests"


def find_compiler():
    candidates = [os.environ.get("CC"), "cc", "gcc", "clang", "cl"]
    for name in candidates:
        if not name:
            continue
        path = shutil.which(name)
        if path:
            kind = "msvc" if Path(path).name.lower().startswith("cl.") else "unix"
            return kind, path
    raise SystemExit("No host C compiler found (set CC or use a dev prompt)")


def build_and_run(kind, cc, name, sources):
    out_dir = Path(tempfile.mkdtemp(prefix="ephub-test-"))
    exe = out_dir / (name + (".exe" if kind == "msvc" else ""))
    cmd = [cc]
    if kind == "msvc":
        cmd += ["/nologo", "/W4", "/utf-8", "/I", str(SRC), f"/Fe:{exe}"]
        cmd += [str(s) for s in sources]
    else:
        cmd += ["-std=c11", "-Wall", "-Wextra", "-I", str(SRC), "-o", str(exe)]
        cmd += [str(s) for s in sources]
    print("+", " ".join(cmd))
    r = subprocess.run(cmd, cwd=out_dir)
    if r.returncode != 0:
        raise SystemExit(f"compile failed for {name}")
    r = subprocess.run([str(exe)], cwd=out_dir)
    if r.returncode != 0:
        raise SystemExit(f"test failed for {name}")
    shutil.rmtree(out_dir, ignore_errors=True)


def main():
    kind, cc = find_compiler()
    print(f"Using compiler: {cc} ({kind})")
    build_and_run(kind, cc, "test_lunar", [SRC / "lunar.c", TESTS / "test_lunar.c"])
    build_and_run(kind, cc, "test_ui",
                  [SRC / "ui.c", SRC / "ui_font_data.c", TESTS / "test_ui.c"])
    print("All host tests passed.")


if __name__ == "__main__":
    sys.exit(main())
