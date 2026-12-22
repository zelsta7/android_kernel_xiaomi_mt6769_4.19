#!/usr/bin/env python3
"""Record scoped existing tests only; no full kernel build/link or device access."""
import concurrent.futures
import argparse
import hashlib
import json
import pathlib
import shutil
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
HERE = pathlib.Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--with-local-native-context',action='store_true',
                    help='also require local prepared out-ksu/IR/preserved regression artifacts; not a clean-checkout test')
args = parser.parse_args()
print('Scope: extracted host tests; '+('local native-context checks requested' if args.with_local_native_context else 'native-context checks NOT RUN'),flush=True)
ARCHIVE = HERE / 'followup-runs' / str(time.time_ns())
ARCHIVE.mkdir(parents=True)
(HERE / 'static-followup').mkdir(exist_ok=True)
# Keep previous fixed-name reports before tests refresh their current aliases.
paths = [HERE / 'static-followup' / name for name in [
    'targeted-suite-current.json', 'syntax-only-with-parents.json', 'parent-touch-tests.json']]
paths += list((HERE / 'static-followup/estimator-cfi').glob('native-contract.*'))
paths += [HERE / 'static-followup/estimator-cfi' / name for name in [
    'native-contract-command.json', 'verification.json', 'preserved-symbols.txt',
    'preserved-relocations.txt', 'preserved-disassembly.txt']]
for path in paths:
    if path.is_file():
        target = ARCHIVE / 'previous' / path.relative_to(HERE)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, target)
tests = ['test-interfaces.py', 'test-static-followup.py', 'test-touch-fstb.py',
         'test-frame-transport.py', 'test-fstb-wait.py', 'test-parent-touch.py',
          'test-canonical-tuning.py', 'test-controller-lifecycle.py']
if args.with_local_native_context:
    tests.append('test-syntax-only.py')


def run(name):
    result = subprocess.run([sys.executable, str(HERE / name)], cwd=ROOT,
                            text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=180)
    return dict(test=name, sha256=hashlib.sha256((HERE / name).read_bytes()).hexdigest(),
                exit=result.returncode, output=result.stdout)


with concurrent.futures.ThreadPoolExecutor(max_workers=len(tests)) as executor:
    results = list(executor.map(run, tests))
# The IR probe consumes the syntax check's saved native compile command.
if args.with_local_native_context and next(x for x in results if x['test'] == 'test-syntax-only.py')['exit'] == 0:
    results.append(run('test-estimator-metadata.py'))
elif args.with_local_native_context:
    results.append(dict(test='test-estimator-metadata.py', exit=1,
                        output='SKIPPED: native syntax-command prerequisite failed\n'))
for result in results:
    print(('PASS' if not result['exit'] else 'FAIL'), result['test'])
    print(result['output'], end='')
evidence = dict(scope='Extracted host tests'+(' and local-context syntax/IR checks' if args.with_local_native_context else ' only; native-context checks NOT RUN')+'; no kernel objects/link, no device or runtime performance proof',
                head=subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
                final_baseline_released=False, results=results, archive=str(ARCHIVE),
                native_context_requested=args.with_local_native_context,
                tests_not_run=[] if args.with_local_native_context else ['test-syntax-only.py','test-estimator-metadata.py','test-target-cfi-link.py','test-cfi-target-dispatch.py'])
(ARCHIVE / 'results.json').write_text(json.dumps(evidence, indent=2) + '\n')
(HERE / 'static-followup/targeted-suite-current.json').write_text(json.dumps(evidence, indent=2) + '\n')
raise SystemExit(any(x['exit'] for x in results))
