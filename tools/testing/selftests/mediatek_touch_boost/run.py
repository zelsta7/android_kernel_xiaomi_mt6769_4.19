#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Run native touch-boost C bodies with deterministic mocked kernel APIs."""

import argparse
import hashlib
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
SOURCE = Path("drivers/misc/mediatek/performance/touch_boost/touch_boost.c")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", metavar="REF",
                        help="test the driver at a git revision instead of the working tree")
    parser.add_argument("--cc", default=os.environ.get("CC", "clang"),
                        help="host compiler command (default: CC or clang)")
    args = parser.parse_args()
    if args.baseline:
        source = subprocess.check_output(
            ["git", "show", args.baseline + ":" + SOURCE.as_posix()], cwd=ROOT)
    else:
        source = (ROOT / SOURCE).read_bytes()

    print("driver:", args.baseline or "working tree", flush=True)
    for name, content in [(SOURCE.as_posix(), source)] + [
            (path.name, path.read_bytes())
            for path in (HERE / "run.py", HERE / "mock.h", HERE / "tests.h")]:
        print("sha256", hashlib.sha256(content).hexdigest(), name, flush=True)

    # Only remove includes. Native function bodies/control flow stay unchanged.
    code = "\n".join(line for line in source.decode().splitlines()
                     if not line.startswith("#include"))
    features = "#define FIXED_NATIVE\n" if "tb_free_policies" in code else ""
    # Respect TMPDIR; otherwise prefer the harness's existing approved area.
    preferred = Path("/tmp/opencode")
    temp_root = None
    if "TMPDIR" not in os.environ and preferred.is_dir():
        temp_root = preferred
    with tempfile.TemporaryDirectory(prefix="mediatek-touch-boost-", dir=temp_root) as tmp:
        unit = Path(tmp) / "native.c"
        binary = Path(tmp) / "test"
        unit.write_text('#include "mock.h"\n' + features + code +
                        '\n#include "tests.h"\n')
        compiler = shlex.split(args.cc)
        command = compiler + [
            "-std=gnu11", "-g", "-O1", "-fsanitize=address,undefined",
            "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", "-UNDEBUG",
            "-Wall", "-Wextra", "-Wno-unused-parameter",
            "-Wno-unused-function", "-Wno-unused-variable",
            "-Wno-sign-compare", "-I", str(HERE), str(unit), "-o", str(binary),
        ]
        print("compiler:", args.cc, "(ASan + UBSan required)", flush=True)
        subprocess.run(command, check=True)
        env = os.environ.copy()
        env.setdefault("ASAN_OPTIONS", "detect_leaks=1:halt_on_error=1")
        env.setdefault("UBSAN_OPTIONS", "halt_on_error=1:print_stacktrace=1")
        return subprocess.run([str(binary)], env=env).returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, subprocess.CalledProcessError) as error:
        print("touch boost selftest:", error, file=sys.stderr)
        sys.exit(1)
