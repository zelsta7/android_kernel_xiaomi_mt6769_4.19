#!/usr/bin/env python3
"""IR-only native CFI contracts and fail-closed checks against a preserved ELF."""
import hashlib
import importlib.util
import json
import pathlib
import re
import subprocess
import sys

sys.dont_write_bytecode = True
ROOT = pathlib.Path(__file__).resolve().parents[1]
HERE = ROOT / 'review-20261222'
OUT = HERE / 'static-followup/estimator-cfi'
LLVM = pathlib.Path('/home/adrish/toolchains/clang-r596125-extract/bin')
CHECKER = ROOT / 'scripts/fpsgo-check-estimator.py'
spec = importlib.util.spec_from_file_location('estimator_checker', CHECKER)
checker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checker)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def reject(call, message):
    try:
        call()
    except SystemExit as error:
        assert message in str(error), str(error)
    else:
        raise AssertionError('negative test was accepted: ' + message)


preserved = [HERE / 'estimator-codegen.o', ROOT / 'out-ksu/inputs/rock_xgf.o',
             ROOT / 'out-ksu/inputs/xgf_v3_ko_arm64_cfi.o', HERE / 'build-ksu.log']
before = {str(p.relative_to(ROOT)): sha(p) for p in preserved}
subprocess.run([sys.executable, str(HERE / 'probe-estimator-cfi.py')], cwd=ROOT, check=True)
original = (HERE / 'estimator-ir/input.0').read_text()
adapted = (HERE / 'estimator-ir/adapted.0').read_text()
native = (OUT / 'native-contract.ll').read_text()
checker.check_function_types(original, adapted, native)

# Metadata IDs have no ABI significance; mutation of any actual type does.
renumbered = re.sub(r'!(\d+)\b', lambda m: '!' + str(int(m[1]) + 20000), native)
checker.check_function_types(original, adapted, renumbered)
cases = ['matching native callback types', 'renumbered metadata accepted']
for name in checker.CALLBACKS:
    declaration = next(line for line in native.splitlines()
                       if line.startswith('declare ') and '@' + name + '(' in line)
    for index, ref in enumerate(re.findall(r'!type !(\d+)', declaration)):
        changed = native.replace(declaration, declaration.replace('!type !' + ref,
                                 '!type !99000')) + '\n!99000 = !{i64 0, i64 0}\n'
        reject(lambda: checker.check_function_types(original, adapted, changed),
               'native callback CFI type mismatch: ' + name)
        cases.append(name + ' type mutation ' + str(index) + ' rejected')
    missing = native.replace(declaration, '')
    reject(lambda: checker.check_function_types(original, adapted, missing),
           'native callback CFI type mismatch: ' + name)
    cases.append(name + ' missing declaration rejected')
reject(lambda: checker.check_function_types(original, adapted.replace('!type !384', '')),
       'defined-function CFI attachments changed')
cases.append('adapted definition losing type rejected')

# Each typed indirect call must retain native strict checking and its numeric ID.
contracts = dict(runtime='xgf_est_runtime', xgff='xgff_est_runtime',
                 target='fpsgo_xgf2ko_calculate_target_fps',
                 recycle='fpsgo_xgf2ko_do_recycle', prev='xgff_update_start_prev_index',
                 predict='xgf_ema2_predict', init='xgf_ema2_init')
for wrapper, name in contracts.items():
    body = re.search(r'^define [^\n]*@contract_call_' + wrapper + r'\(.*?^}',
                     native, re.M | re.S)[0]
    types = checker.function_types(native)[name]
    strict = next(re.search(r'!"(.*?)"', t)[1] for t in types
                  if '!"' in t and '.generalized' not in t)
    numeric = next(re.fullmatch(r'!\{i64 0, i64 (-?\d+)\}', t)[1] for t in types
                   if re.fullmatch(r'!\{i64 0, i64 (-?\d+)\}', t))
    assert 'metadata !"' + strict + '"' in body
    assert '@__cfi_slowpath(i64 ' + numeric + ',' in body
    cases.append(name + ' native indirect-call checks retained')

base = [sys.executable, str(CHECKER), '--input', str(preserved[2]),
        '--adapted', str(preserved[1]), '--native-contract-ir', str(OUT / 'native-contract.ll'),
        '--llvm-bin', str(LLVM)]
results = []
for mode in [['--metadata-only'], ['--codegen', str(preserved[0])],
             [], ['--metadata-only', '--codegen', str(preserved[0])]]:
    result = subprocess.run(base + mode, cwd=ROOT, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if mode == ['--metadata-only']:
        assert result.returncode == 0 and 'PASS (IR ONLY)' in result.stdout, result.stdout
        assert 'remain UNVERIFIED' in result.stdout
    elif mode[0:1] == ['--codegen']:
        assert result.returncode != 0 and 'absent from __cfi_check itself' in result.stdout, result.stdout
    else:
        assert result.returncode == 2 and 'choose --metadata-only OR --codegen' in result.stdout
    results.append(dict(command=base + mode, exit=result.returncode, output=result.stdout))
after = {str(p.relative_to(ROOT)): sha(p) for p in preserved}
assert before == after, 'preserved inputs/artifacts changed'
inspection = {}
for name, args in [('symbols', ['llvm-nm']), ('relocations', ['llvm-readelf', '-r']),
                   ('disassembly', ['llvm-objdump', '-d'])]:
    command = [str(LLVM / args[0]), *args[1:], str(preserved[0])]
    output = subprocess.check_output(command, text=True)
    (OUT / ('preserved-' + name + '.txt')).write_text(output)
    inspection[name] = dict(command=command, sha256=hashlib.sha256(output.encode()).hexdigest())
symbols = (OUT / 'preserved-symbols.txt').read_text()
assert 'fpsgo_estimator_init' not in symbols and ' U fpsgo_estimator_zalloc' in symbols
evidence = dict(scope='Native LLVM IR text only, parser mutation tests, and read-only inspection of preserved ELF; no objects/codegen/link/device',
                final_baseline_released=False, generated_checker_pass=False,
                cases=cases, results=results, preserved_sha256=after, inspection=inspection,
                source_sha256={str(p.relative_to(ROOT)): sha(p) for p in [
                    ROOT / 'out-ksu/.config',
                    ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology/fbt/include/xgf.h',
                    ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology/estimator/fpsgo_estimator.c',
                    *OUT.glob('release-*.cpp')]},
                checker_sha256=sha(CHECKER), native_ir_sha256=sha(OUT / 'native-contract.ll'))
(OUT / 'verification.json').write_text(json.dumps(evidence, indent=2) + '\n')
print(f'PASS: {len(cases)} IR/parser checks; metadata-only pass; preserved ELF still rejected; invalid modes rejected')
print('Generated checker, final link and runtime remain UNVERIFIED.')
