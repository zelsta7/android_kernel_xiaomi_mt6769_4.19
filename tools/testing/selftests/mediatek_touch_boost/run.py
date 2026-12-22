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
    parser.add_argument("--tsan", action="store_true",
                        help="also probe/run optional threaded configuration TSan checks")
    parser.add_argument("--fpsgo", action="store_true", help="test FPSGO activity and transactional last-touch fields too")
    args = parser.parse_args()
    if args.baseline:
        source = subprocess.check_output(
            ["git", "show", args.baseline + ":" + SOURCE.as_posix()], cwd=ROOT)
    else:
        source = (ROOT / SOURCE).read_bytes()

    print("driver:", args.baseline or "working tree", flush=True)
    for name, content in [(SOURCE.as_posix(), source)] + [
            (path.name, path.read_bytes())
            for path in (HERE / "run.py", HERE / "mock.h", HERE / "tests.h",
                         HERE / "thread_tests.h")]:
        print("sha256", hashlib.sha256(content).hexdigest(), name, flush=True)

    # Only remove includes. Native function bodies/control flow stay unchanged.
    code = "\n".join(line for line in source.decode().splitlines()
                     if not line.startswith("#include"))
    features = "#define FIXED_NATIVE\n" if "tb_free_policies" in code else ""
    fpsgo = "#define CONFIG_MTK_FPSGO_V3 1\n" if args.fpsgo else ""
    # Respect TMPDIR; otherwise prefer the harness's existing approved area.
    preferred = Path("/tmp/opencode")
    temp_root = None
    if "TMPDIR" not in os.environ and preferred.is_dir():
        temp_root = preferred
    with tempfile.TemporaryDirectory(prefix="mediatek-touch-boost-", dir=temp_root) as tmp:
        unit = Path(tmp) / "native.c"
        binary = Path(tmp) / "test"
        unit.write_text(fpsgo + '#include "mock.h"\n' + features + code +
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
        subprocess.run([str(binary)], env=env, check=True)
        if "tb_set_enable_locked" not in code:
            print("SKIP threaded batch checks: revision predates transactional parser", flush=True)
            return 0
        unit.write_text(fpsgo + '#define THREADED_TEST\n#include "mock.h"\n' + code +
                        '\n#include "thread_tests.h"\n')
        threaded_command = command + ["-pthread"]
        print("threaded configuration: ASan + UBSan required", flush=True)
        subprocess.run(threaded_command, check=True)
        subprocess.run([str(binary)], env=env, check=True)
        if not args.tsan:
            print("SKIP optional TSan: not requested (use --tsan)", flush=True)
            return 0
        probe = Path(tmp) / "tsan-probe.c"
        probe_binary = Path(tmp) / "tsan-probe"
        probe.write_text("int main(void) { return 0; }\n")
        result = subprocess.run(compiler + ["-fsanitize=thread", "-pthread",
                                str(probe), "-o", str(probe_binary)],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if result.returncode:
            print(result.stdout, flush=True)
            print("SKIP optional TSan: compiler/runtime unavailable", flush=True)
            return 0
        result = subprocess.run([str(probe_binary)], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True)
        if result.returncode:
            print(result.stdout, flush=True)
            print("SKIP optional TSan: runtime probe cannot run on this host", flush=True)
            return 0
        tsan_command = [flag.replace("-fsanitize=address,undefined", "-fsanitize=thread")
                        for flag in threaded_command]
        subprocess.run(tsan_command, check=True)
        env["TSAN_OPTIONS"] = "halt_on_error=1:exitcode=66"
        result = subprocess.run([str(binary)], env=env, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True)
        print(result.stdout, flush=True)
        if result.returncode and "FATAL: ThreadSanitizer: unexpected memory mapping" in result.stdout:
            print("SKIP optional TSan: runtime address-space mapping unsupported", flush=True)
            return 0
        if result.returncode:
            return result.returncode
        print("PASS optional TSan configuration suite", flush=True)
        return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, subprocess.CalledProcessError) as error:
        print("touch boost selftest:", error, file=sys.stderr)
        sys.exit(1)
