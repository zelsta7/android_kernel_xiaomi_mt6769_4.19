#!/usr/bin/env python3
"""Native controller transaction ordering, with explicit service doubles only."""
import hashlib
import json
import pathlib
import re
import subprocess
import tempfile
from test_support import clang

ROOT = pathlib.Path(__file__).resolve().parents[1]
HERE = ROOT / 'review-20261222'
SOURCE = ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology/fpsgo_main.c'
function = re.search(r'^static void fpsgo_notifier_wq_cb_enable\([^;]*?\)\n\{.*?^}',
                     SOURCE.read_text(), re.M | re.S)[0]
program = r'''
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#define FPSGO_FREE 2
#define FPSGO_LOGI(...) ((void)0)
#define pr_err(...) ((void)0)
#define CONFIG_MTK_FPSGO_SYSLIMITER 1
static int notify_lock, locked, fpsgo_enable, fpsgo_force_onoff;
static int trace[10], trace_count, provider_ret, fbt, fstb, clears;
#define mutex_lock(p) (assert(!locked),locked++)
#define mutex_unlock(p) (assert(locked==1),locked--)
static int fpsgo_ctrl2xgf_switch_xgf(int e) { assert(locked); trace[trace_count++]=10+e; return provider_ret; }
static void fpsgo_ctrl2fbt_switch_fbt(int e) { assert(locked); trace[trace_count++]=20+e; fbt=e; }
static void fpsgo_ctrl2fstb_switch_fstb(int e) { assert(locked); trace[trace_count++]=30+e; fstb=e; }
static void fpsgo_clear(void) { assert(locked); assert(!fpsgo_enable && !fbt && !fstb); trace[trace_count++]=40; clears++; }
static void syslimiter_update_fpsgo_state(int e) { assert(!locked); trace[trace_count++]=50+e; }
'''
program += function
program += r'''
int main(void) {
 int errors[]={0,-ENODEV,-ENOMEM,-EIO}; unsigned checks=0;
 for(int enabled=0;enabled<=1;enabled++)
  for(int request=0;request<=1;request++)
   for(int force=0;force<=2;force++)
    for(unsigned err=0;err<4;err++) {
     fpsgo_enable=fbt=fstb=enabled; fpsgo_force_onoff=force;
     provider_ret=errors[err]; trace_count=clears=locked=0; memset(trace,0,sizeof(trace));
     fpsgo_notifier_wq_cb_enable(request);
     assert(!locked);
     if(request==enabled || (force!=FPSGO_FREE && request!=force)) {
      assert(!trace_count && fpsgo_enable==enabled && fbt==enabled && fstb==enabled);
     } else if(provider_ret) {
      assert(trace_count==1 && trace[0]==10+request && fpsgo_enable==enabled && fbt==enabled && fstb==enabled);
     } else {
      assert(trace[0]==10+request && trace[1]==20+request && trace[2]==30+request);
      assert(fpsgo_enable==request && fbt==request && fstb==request);
      if(request) assert(trace_count==4 && trace[3]==51 && !clears);
      else assert(trace_count==5 && trace[3]==40 && trace[4]==50 && clears==1);
     }
     checks++;
    }
 printf("%u controller transition/order checks passed; actual provider/resource release/runtime synchronization not modeled\n",checks);
}
'''
out = pathlib.Path(tempfile.mkdtemp(prefix='controller-lifecycle-', dir=HERE))
(out / 'test.c').write_text(program)
command = [clang(), '-O1', '-g',
           '-fsanitize=address,undefined', '-fno-sanitize-recover=all', str(out / 'test.c'), '-o', str(out / 'test')]
subprocess.run(command, check=True)
r = subprocess.run([str(out / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
(out / 'result.json').write_text(json.dumps(dict(command=command, exit=r.returncode,
    output=r.stdout, source_sha256=hashlib.sha256(SOURCE.read_bytes()).hexdigest()), indent=2)+'\n')
print(r.stdout,end='')
raise SystemExit(r.returncode)
