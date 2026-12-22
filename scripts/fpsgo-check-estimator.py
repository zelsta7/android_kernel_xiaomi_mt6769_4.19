#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Check adapted XGF CFI/SCS metadata and its generated ARM64 instructions."""
import argparse
import hashlib
import pathlib
import re
import subprocess
import tempfile

PIN = "bdd036932fb255c63f224020413f78d015e0751887dba0e752334da0cefcd480"
CALLBACKS = (
    "xgf_est_runtime", "fpsgo_xgf2ko_calculate_target_fps",
    "fpsgo_xgf2ko_do_recycle", "xgff_est_runtime",
    "xgff_update_start_prev_index", "xgf_ema2_predict", "xgf_ema2_init",
)


def require(condition, message):
    if not condition:
        raise SystemExit("FPSGO verification failed: " + message)


def function_types(text, definitions_only=False):
    """Resolve function type attachments, independently of metadata numbering."""
    nodes = dict(re.findall(r"^!(\d+) = (.*)$", text, re.M))
    result = {}
    for line in text.splitlines():
        if not line.startswith("define " if definitions_only else ("define ", "declare ")):
            continue
        name = re.search(r"@([\w.]+)\(", line)
        require(name is not None, "unrecognized function declaration")
        refs = re.findall(r"!type !(\d+)", line)
        require(all(ref in nodes for ref in refs), "missing function type node")
        result[name[1]] = tuple(sorted(nodes[ref] for ref in refs))
    return result


def check_function_types(original, adapted, native=None):
    before = function_types(original, definitions_only=True)
    after = function_types(adapted, definitions_only=True)
    require(before == after, "defined-function CFI attachments changed")
    require(all(name in after and len(after[name]) == 3 for name in CALLBACKS),
            "seven estimator callbacks need strict/generalized/numeric types")
    if native is not None:
        expected = function_types(native)
        for name in CALLBACKS:
            require(expected.get(name) == after[name],
                    "native callback CFI type mismatch: " + name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=pathlib.Path)
    parser.add_argument("--adapted", required=True, type=pathlib.Path)
    parser.add_argument("--codegen", type=pathlib.Path)
    parser.add_argument("--metadata-only", action="store_true",
                        help="IR-only verification; never reports codegen/link readiness")
    parser.add_argument("--native-contract-ir", type=pathlib.Path,
                        help="target Clang IR using the native xgf.h callback types")
    parser.add_argument("--llvm-bin", required=True, type=pathlib.Path)
    args = parser.parse_args()
    if args.metadata_only == (args.codegen is not None):
        parser.error("choose --metadata-only OR --codegen")
    require(hashlib.sha256(args.input.read_bytes()).hexdigest() == PIN,
            "input is not the pinned Rock estimator")

    with tempfile.TemporaryDirectory(prefix=".fpsgo-check-", dir=args.adapted.parent) as temp:
        temp = pathlib.Path(temp)
        for name, source in (("input", args.input), ("adapted", args.adapted)):
            subprocess.run([str(args.llvm_bin / "llvm-dis"), str(source),
                            "-o", str(temp / name)], check=True)
            require((temp / (name + ".0")).exists() and
                    (temp / (name + ".1")).exists(), "both split-LTO modules are required")

        def cfi_metadata(name):
            text = (temp / (name + ".1")).read_text()
            nodes = dict(re.findall(r"^!(\d+) = (.*)$", text, re.M))
            roots = dict(re.findall(r"^!([A-Za-z_][\w.]*) = (.*)$", text, re.M))

            def expand(value, seen=()):
                def reference(match):
                    key = match.group(1)
                    require(key not in seen and key in nodes,
                            "cyclic or missing metadata node")
                    return expand(nodes[key], (*seen, key))
                return re.sub(r"!(\d+)\b", reference, value)

            # Removing the donor's large Code Model flag is intentional in
            # BOTH split modules. LLVM renumbers metadata after that removal;
            # compare the resolved graph, not its incidental numeric IDs.
            flags = roots.get("llvm.module.flags", "")
            refs = re.findall(r"!(\d+)\b", flags)
            code_model = [key for key in refs if '"Code Model"' in nodes[key]]
            if name == "input":
                require(len(code_model) == 1 and
                        nodes[code_model[0]] == '!{i32 1, !"Code Model", i32 4}',
                        "unexpected donor Code Model flag")
                refs.remove(code_model[0])
            else:
                require(not code_model, "donor Code Model flag remains")
            roots["llvm.module.flags"] = "!{" + ", ".join("!" + key for key in refs) + "}"
            return {key: expand(value) for key, value in roots.items()}

        require(cfi_metadata("input") == cfi_metadata("adapted"),
                "second-module metadata changed beyond Code Model removal")
        ir = (temp / "adapted.0").read_text()
        check_function_types((temp / "input.0").read_text(), ir,
                             args.native_contract_ir.read_text()
                             if args.native_contract_ir else None)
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

    if args.metadata_only:
        native = "; seven native callback CFI contracts match" if args.native_contract_ir else ""
        print(f"PASS (IR ONLY): {definitions} protected definitions, preserved CFI metadata{native}. "
              "Generated checker, final link and runtime remain UNVERIFIED.")
        return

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
    checker = re.search(r"<__cfi_check>:\n(.*?)(?=\n[0-9a-f]+ <|\nDisassembly of section|\Z)",
                        asm, re.S)
    require(checker is not None and all(part in checker[1] for part in
            ("#0xd071", "#0x2ac7", "#0xea4b", "#0x1c8e")),
            "expected estimator CFI type is absent from __cfi_check itself; "
            "a standalone noncanonical object without address takers is insufficient evidence")
    print(f"PASS: {definitions} protected definitions, preserved CFI metadata, "
          f"{len(uses)} SCS-only x18 accesses, no FP/SIMD registers, native allocations")


if __name__ == "__main__":
    main()
