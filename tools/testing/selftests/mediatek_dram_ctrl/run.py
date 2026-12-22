#!/usr/bin/env python3
"""Run the whole production dram_ctrl.c against fault-injecting host services."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import resource
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
SOURCE = ROOT / 'drivers/misc/mediatek/performance/boost_ctrl/dram_ctrl/dram_ctrl.c'


def main():
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--cc', default='clang')
    parser.add_argument('--negative-controls', action='store_true')
    args = parser.parse_args()
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    original = SOURCE.read_text()
    # Only includes are replaced. All production functions, globals, structs,
    # fops and preprocessor branches remain in the compiled translation unit.
    production = re.sub(r'^#include[^\n]*$', '', original, flags=re.M)
    internal = (ROOT / 'drivers/misc/mediatek/performance/include/mtk_perfmgr_internal.h').read_text()
    macros = internal[internal.index('/* PROCFS */'):internal.index('#define MAX')]
    template = (HERE / 'host.c').read_text()
    variants = {
        'mt6768': ['MTK_K14_DRM_BOOST', 'MTK_QOS_SUPPORT', 'CONFIG_MACH_MT6768', 'CONFIG_MTK_DRAMC'],
        'lp5': ['MTK_K14_DRM_BOOST', 'MTK_QOS_SUPPORT', 'CONFIG_MEDIATEK_DRAMC'],
        'vcore': ['MTK_K14_DRM_BOOST', 'VCORE_DVFS_OPP_SUPPORT'],
        'dts_only': [],
    }
    results = []
    for name, defines in variants.items():
        text = template.replace('/* PROC_MACROS */', macros).replace('/* PRODUCTION_C */', production)
        generated = output / (name + '.c')
        generated.write_text(text)
        exe = output / name
        cmd = [args.cc, '-std=gnu11', '-g', '-O1', '-Wall', '-Wextra', '-Werror',
               '-Wno-unused-parameter', '-Wno-unused-function', '-Wno-unused-variable',
               '-Wno-sign-compare', '-pthread', '-fno-omit-frame-pointer',
               '-fsanitize=address,undefined'] + ['-D' + d for d in defines]
        subprocess.run(cmd + [str(generated), '-o', str(exe)], check=True)
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
        with (output / (name + '.log')).open('w') as log:
            subprocess.run([str(exe)], stdout=log, stderr=subprocess.STDOUT, env=env, check=True)
        print('PASS ASan/UBSan:', name)
        results.append({'variant': name, 'defines': defines, 'pass': True})
        if args.negative_controls and name == 'mt6768':
            mutations = {
                'ignored_fallback_error': ('ret = dram_ctrl_init_with_no_dts_support(parent);',
                                           'dram_ctrl_init_with_no_dts_support(parent); ret = 0;'),
                'leaked_device_request': ('mtk_pm_qos_remove_request(&dram_ctrl->ddr_request);', '(void)0;'),
                'uninitialized_fallback_request': ('mtk_pm_qos_add_request(&emi_request_lp5, MTK_PM_QOS_DDR_OPP,\n\t\t\tMTK_PM_QOS_DDR_OPP_DEFAULT_VALUE);', '(void)0;'),
            }
            for mutation, (old, new) in mutations.items():
                assert old in text
                negative = output / (mutation + '.c')
                negative.write_text(text.replace(old, new))
                binary = output / mutation
                subprocess.run(cmd + [str(negative), '-o', str(binary)], check=True)
                with (output / (mutation + '.log')).open('w') as log:
                    result = subprocess.run([str(binary)], stdout=log, stderr=subprocess.STDOUT, env=env)
                assert result.returncode != 0, 'negative control passed: ' + mutation
                print('PASS rejected regression:', mutation)
                results.append({'negative_control': mutation, 'rejected': True})
    assert hashlib.sha256(SOURCE.read_bytes()).hexdigest() == hashlib.sha256(original.encode()).hexdigest()
    (output / 'results.json').write_text(json.dumps({'source_sha256': hashlib.sha256(original.encode()).hexdigest(),
        'whole_production_C': True, 'sanitizers': ['address', 'undefined'], 'results': results}, indent=2) + '\n')


if __name__ == '__main__':
    main()
