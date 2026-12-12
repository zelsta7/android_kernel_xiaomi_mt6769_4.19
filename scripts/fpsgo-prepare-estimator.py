#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Verify and adapt the pinned Rock strict-CFI estimator with target LLVM."""
import argparse
import hashlib
import pathlib
import shlex
import shutil
import subprocess

PIN = "bdd036932fb255c63f224020413f78d015e0751887dba0e752334da0cefcd480"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=pathlib.Path)
    parser.add_argument("--output", required=True, type=pathlib.Path)
    parser.add_argument("--llvm-config", default="llvm-config")
    args = parser.parse_args()
    if hashlib.sha256(args.input.read_bytes()).hexdigest() != PIN:
        parser.error("input is not the pinned Rock strict-CFI bitcode")
    config = pathlib.Path(shutil.which(args.llvm_config) or args.llvm_config).resolve()

    def llvm(option):
        return subprocess.check_output([str(config), option], text=True).strip()

    bindir, libdir = pathlib.Path(llvm("--bindir")), pathlib.Path(llvm("--libdir"))
    source = pathlib.Path(__file__).with_name("fpsgo-adapt-estimator.cpp")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    adapter = args.output.parent / "fpsgo-adapt-estimator"
    if not adapter.exists() or adapter.stat().st_mtime < max(
        source.stat().st_mtime, config.stat().st_mtime,
        pathlib.Path(__file__).stat().st_mtime
    ):
        subprocess.run(
            [str(bindir / "clang++"), *shlex.split(llvm("--cxxflags")),
             "-O2", str(source), "-L" + str(libdir), "-lLLVM",
             "-Wl,-rpath," + str(libdir),
             "-Wl,-rpath," + str(libdir / "x86_64-unknown-linux-gnu"),
             "-o", str(adapter)], check=True
        )
    temporary = args.output.with_suffix(args.output.suffix + ".tmp")
    try:
        subprocess.run([str(adapter), str(args.input), str(temporary)], check=True)
        temporary.replace(args.output)
    finally:
        temporary.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
