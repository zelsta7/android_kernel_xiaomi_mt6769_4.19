#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Compile unchanged perfmgr/topology init bodies against fault-injection mocks."""

import hashlib
import os
from pathlib import Path
import shlex
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
SOURCES = (
    "drivers/misc/mediatek/performance/boost_ctrl/topo_ctrl/topo_ctrl.c",
    "drivers/misc/mediatek/performance/boost_ctrl/boostctrl_main.c",
    "drivers/misc/mediatek/performance/perfmgr_main.c",
)


def main():
    parts = ['#include "mock.h"\n']
    for relative in SOURCES:
        data = (ROOT / relative).read_bytes()
        print(hashlib.sha256(data).hexdigest(), relative, flush=True)
        # Keep native declarations and function bodies; only replace includes.
        parts.append('\n'.join(line for line in data.decode().splitlines()
                               if not line.startswith('#include')) + '\n')
    parts.append('#include "tests.h"\n')
    with tempfile.TemporaryDirectory(prefix='perfmgr-init-', dir='/tmp/opencode') as temp:
        source = Path(temp) / 'native.c'
        binary = Path(temp) / 'native-test'
        source.write_text(''.join(parts))
        command = shlex.split(os.environ.get('HOSTCC', 'clang')) + [
            '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
            '-Wno-unused-parameter', '-Wno-unused-function',
            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
            '-fno-omit-frame-pointer', '-UNDEBUG', '-I' + str(HERE),
            str(source), '-o', str(binary),
        ]
        subprocess.run(command, check=True)
        env = os.environ.copy()
        env['ASAN_OPTIONS'] = 'detect_leaks=1:halt_on_error=1'
        env['UBSAN_OPTIONS'] = 'halt_on_error=1:print_stacktrace=1'
        subprocess.run([str(binary)], check=True, env=env)


if __name__ == '__main__':
    main()
