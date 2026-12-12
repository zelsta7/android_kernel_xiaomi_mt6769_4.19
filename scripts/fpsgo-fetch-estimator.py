#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Fetch the separately licensed, pinned Rock strict-CFI XGF input."""
import argparse
import hashlib
import http.client
import pathlib
import urllib.request

COMMIT = "15e1040231abfdfde496a188ba5faaef8e1ae5ff"
SOURCE = "fpsgo_cus/src/xgf_v3_ko_arm64_cfi.o"
SHA256 = "bdd036932fb255c63f224020413f78d015e0751887dba0e752334da0cefcd480"
GIT_BLOB = "3b934d84514d1cef8c583a3a9055fc1ad93e2a53"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=pathlib.Path)
    args = parser.parse_args()
    if args.output.exists():
        data = args.output.read_bytes()
    else:
        url = f"https://raw.githubusercontent.com/MiCode/MTK_kernel_modules/{COMMIT}/{SOURCE}"
        request = urllib.request.Request(url, headers={"User-Agent": "Selene-FPSGO-build"})
        for attempt in range(3):
            try:
                with urllib.request.urlopen(request, timeout=60) as response:
                    data = response.read(1024 * 1024)
                break
            except (OSError, http.client.IncompleteRead):
                if attempt == 2:
                    raise
    if len(data) != 271776 or hashlib.sha256(data).hexdigest() != SHA256:
        parser.error("input size or SHA256 does not match the pinned estimator")
    blob = b"blob " + str(len(data)).encode() + b"\0" + data
    if hashlib.sha1(blob).hexdigest() != GIT_BLOB:
        parser.error("input Git blob hash does not match")
    if not args.output.exists():
        args.output.parent.mkdir(parents=True, exist_ok=True)
        temporary = args.output.with_suffix(args.output.suffix + ".tmp")
        try:
            temporary.write_bytes(data)
            temporary.replace(args.output)
        finally:
            temporary.unlink(missing_ok=True)
    print(f"Verified {args.output}: {SHA256}")


if __name__ == "__main__":
    main()
