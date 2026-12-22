"""Portable host-test tools; no compiler installation, device or kernel target."""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
TEMP_ROOT = pathlib.Path(os.environ.get('FPSGO_TEST_TMPDIR',
    '/tmp/opencode' if pathlib.Path('/tmp/opencode').is_dir() else tempfile.gettempdir()))
TEMP_ROOT.mkdir(parents=True,exist_ok=True)


def clang():
    """Host tests may use a compatible Clang; exact target proofs use r596125."""
    requested = os.environ.get('FPSGO_TEST_CLANG','clang')
    found = shutil.which(requested)
    if not found:
        raise SystemExit('Clang required: set FPSGO_TEST_CLANG or put clang on PATH')
    return found


def git_bytes(root,revision,path):
    result = subprocess.run(['git','show',revision+':'+path],cwd=root,
        stdout=subprocess.PIPE,stderr=subprocess.PIPE)
    if result.returncode:
        raise SystemExit('Required committed fixture missing: '+revision+':'+path+
            '\nUse a checkout with the documented FPSGO+parent history; no automatic fetch or fixture substitution.\n'+
            result.stderr.decode())
    return result.stdout
