#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Extract current production sources without modifying the source tree."""

import argparse
import hashlib
from pathlib import Path
import re


def extract_function(source, name):
    # Mask comments/literals before counting braces, preserving source offsets.
    syntax = re.sub(
        r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
        lambda match: " " * len(match.group()), source)
    match = re.search(r"^(?:static )?int " + re.escape(name) + r"\(",
                      syntax, re.MULTILINE)
    if not match:
        raise ValueError("QoS function not found: " + name)
    brace = syntax.index("{", match.start())
    depth = 1
    end = brace + 1
    while end < len(syntax) and depth:
        depth += (syntax[end] == "{") - (syntax[end] == "}")
        end += 1
    if depth:
        raise ValueError("Unbalanced QoS function: " + name)
    return source[match.start():end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True,
                        help="directory for generated includes and hashes")
    args = parser.parse_args()
    here = Path(__file__).resolve().parent
    root = here.parents[3]
    out = args.output.resolve()
    if out == root or root in out.parents:
        parser.error("output must be outside the source checkout")
    names = ("driver.inc", "native_qos.inc", "source-sha256.txt")
    for name in names:
        path = out / name
        if path.exists() or path.is_symlink():
            parser.error("refusing to overwrite existing output: " + str(path))
    driver = root / "drivers/misc/mediatek/performance/powerhal_cpu_ctrl/powerhal_cpu_ctrl.c"
    qos = root / "kernel/power/qos.c"
    paths = [driver, qos] + [here / name for name in
                            ("extract.py", "harness.c", "run.sh", "Makefile", "README.md")]
    # Hash the exact bytes used for extraction, not a second source read.
    sources = {path: path.read_bytes() for path in paths}
    driver_text = sources[driver].decode("utf-8")
    qos_text = sources[qos].decode("utf-8")
    driver_text = re.sub(r"^[ \t]*#include[^\n]*(?:\n|$)", "", driver_text,
                         flags=re.MULTILINE)
    functions = [extract_function(qos_text, name) for name in
                 ("freq_qos_apply", "freq_qos_add_request",
                  "freq_qos_update_request", "freq_qos_remove_request")]
    manifest = "".join("{}  {}\n".format(hashlib.sha256(data).hexdigest(),
                                       path.relative_to(root).as_posix())
                       for path, data in sources.items())
    out.mkdir(parents=True, exist_ok=True)
    contents = (driver_text, "\n\n".join(functions) + "\n", manifest)
    for name, content in zip(names, contents):
        # Exclusive creation also protects against a file appearing after preflight.
        with (out / name).open("x", encoding="utf-8") as output:
            output.write(content)
    print("Extracted full driver (includes removed) and four unchanged native QoS functions")


if __name__ == "__main__":
    main()
