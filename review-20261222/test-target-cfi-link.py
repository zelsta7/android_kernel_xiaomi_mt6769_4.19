#!/usr/bin/env python3
"""Authorized component-only target compilation/LTO; never runs a kernel target."""
import hashlib
import json
import pathlib
import shlex
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
HERE = ROOT / 'review-20261222'
LLVM = pathlib.Path('/home/adrish/toolchains/clang-r596125-extract/bin')
OUT = pathlib.Path(tempfile.mkdtemp(prefix='target-cfi-', dir=HERE))
records = []


def run(command, name, stdin=None):
    r = subprocess.run([str(s) for s in command], cwd=ROOT / 'out-ksu',
                       input=stdin, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    (OUT / (name + '.log')).write_text(r.stdout)
    records.append(dict(name=name, command=[str(s) for s in command], exit=r.returncode,
                        input=stdin, log=name + '.log', source_sha256={str(p): hashlib.sha256(p.read_bytes()).hexdigest()
                            for p in [pathlib.Path(str(s)) for s in command]
                            if p.is_absolute() and p.suffix in ('.c','.py') and p.is_file()}))
    (OUT / 'commands.json').write_text(json.dumps(dict(
        scope='Targeted native component compilation and relocatable LTO only; not a full kernel link or final baseline',
        final_baseline_received=False, records=records), indent=2) + '\n')
    print(name, r.returncode, r.stdout[-1500:] if r.returncode else '', flush=True)
    if r.returncode:
        raise SystemExit(r.returncode)


saved = json.loads((HERE / 'static-followup/syntax-only-with-parents.json').read_text())['results']
xgf = next(x for x in saved if x['unit'].endswith('/fbt/src/xgf.c'))
base = [x for x in xgf['command'][:-1] if x != '-fsyntax-only' and not x.startswith('-DKBUILD_')]
glue = ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology/estimator/fpsgo_estimator.c'
run([*base, '-DKBUILD_BASENAME="fpsgo_estimator"', '-DKBUILD_MODNAME="fpsgo_estimator"',
     '-c', glue, '-o', OUT / 'fpsgo_estimator.o'], 'compile-glue')
donor = ROOT / 'out-ksu/inputs/rock_xgf.o'
for name, objects in [('donor-only', [donor]), ('native-publication', [donor, OUT / 'fpsgo_estimator.o'])]:
    run([LLVM / 'ld.lld', '-r', '--lto-O2', '--thinlto-jobs=2', '--save-temps',
         *objects, '-o', OUT / (name + '.o')], 'link-' + name)
    run([LLVM / 'llvm-objdump', '-d', OUT / (name + '.o')], 'disassemble-' + name)
    run([LLVM / 'llvm-nm', OUT / (name + '.o')], 'symbols-' + name)
run(['python3', ROOT / 'scripts/fpsgo-check-estimator.py', '--input',
     ROOT / 'out-ksu/inputs/xgf_v3_ko_arm64_cfi.o', '--adapted', donor,
     '--codegen', OUT / 'native-publication.o', '--llvm-bin', LLVM,
     '--native-contract-ir', HERE / 'static-followup/estimator-cfi/native-contract.ll'], 'check-native-publication')
compiled = []
compiled_sources = set()
for result in saved:
    if 'input' in result:
        # The source is already present in the saved stdin compile command.
        command = [x for x in result['command'] if x != '-fsyntax-only']
        name = str(len(records)) + '-touch-disabled'
        run([*command, '-c', '-o', str(OUT / (name + '.o'))],
            'compile-' + name, stdin=result['input'])
        continue
    command = [x for x in result['command'][:-1] if x != '-fsyntax-only']
    unit = ROOT / result['unit']
    # Unique outputs also preserve both touch configurations if present.
    name = str(len(records)) + '-' + unit.stem
    run([*command, '-c', unit, '-o', OUT / (name + '.o')], 'compile-' + name)
    if '/fpsgo_v3_topology/' in str(unit) or '/perf_ioctl/' in str(unit):
        compiled.append(OUT / (name + '.o'))
        compiled_sources.add(unit.resolve())
top = ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology'
# Evaluate only selected Kbuild source lists/flags, not kernel build targets.
for directory in ['', 'base', 'composer', 'fbt', 'fstb']:
    program = f'''srctree := {ROOT}
include {ROOT}/out-ksu/.config
MTK_PLATFORM := mt6768
include {ROOT}/drivers/misc/mediatek/performance/Makefile
obj-y :=
include {top}/Makefile
'''
    if directory:
        program += f'obj-y :=\nccflags-y :=\ninclude {top}/{directory}/Makefile\n'
    program += 'audit:\n\t@echo $(obj-y)\n\t@echo $(subdir-ccflags-y) $(ccflags-y)\n'
    evaluated = subprocess.check_output(['make', '-s', '-f', '-', 'audit'],
                                        input=program, text=True, cwd=ROOT).splitlines()
    objects, flags = shlex.split(evaluated[0]), shlex.split(evaluated[1])
    for obj in objects:
        if not obj.endswith('.o'):
            continue
        unit = (top / directory / obj).with_suffix('.c').resolve()
        if unit in compiled_sources:
            continue
        assert unit.is_file(), unit
        name = str(len(records)) + '-' + unit.stem
        command = [*base, *flags, '-DKBUILD_BASENAME="' + unit.stem + '"',
                   '-DKBUILD_MODNAME="' + unit.stem + '"']
        run([*command, '-c', unit, '-o', OUT / (name + '.o')], 'compile-selected-' + name)
        compiled.append(OUT / (name + '.o'))
        compiled_sources.add(unit)
run([LLVM / 'llvm-nm', *compiled], 'selected-symbols-and-parameters')
run([LLVM / 'ld.lld', '-r', '--lto-O2', '--thinlto-jobs=2', '--save-temps',
     donor, OUT / 'fpsgo_estimator.o', *compiled, '-o', OUT / 'native-consumers.o'], 'link-native-consumers')
run(['python3', ROOT / 'scripts/fpsgo-check-estimator.py', '--input',
     ROOT / 'out-ksu/inputs/xgf_v3_ko_arm64_cfi.o', '--adapted', donor,
     '--codegen', OUT / 'native-consumers.o', '--llvm-bin', LLVM,
     '--native-contract-ir', HERE / 'static-followup/estimator-cfi/native-contract.ll'], 'check-native-consumers')
for name in ['native-publication', 'native-consumers']:
    run(['python3', HERE / 'test-cfi-target-dispatch.py', OUT / (name + '.o')],
        'dispatch-' + name)
(OUT / 'sha256.json').write_text(json.dumps({str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest()
    for p in [donor, glue, ROOT / 'out-ksu/.config', *OUT.glob('*.o')]}, indent=2) + '\n')
print('Evidence:', OUT)
