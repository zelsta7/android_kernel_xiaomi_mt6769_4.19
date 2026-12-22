#!/usr/bin/env python3
"""Targeted parser/type checks; never invoke kernel make targets or emit objects."""
import json
import pathlib
import shlex
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / 'review-20261222/static-followup'
CLANG = '/home/adrish/toolchains/clang-r596125-extract/bin/clang'
TOP = 'drivers/misc/mediatek/performance/fpsgo_v3_topology'
saved = ROOT / 'out-ksu/kernel/sched/.cpufreq_schedutil.o.cmd'
args = shlex.split(saved.read_text().splitlines()[0].split(':=', 1)[1])
assert args[:2] == ['ccache', 'clang']
base = []
it = iter(args[2:])
for arg in it:
    if arg == '-o':
        next(it)
    elif arg == '-c' or arg.startswith(('-Wp,-MD,', '-DKBUILD_')) or arg.endswith('.c'):
        continue
    else:
        base.append(arg)
assert not any(x in base for x in ['-o', '-c', '-S', '-emit-llvm'])

units = {
    'kernel/sched/cpufreq_schedutil.c': None,
    TOP + '/fpsgo_main.c': '',
    TOP + '/base/src/fpsgo_sysfs.c': 'base',
    TOP + '/fbt/src/fbt_cpu.c': 'fbt',
    TOP + '/fbt/src/xgf.c': 'fbt',
    TOP + '/fbt/platform/mt6768/fbt_cpu_platform.c': 'fbt',
    TOP + '/fstb/fstb.c': 'fstb',
    'drivers/misc/mediatek/performance/touch_boost/touch_boost.c': 'touch_boost',
    'drivers/misc/mediatek/performance/perf_ioctl/perf_ioctl.c': 'perf_ioctl',
}
results = []
for unit, directory in units.items():
    flags = []
    if directory is not None:
        program = f'''srctree := {ROOT}
include {ROOT}/out-ksu/.config
MTK_PLATFORM := mt6768
include {ROOT}/drivers/misc/mediatek/performance/Makefile
include {ROOT}/{TOP}/Makefile
'''
        if directory:
            parent = 'drivers/misc/mediatek/performance' if directory in ['touch_boost', 'perf_ioctl'] else TOP
            program += f'ccflags-y :=\ninclude {ROOT}/{parent}/{directory}/Makefile\n'
        program += '.PHONY: audit_flags\naudit_flags:\n\t@echo $(subdir-ccflags-y) $(ccflags-y)\n'
        flags = shlex.split(subprocess.check_output(
            ['make', '-s', '-f', '-', 'audit_flags'], input=program, text=True, cwd=ROOT))
    name = pathlib.Path(unit).stem
    cmd = [CLANG, *base, *flags, '-DKBUILD_BASENAME="' + name + '"',
           '-DKBUILD_MODNAME="' + name + '"', '-fsyntax-only', str(ROOT / unit)]
    result = subprocess.run(cmd, cwd=ROOT / 'out-ksu', text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    results.append(dict(unit=unit, command=cmd, exit=result.returncode, diagnostics=result.stdout))
    print(('PASS' if not result.returncode else 'FAIL'), unit)
    if result.stdout:
        print(result.stdout)
    if directory == 'touch_boost':
        off_cmd = [*cmd[:-1], '-x', 'c', '-']
        off_source = '#undef CONFIG_MTK_FPSGO_V3\n#include "' + str(ROOT / unit) + '"\n'
        off = subprocess.run(off_cmd, cwd=ROOT / 'out-ksu', input=off_source,
                             text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        results.append(dict(unit=unit + ' (FPSGO disabled)', command=off_cmd,
                            input=off_source, exit=off.returncode, diagnostics=off.stdout))
        print(('PASS' if not off.returncode else 'FAIL'), unit, '(FPSGO disabled)')
        if off.stdout:
            print(off.stdout)
(OUT / 'syntax-only-with-parents.json').write_text(json.dumps(dict(
    scope='Parser/type checks with saved scheduler global flags plus evaluated per-directory flags; '
          'no objects, code generation, full kernel targets, linking, or compiled-backend proof',
    results=results), indent=2) + '\n')
raise SystemExit(any(x['exit'] for x in results))
