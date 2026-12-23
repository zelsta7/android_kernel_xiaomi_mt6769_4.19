#!/usr/bin/env python3
"""Extracted FSTB disable/parser tests; service doubles, not kernel concurrency."""
import pathlib
import re
import subprocess
import sys
import tempfile
from test_support import TEMP_ROOT, clang

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology/fstb/fstb.c'
text = pathlib.Path(sys.argv[1]).read_text() if len(sys.argv) > 1 else SOURCE.read_text()


def function(name):
    return re.search(r'^[\w *]+\b' + name + r'\([^;]*?\)\n\{.*?^}',
                     text, re.M | re.S)[0]


worker = function('fstb_fps_stats')
prefix = worker[:worker.index('\n\tif (gbe_fstb2gbe_poll_fp)')]
switch = function('fpsgo_ctrl2fstb_switch_fstb')
assert 'last_update_ts' not in switch and 'activity_seq' not in switch
assert 'wake_up' not in switch, 'disable must not synthesize a render edge'
assert 'fstb_lock' not in function('mt_fstb'), 'timer cancel lock assumption'
assert 'cancel_work_sync' not in switch, 'worker also takes fstb_lock'

harness = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define GFP_ATOMIC 0
#define FPSGO_SYSFS_MAX_BUFF_SIZE 4096
#define scnprintf snprintf
#define fpsgo_systrace_c_fstb(...) ((void)0)
#define mtk_fstb_dprintk_always(...) ((void)0)
typedef long ssize_t;
struct kobject {}; struct kobj_attribute {};
struct work_struct { int x; };
struct hlist_node { int x; };
struct FSTB_FRAME_INFO { int hlist; };
static struct work_struct fps_stats_work;
static struct FSTB_FRAME_INFO frame;
static int records, fstb_lock, locked, wq=1, timer, notifications, frees;
static int fstb_enable, fstb_active, fstb_active_dbncd, fstb_idle_cnt;
static int fstb_fps_klog_on, dfps_ceiling=60, max_fps_limit=60, dfps, sysfps, worker_runs, queued;
static int fstb_frame_infos, polls;
#define mutex_lock(p) ((void)(p), assert(!locked), locked=1)
#define mutex_unlock(p) ((void)(p), assert(locked), locked=0)
#define hlist_for_each_entry_safe(it, t, head, field) \
 for ((void)(t),(void)(head),it=records ? &frame : NULL; it; it=NULL)
#define hlist_del(p) ((void)(p),records=0)
#define vfree(p) ((void)(p),frees++)
#define kfree(p) ((void)(p),frees++)
#define kmalloc(size,flags) ((void)(size),(void)(flags),&fps_stats_work)
#define INIT_WORK(p,fn) ((void)(p),(void)(fn))
static void disable_fstb_timer(void) { assert(locked); timer=0; }
static void fpsgo_fstb2eara_notify_fps_active(int v) { assert(locked); notifications=v; }
static void syslimiter_update_dfrc_fps(int v) { assert(locked); sysfps=v; }
static void dram_ctl_update_dfrc_fps(int v) { assert(locked); dfps=v; }
#define POB_FPSGO_QTSK_DELALL 1
static void pob_fpsgo_qtsk_update(int op, void *p) { (void)op;(void)p;assert(locked);polls++; }
static void fstb_fps_stats(struct work_struct *work);
static void queue_work(int q, struct work_struct *p) { (void)q;(void)p;queued++; }
'''
harness += switch + '\n' + function('fstb_debug_store') + '\n'
harness += prefix + '\n worker_runs++; mutex_unlock(&fstb_lock);\n}\n'
harness += r'''
int main(void) {
 for(int active=0; active<=1; active++) {
  fstb_enable=1; fstb_active=active; fstb_active_dbncd=1; fstb_idle_cnt=7;
  records=3;timer=1;notifications=1;frees=polls=worker_runs=0;
  assert(!fpsgo_ctrl2fstb_switch_fstb(0));
  assert(!locked && !fstb_enable && !fstb_active && !fstb_active_dbncd);
  assert(!fstb_idle_cnt && !timer && !notifications && !records && polls==1);
  assert(dfps==60);
#ifdef CONFIG_MTK_FPSGO_SYSLIMITER
  assert(sysfps==-1);
#endif
  fstb_fps_stats(&fps_stats_work);
  assert(!worker_runs && !locked && !fstb_idle_cnt && polls==1);
  struct work_struct old_enable_work;
  fstb_fps_stats(&old_enable_work);
  assert(!worker_runs && !locked && frees==2);
  assert(!fpsgo_ctrl2fstb_switch_fstb(0) && polls==1);
  assert(!fpsgo_ctrl2fstb_switch_fstb(1) && queued==active+1);
  fstb_fps_stats(&fps_stats_work);
  assert(worker_runs==1 && !locked);
 }
 for(int log=0; log<=1; log++) {
  fstb_enable=1; fstb_fps_klog_on=log;
  assert(fstb_debug_store(NULL,NULL,"1",1)==1);
  assert(fstb_fps_klog_on==log);
  fstb_debug_store(NULL,NULL,"bad",3);assert(fstb_fps_klog_on==log);
  fstb_debug_store(NULL,NULL,"1 2",3);assert(fstb_fps_klog_on==log);
  fstb_debug_store(NULL,NULL,"1 0",3);assert(!fstb_fps_klog_on);
  fstb_debug_store(NULL,NULL,"1 1",3);assert(fstb_fps_klog_on==1);
 }
 puts("PASS: disable clears current state/timer/EARA, stale work is inert, re-enable works; optional log preserved");
}
'''
with tempfile.TemporaryDirectory(prefix='fstb-disable-', dir=TEMP_ROOT) as tmp:
    source, binary = pathlib.Path(tmp) / 'test.c', pathlib.Path(tmp) / 'test'
    source.write_text(harness)
    for flags in ([], ['-DCONFIG_MTK_FPSGO_SYSLIMITER']):
        subprocess.run([clang(), '-O1', '-g', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', *flags, str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
