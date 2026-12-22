#!/usr/bin/env python3
"""Compile changed production C functions with fault-injecting host shims.

No kernel build or device access. Generated C and executables stay in --output.
"""
import argparse
from pathlib import Path
import re
import resource
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
BASE = 'drivers/misc/mediatek/base/power/'

def source(path):
    return (ROOT / path).read_text()

def function(text, name):
    m = re.search(r'^[\w \t*]+\b' + re.escape(name) + r'\([^;]*?\)\s*\{', text, re.M)
    if not m:
        raise RuntimeError('missing function ' + name)
    start, pos, depth = m.start(), m.end(), 1
    while depth:
        if text[pos] == '{':
            depth += 1
        elif text[pos] == '}':
            depth -= 1
        pos += 1
    return text[start:pos] + '\n'

def main():
    p = argparse.ArgumentParser(__doc__)
    p.add_argument('--output', required=True, type=Path)
    p.add_argument('--cc', default='clang')
    p.add_argument('--sanitize', default='address,undefined')
    p.add_argument('--negative-controls', action='store_true',
                   help='also require deliberately regressed production C to fail')
    p.add_argument('--cmdq-only', action='store_true',
                   help='run only non-EXT/EXT CMDQ and backend-gate tests')
    a = p.parse_args()
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    a.output = a.output.resolve()
    a.output.mkdir(parents=True, exist_ok=True)
    helper = source('drivers/soc/mediatek/mtk-cmdq-helper.c')
    vcu = source('drivers/media/platform/mtk-vcu/mtk_vcu.c')
    mailbox = source('drivers/mailbox/mtk-cmdq-mailbox.c')
    # Mailbox early exits use production statements, ending at successful
    # allocation. Hardware/MMIO execution beyond that boundary is not mocked.
    early = function(mailbox, 'cmdq_task_exec')
    early = early[:early.index('\n#if IS_ENABLED(CONFIG_MMPROFILE)')] + '\n kfree(task);\n}\n'
    # Threaded submit's actual VCU ownership/cleanup block, not a model.
    start = vcu.index('\tatomic_inc(&vcu->gce_info[gce_idx].flush_pending);')
    end = vcu.index('\n\ttime_check_end', start)
    submit = 'static int submit_vcu(struct mtk_vcu *vcu, struct cmdq_pkt *pkt_ptr) {\n' + \
        'struct mtk_vcu *vcu_ptr = vcu; int gce_idx=0, gce_order=0, ret;\n' + \
        vcu[start:end] + '\nreturn ret;\n}\n'
    structure = re.search(r'struct cmdq_flush_item \{.*?\n\};', helper, re.S)[0]
    cmdq_c = structure + '\n' + function(mailbox, 'cmdq_task_callback') + early + '\n'.join(function(helper, n) for n in [
        'cmdq_pkt_flush_async_impl', 'cmdq_pkt_flush_async', 'cmdq_pkt_flush_q_cb_work',
        'cmdq_pkt_flush_q_cb', 'cmdq_pkt_flush_threaded']) + submit
    ppm_c = '\n'.join(function(source(BASE + 'ppm_v3/src/mtk_ppm_main.c'), n)
        for n in ['ppm_remove_qos_request', 'ppm_init_qos_request']) + \
        ''.join(function(source(BASE + 'ppm_v3/src/mtk_ppm_api.c'), n) for n in
                ['mt_ppm_register_client', 'mt_ppm_unregister_client'])
    cm = source(BASE + 'cm_mgr_v1/mtk_cm_mgr.c')
    cm_c = function(cm, 'cm_mgr_parse_command') + function(cm, 'dbg_cm_mgr_do_write')
    # Generate declarations only for globals and no-op side-effect functions
    # referenced by the actual common dispatcher, across all conditional arms.
    dispatch = function(cm, 'dbg_cm_mgr_do_write')
    variables = sorted(set(re.findall(r'^\s*([a-zA-Z_]\w*)\s*=\s*(?:val_1|!!val_1);', dispatch, re.M)))
    excluded = {'cm_mgr_enable', 'cm_mgr_opp_enable', 'cm_mgr_perf_force_enable'}
    cm_decl = 'static u32 ' + ', '.join(v for v in variables if v not in excluded) + ';\n'
    cm_decl += '\n'.join('static void ' + n + '(u32 v) {(void)v;}' for n in sorted(set(
        re.findall(r'^\s*(cm_mgr_\w+)\((?:val_1|!!val_1)\);', dispatch, re.M)))
        if n not in {'cm_mgr_set_dram_level', 'cm_mgr_perf_set_status',
                     'cm_mgr_perf_set_force_status', 'cm_mgr_user_mode_set'}) + '\n'
    variants = [('cmdq', 'cmdq', cmdq_c), ('ppm', 'ppm', ppm_c)]
    ext_c = structure + '\n' + ''.join(function(helper, n) for n in
        ['cmdq_pkt_flush_q_wait_work', 'cmdq_pkt_flush_threaded'])
    variants.append(('cmdq_ext', 'cmdq_ext', ext_c))
    cpu = source(BASE + 'cpufreq_v1/src/v2/mtk_cpufreq_main.c')
    interface = source(BASE + 'cpufreq_v1/src/v2/mtk_cpufreq_interface.c')
    cpu_c = ppm_c + function(source(BASE + 'cpufreq_v1/src/mach/mt6768/mtk_cpufreq_platform.c'),
                             'mt_cpufreq_regulator_map')
    cpu_c += ''.join(function(interface, n) for n in ['cpufreq_procfs_exit', 'cpufreq_procfs_init'])
    cpu_c += ''.join(function(cpu, n) for n in ['_mt_cpufreq_tbl_init',
                        '_mt_cpufreq_pdrv_probe', '_mt_cpufreq_pdrv_remove'])
    variants.append(('cpu', 'cpu', cpu_c))
    variants.append(('cpu_noproc', 'cpu', '#define TEST_NO_PROC\n' + cpu_c))
    hotplug_c = ppm_c + function(source(BASE + 'cpuhotplug/mtk_cpuhp_ppm.c'), 'ppm_notifier') + \
        function(source(BASE + 'cpuhotplug/mtk_cpuhp_core.c'), 'cpuhp_init')
    variants.append(('hotplug', 'hotplug', hotplug_c))
    variants.append(('hotplug_nopm', 'hotplug', '#define TEST_NO_PM\n' + hotplug_c))
    for chip in ['weak', 'mt6877', 'mt6885', 'mt6893']:
        platform = ('static int dbg_cm_mgr_platform_write(int n, const char *s, u32 a, u32 b) {return -EINVAL;}\n'
            if chip == 'weak' else function(source(BASE + f'cm_mgr_v1/{chip}/mtk_cm_mgr_platform.c'),
                                            'dbg_cm_mgr_platform_write'))
        variants.append(('cm_' + chip, 'cm', ('#define HAS_PLATFORM\n' if chip != 'weak' else '') +
                         platform + cm_decl + cm_c))
    if a.cmdq_only:
        variants = [v for v in variants if v[0] in {'cmdq', 'cmdq_ext'}]
    for name, kind, production in variants:
        template = (HERE / (kind + '_test.c')).read_text()
        if kind in {'cmdq', 'cmdq_ext'}:
            backend = (HERE / 'cmdq_backend_shim.h').read_text().replace(
                '/* BACKEND_HELPER_C */', function(mailbox, 'cmdq_mbox_is_native'))
            template = template.replace('/* BACKEND_SHIMS */', backend)
        if kind in {'cpu', 'hotplug'}:
            template = template.replace('/* PPM_SHIMS */',
                (HERE / 'ppm_test.c').read_text().split('/* PRODUCTION_C */')[0])
        generated = a.output / (name + '_test.c')
        generated.write_text(template.replace('/* PRODUCTION_C */', production))
        exe = a.output / (name + '_test')
        cmd = [a.cc, '-std=gnu11', '-g', '-O1', '-Wall', '-Wextra',
               '-Wno-unused-function', '-Wno-unused-variable', '-Wno-unused-parameter',
               '-Wno-unused-but-set-variable', '-Wno-sign-compare',
               '-pthread', '-fno-omit-frame-pointer']
        if a.sanitize:
            cmd += ['-fsanitize=' + a.sanitize]
        subprocess.run(cmd + [str(generated), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True, cwd=a.output)
        if a.negative_controls and name in {'cmdq', 'cmdq_ext'}:
            gate = ('\tif (!client || !cmdq_mbox_is_native(client->chan))\n'
                    '\t\treturn -EOPNOTSUPP;\n')
            assert generated.read_text().count(gate) == 1
            mutant = generated.read_text().replace(gate, '')
            negative = a.output / (name + '_backend_gate_negative.c')
            negative.write_text(mutant)
            negative_exe = a.output / (name + '_backend_gate_negative')
            subprocess.run(cmd + [str(negative), '-o', str(negative_exe)], check=True)
            with (a.output / (name + '_backend_gate_negative.log')).open('w') as log:
                failed = subprocess.run([str(negative_exe)], cwd=a.output,
                                        stdout=log, stderr=subprocess.STDOUT)
            assert failed.returncode, 'missing backend gate unexpectedly passed: ' + name
            print('PASS missing-backend-gate negative control rejected:', name)
        if a.negative_controls and name in {'cmdq', 'ppm', 'cm_weak', 'cpu'}:
            if name == 'cmdq':
                old = subprocess.check_output(['git', 'show',
                    '3bbdfcd6c:drivers/soc/mediatek/mtk-cmdq-helper.c'], cwd=ROOT, text=True)
                mutant = generated.read_text().replace(function(helper, 'cmdq_pkt_flush_q_cb'),
                                                       function(old, 'cmdq_pkt_flush_q_cb'))
            elif name == 'ppm':
                mutant = generated.read_text().replace('fail:\n\tppm_remove_qos_request();', 'fail:\n')
            elif name == 'cpu':
                mutant = generated.read_text().replace(
                    'mt_ppm_unregister_client(PPM_CLIENT_DVFS, &ppm_limit_callback);',
                    '/* regressed: unregister with PPM references still held */')
            else:
                mutant = generated.read_text().replace('} else if (n != 2) {\n\t\treturn -EINVAL;',
                                                       '} else if (n != 2) {\n\t\treturn n;')
            assert mutant != generated.read_text()
            negative = a.output / (name + '_negative.c')
            negative.write_text(mutant)
            negative_exe = a.output / (name + '_negative')
            subprocess.run(cmd + [str(negative), '-o', str(negative_exe)], check=True)
            with (a.output / (name + '_negative.log')).open('w') as log:
                failed = subprocess.run([str(negative_exe)], cwd=a.output,
                                        stdout=log, stderr=subprocess.STDOUT)
            assert failed.returncode, 'negative control unexpectedly passed: ' + name
            print('PASS negative control rejected:', name)
    # Structural invariants outside the host execution boundary.
    assert '#if IS_ENABLED(CONFIG_MTK_CMDQ_MBOX_EXT)\n\tif (err >= 0 && !pkt->task_alloc)' in helper
    assert 'cmdq_task_callback(pkt, -EINVAL);' in early
    assert 'cmdq_task_callback(pkt, -ENOMEM);' in early
    assert 'vcu_gce_flush_callback(failed);' in submit
    for chip in ['mt6877', 'mt6885', 'mt6893']:
        platform = source(BASE + f'cm_mgr_v1/{chip}/mtk_cm_mgr_platform.c')
        assert 'int dbg_cm_mgr_platform_write(' in platform
        assert 'if (len != 3 || val_1 >= CM_MGR_EMI_OPP)' in platform
    print('PASS source ownership/API/platform-dispatch checks')

if __name__ == '__main__':
    main()
