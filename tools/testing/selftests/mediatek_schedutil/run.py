#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Extract current schedutil helpers and test them with native ASan/UBSan."""

import argparse
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
HELPERS = (
    'sugov_update_rate_limit_us_locked',
    'sugov_update_rate_limit_us', 'sugov_invalidate_freq_cache', 'sugov_should_update_freq',
    'sugov_up_down_rate_limit', 'sugov_update_next_freq',
    'sugov_ext_up_rate_limit_us_show', 'sugov_ext_up_rate_limit_us_store',
    'sugov_ext_down_rate_limit_us_show', 'sugov_ext_down_rate_limit_us_store',
    'up_rate_limit_us_show', 'down_rate_limit_us_show',
    'up_rate_limit_us_store', 'down_rate_limit_us_store',
    'sugov_resolve_freq', 'sugov_ext_release',
    'sugov_ext_reset_rate_limits', 'sugov_ext_register', 'sugov_ext_unregister',
)


def lexical_code(source):
    """Blank comments/strings while retaining offsets for brace matching."""
    pattern = r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\''
    return re.sub(pattern, lambda m: re.sub(r'[^\n]', ' ', m.group()),
                  source, flags=re.S)


def function(source, name):
    code = lexical_code(source)
    pattern = r'^(?:[A-Za-z_]\w*[ \t*]+)*' + re.escape(name) + r'\s*\('
    match = next((m for m in re.finditer(pattern, code, re.M)
                  if ';' not in code[m.end():code.index('{', m.end())]), None)
    if not match:
        raise AssertionError('function not found: ' + name)
    start = match.start()
    # Include a return type on the previous line, used by the shared callback.
    if code[start:].startswith(name + '('):
        previous = code.rfind('\n', 0, max(0, start - 1)) + 1
        if code[previous:start].strip() == 'static void':
            start = previous
    brace = code.index('{', match.end())
    assert ';' not in code[match.end():brace], 'unexpected prototype: ' + name
    depth = 1
    end = brace + 1
    while depth:
        depth += (code[end] == '{') - (code[end] == '}')
        end += 1
    return start, source[start:end] + '\n'


def source_evidence(source, output):
    bodies = {}
    report = []

    def record(path, name):
        contents = source if path == 'kernel/sched/cpufreq_schedutil.c' else (
            ROOT / path).read_text()
        start, body = function(contents, name)
        line = contents.count('\n', 0, start) + 1
        report.append('\n{}:{} {}\n'.format(path, line, name))
        report.extend('{}: {}\n'.format(i, text) for i, text in
                      enumerate(body.splitlines(), line))
        return body

    for name in HELPERS + ('sugov_update_single', 'sugov_update_shared',
                           'sugov_ext_register', 'sugov_ext_unregister',
                           'sugov_policy_alloc', 'sugov_init', 'sugov_exit'):
        bodies[name] = record('kernel/sched/cpufreq_schedutil.c', name)

    single = lexical_code(bodies['sugov_update_single'])
    assert single.count('raw_spin_lock(') == single.count('raw_spin_unlock(') == 1
    assert single.index('raw_spin_lock(') < single.index('sugov_should_update_freq(')
    assert single.index('sugov_deferred_update(') < single.index('raw_spin_unlock(')
    assert not re.search(r'\breturn\b', single), 'early exit must unlock'
    shared = bodies['sugov_update_shared']
    assert shared.index('raw_spin_lock(') < shared.index('sugov_should_update_freq(')
    assert shared.index('sugov_update_next_freq(') < shared.index('raw_spin_unlock(')
    assert 'mt_cpufreq_find_close_freq(cid, next_f)' not in shared
    assert shared.count('mt_cpufreq_set_by_wfi_load_cluster(') == 1
    for name in ('sugov_update_rate_limit_us', 'sugov_ext_reset_rate_limits',
                 'sugov_ext_up_rate_limit_us_show', 'sugov_ext_up_rate_limit_us_store',
                 'sugov_ext_down_rate_limit_us_show', 'sugov_ext_down_rate_limit_us_store'):
        body = bodies[name]
        assert 'raw_spin_lock_irqsave(' in body
        assert 'raw_spin_unlock_irqrestore(' in body
    for direction in ('up', 'down'):
        field = 'tunables->' + direction + '_rate_limit_us'
        assert 'READ_ONCE(sg_policy->' + field + ')' in bodies[
            'sugov_update_rate_limit_us_locked']
        assert 'READ_ONCE(sg_policy->' + field + ')' in bodies[
            'sugov_ext_' + direction + '_rate_limit_us_show']
        assert 'READ_ONCE(' + field + ')' in bodies[direction + '_rate_limit_us_show']
        assert 'WRITE_ONCE(' + field + ', rate_limit_us)' in bodies[
            direction + '_rate_limit_us_store']
    registration = bodies['sugov_ext_register']
    assert not re.search(r'ext_(?:up|down)_set\s*=', registration)
    assert 'kzalloc(' in bodies['sugov_policy_alloc']
    assert registration.count('sysfs_attr_init(') == 2
    assert registration.index('sysfs_remove_file(') < registration.index(
        'sugov_ext_reset_rate_limits(')
    commit = bodies['sugov_update_next_freq']
    assert commit.index('if (!next_freq)') < commit.index('need_freq_update = false')
    assert 'xchg(&sg_policy->limits_changed, false)' in bodies['sugov_should_update_freq']
    assert 'need_freq_update = false' not in function(source, 'get_next_freq')[1]
    plus = record('kernel/sched/cpufreq_schedutil_plus.c', 'get_next_freq')
    assert 'need_freq_update = false' not in plus
    assert 'sugov_resolve_freq(' in plus
    for name in ('sugov_start', 'sugov_stop'):
        record('kernel/sched/cpufreq_schedutil.c', name)
    start = function(source, 'sugov_start')[1]
    stop = function(source, 'sugov_stop')[1]
    assert start.index('sugov_invalidate_freq_cache(') < start.index('cpufreq_add_update_util_hook(')
    assert stop.index('synchronize_sched(') < stop.index('sugov_invalidate_freq_cache(')
    assert 'resolved_freq' not in function(source, 'sugov_resolve_freq')[1]
    assert 'sugov_invalidate_freq_cache(' in bodies['sugov_should_update_freq']
    removal = bodies['sugov_ext_unregister']
    assert removal.rindex('sysfs_remove_file(') < removal.index('ext->sg_policy = NULL')
    assert removal.index('ext->sg_policy = NULL') < removal.index('kobject_put(')
    exit_body = bodies['sugov_exit']
    assert exit_body.index('sugov_ext_unregister(') < exit_body.index('gov_attr_set_put(')
    assert exit_body.index('gov_attr_set_put(') < exit_body.index('sugov_policy_free(')

    attr_path = 'drivers/cpufreq/cpufreq_governor_attr_set.c'
    store = record(attr_path, 'governor_store')
    assert store.index('mutex_lock(') < store.index('gattr->store(')
    assert store.index('gattr->store(') < store.index('mutex_unlock(')
    for name in ('gov_attr_set_get', 'gov_attr_set_put'):
        body = record(attr_path, name)
        assert 'mutex_lock(&attr_set->update_lock)' in body
    sysfs = record('fs/sysfs/file.c', 'sysfs_remove_file_ns')
    assert 'kernfs_remove_by_name_ns(' in sysfs
    remove = record('fs/kernfs/dir.c', 'kernfs_remove_by_name_ns')
    assert '__kernfs_remove(' in remove
    remove = record('fs/kernfs/dir.c', '__kernfs_remove')
    assert 'kernfs_drain(' in remove
    drain = record('fs/kernfs/dir.c', 'kernfs_drain')
    assert 'wait_event(' in drain and 'KN_DEACTIVATED_BIAS' in drain
    active = record('fs/kernfs/dir.c', 'kernfs_get_active')
    assert 'atomic_inc_unless_negative(' in active

    report.insert(0, 'PASS: source-shape checks for callback/sysfs locking, base\n'
                  'access annotations, initialization, removal-before-free,\n'
                  'kernfs draining and retained resolved-OPP submission.\n'
                  'These are source assertions, not lockdep/KCSAN execution.\n')
    (output / 'source-evidence.txt').write_text(''.join(report))
    print(report[0], end='')


def run_suite(output, compiler, fpsgo=False):
    source = (ROOT / 'kernel/sched/cpufreq_schedutil.c').read_text()
    source_evidence(source, output)
    helpers = output / 'sugov_helpers.h'
    helpers.write_text('/* Extracted at test time; do not track this file. */\n' +
                       '\n'.join(function(source, name)[1] for name in HELPERS))
    driver = ROOT / 'drivers/misc/mediatek/base/power/cpufreq_v1/src/v2'
    (output / 'vendor_helpers.h').write_text(
        function((driver / 'mtk_cpufreq_main.c').read_text(), '_search_available_freq_idx')[1] +
        function((driver / 'mtk_cpufreq_api.c').read_text(), 'mt_cpufreq_find_close_freq')[1])
    (output / 'vendor_submit.h').write_text(function(
        (driver / 'mtk_cpufreq_api.c').read_text(), 'mt_cpufreq_set_by_wfi_load_cluster')[1])
    core = ROOT / 'include/linux/cpufreq.h'
    (output / 'core_helpers.h').write_text(''.join(function(core.read_text(), name)[1]
        for name in ('cpufreq_table_find_index_al', 'cpufreq_table_find_index_dl',
                     'cpufreq_table_find_index_l')) + function(
            (ROOT / 'drivers/cpufreq/cpufreq.c').read_text(), 'cpufreq_driver_resolve_freq')[1])
    base_command = shlex.split(compiler) + [
        '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
        '-Wno-unused-parameter', '-Wno-unused-function', '-UNDEBUG', '-fsanitize=address,undefined',
        '-fno-sanitize-recover=all', '-fno-omit-frame-pointer', '-pthread',
        '-I' + str(HERE), '-I' + str(output),
    ]
    env = os.environ.copy()
    env.setdefault('ASAN_OPTIONS', 'halt_on_error=1')
    env.setdefault('UBSAN_OPTIONS', 'halt_on_error=1:print_stacktrace=1')

    def native(name, filename, definitions):
        binary = output / name
        command = base_command + definitions + [str(HERE / filename), '-o', str(binary)]
        (output / (name + '-compile-command.txt')).write_text(
            ' '.join(shlex.quote(arg) for arg in command) + '\n')
        result = subprocess.run(command, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, universal_newlines=True)
        (output / (name + '-compile.log')).write_text(result.stdout)
        print(result.stdout, end='')
        if result.returncode:
            return result.returncode
        result = subprocess.run([str(binary)], env=env, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, universal_newlines=True,
                                timeout=90)
        (output / (name + '-asan-ubsan.log')).write_text(
            result.stdout + 'exit={}\n'.format(result.returncode))
        print(name + ': ' + result.stdout, end='')
        return result.returncode

    for sspm in (False, True):
        definitions = ['-DCONFIG_HYBRID_CPU_DVFS', '-DCONFIG_MACH_MT6768']
        if fpsgo:
            definitions += ['-DCONFIG_MTK_FPSGO_V3']
        if sspm:
            definitions += ['-DCONFIG_MTK_TINYSYS_SSPM_SUPPORT']
        suffix = '-sspm' if sspm else '-generic'
        ret = native('rates-lifecycle' + suffix, 'native_test.c', definitions)
        if ret:
            return ret
        for nonlinear in (False, True):
            freq_source = (ROOT / 'kernel/sched/cpufreq_schedutil_plus.c').read_text() if nonlinear else source
            notifier = ('#ifdef CONFIG_MTK_FPSGO_V3\n' + function(source, 'fpsgo_sugov_notify')[1] +
                        '#else\n' + re.search(r'^static inline void fpsgo_sugov_notify[^\n]*', source, re.M)[0] + '\n#endif\n')
            pipeline = notifier + '#ifndef CONFIG_MTK_TINYSYS_SSPM_SUPPORT\n' + ''.join(
                function(source, n)[1] for n in ('sugov_fast_switch', 'sugov_deferred_update')) + '#endif\n'
            pipeline += function(freq_source, 'get_next_freq')[1]
            pipeline += ''.join(function(source, n)[1] for n in (
                'sugov_update_single', 'sugov_next_freq_shared', 'sugov_update_shared',
                'sugov_work', 'sugov_start', 'sugov_stop'))
            (output / 'pipeline_helpers.h').write_text(pipeline)
            name = 'pipeline-' + ('nonlinear' if nonlinear else 'linear') + suffix
            (output / (name + '-helpers.h')).write_text(pipeline)
            ret = native(name, 'pipeline_test.c', definitions + (
                ['-DCONFIG_NONLINEAR_FREQ_CTL'] if nonlinear else []))
            if ret:
                return ret
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default=os.environ.get('HOSTCC', 'cc'),
                        help='native host compiler command (default: HOSTCC or cc)')
    parser.add_argument('--output', type=Path,
                        help='retain artifacts in a NEW directory outside the checkout')
    parser.add_argument('--fpsgo', action='store_true', help='also compile the native FPSGO rate/notification branches')
    args = parser.parse_args()
    if args.output:
        output = args.output.resolve()
        if output == ROOT or ROOT in output.parents:
            parser.error('--output must be outside the checkout')
        output.mkdir(parents=True, exist_ok=False)
        print('Artifacts: ' + str(output))
        return run_suite(output, args.cc, args.fpsgo)
    preferred = Path('/tmp/opencode')
    parent = str(preferred) if preferred.is_dir() else None
    with tempfile.TemporaryDirectory(prefix='mediatek-schedutil-', dir=parent) as temp:
        print('Temporary artifacts (removed after run): ' + temp)
        return run_suite(Path(temp), args.cc, args.fpsgo)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (AssertionError, OSError, ValueError, subprocess.TimeoutExpired) as error:
        print('FAIL: ' + str(error), file=sys.stderr)
        sys.exit(1)
