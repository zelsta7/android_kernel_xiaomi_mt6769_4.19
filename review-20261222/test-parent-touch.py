#!/usr/bin/env python3
"""Run the committed parent's portable native-C suite against our current driver."""
import json
import pathlib
import subprocess
import sys
import tempfile
from test_support import TEMP_ROOT, clang, git_bytes

ROOT = pathlib.Path(__file__).resolve().parents[1]
COMMIT = 'e7a507a3af18c7915600cbf77197370850033227'
SUITE = 'tools/testing/selftests/mediatek_touch_boost'
with tempfile.TemporaryDirectory(dir=TEMP_ROOT, prefix='fpsgo-parent-touch-') as tmp:
    here = pathlib.Path(tmp) / SUITE
    here.mkdir(parents=True)
    for name in ['run.py', 'mock.h', 'tests.h']:
        data = git_bytes(ROOT, COMMIT, f'{SUITE}/{name}')
        (here / name).write_bytes(data)
    code = '''import importlib.util,pathlib,sys
spec=importlib.util.spec_from_file_location("pinned_parent_suite",pathlib.Path(sys.argv[1])/"run.py")
m=importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
m.ROOT=pathlib.Path(sys.argv[2])
sys.argv=[str(m.HERE/"run.py"),"--cc",sys.argv[3]]
raise SystemExit(m.main())
'''
    result = subprocess.run([sys.executable, '-c', code, str(here), str(ROOT), clang()], cwd=ROOT,
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    print(result.stdout, end='')
    output = ROOT / 'review-20261222/static-followup/parent-touch-tests.json'
    if output.exists() and json.loads(output.read_text())['exit']:
        previous = output.with_name('parent-touch-tests-initial-harness-failure.json')
        if not previous.exists():
            previous.write_text(output.read_text())
    output.write_text(json.dumps(dict(
        scope='Pinned committed parent suite executed against isolated working driver; FPSGO disabled in suite; mocked kernel APIs, not device testing',
        suite_commit=COMMIT, exit=result.returncode, output=result.stdout), indent=2) + '\n')
    raise SystemExit(result.returncode)
