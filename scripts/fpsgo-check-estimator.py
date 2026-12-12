#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Check adapted XGF CFI/SCS metadata and its generated ARM64 instructions."""
import argparse
import pathlib
import re
import subprocess
import tempfile


def require(condition, message):
    if not condition:
        raise SystemExit("FPSGO verification failed: " + message)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=pathlib.Path)
    parser.add_argument("--adapted", required=True, type=pathlib.Path)
    parser.add_argument("--codegen", required=True, type=pathlib.Path)
    parser.add_argument("--llvm-bin", required=True, type=pathlib.Path)
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix=".fpsgo-check-", dir=args.codegen.parent) as temp:
        temp = pathlib.Path(temp)
        for name, source in (("input", args.input), ("adapted", args.adapted)):
            subprocess.run([str(args.llvm_bin / "llvm-dis"), str(source),
                            "-o", str(temp / name)], check=True)
            require((temp / (name + ".0")).exists() and
                    (temp / (name + ".1")).exists(), "both split-LTO modules are required")

        def cfi_metadata(name):
            return [line for line in (temp / (name + ".1")).read_text().splitlines()
                    if line.startswith("!")]

        require(cfi_metadata("input") == cfi_metadata("adapted"),
                "second-module CFI metadata or module flags changed")
        ir = (temp / "adapted.0").read_text()
        require("@fpsgo_estimator_zalloc" in ir, "native allocator is absent")
        require("@kmalloc_caches" not in ir and "@kmem_cache_alloc_trace" not in ir,
                "donor slab allocator references remain")
        attributes = dict(re.findall(r"^attributes #(\d+) = \{ (.*) \}$", ir, re.M))
        definitions = 0
        for line in ir.splitlines():
            if not line.startswith("define "):
                continue
            attr = re.search(r" #(\d+)", line)
            require(attr is not None, "function has no target attributes: " + line)
            value = attributes[attr.group(1)]
            require(all(flag in value for flag in
                        ("shadowcallstack", "+reserve-x18", "-fp-armv8", "-neon")),
                    "function lacks target protections: " + line)
            definitions += 1
        require(definitions == 16, "unexpected estimator function inventory")

    asm = subprocess.check_output(
        [str(args.llvm_bin / "llvm-objdump"), "-d", str(args.codegen)], text=True)
    instructions = [re.sub(r"^\s+[0-9a-f]+:\s+[0-9a-f]{8}\s+", "", line)
                    for line in asm.splitlines()
                    if re.match(r"\s+[0-9a-f]+:\s+[0-9a-f]{8}\s", line)]
    require(bool(instructions), "no ARM64 instructions found")
    uses = [line for line in instructions if re.search(r"\b[wx]18\b", line)]
    scs_access = r"\b(?:str\s+x30, \[x18\], #0x8|ldr\s+x30, \[x18, #-0x8\]!)\s*$"
    require(bool(uses) and all(re.search(scs_access, line) for line in uses),
            "x18 is used outside SCS push/pop instructions")
    require(not any(re.search(r"\b(?:[qvsdhb]\d+|fpcr|fpsr)\b", line)
                    for line in instructions), "FP/SIMD register use")
    require("<__cfi_check>:" in asm and all(part in asm for part in
            ("#0xd071", "#0x2ac7", "#0xea4b", "#0x1c8e")),
            "expected estimator CFI type is absent from the generated checker")
    print(f"PASS: {definitions} protected definitions, preserved CFI metadata, "
          f"{len(uses)} SCS-only x18 accesses, no FP/SIMD registers, native allocations")


if __name__ == "__main__":
    main()
