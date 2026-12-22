#!/usr/bin/env python3
"""Extracted render-edge wait with a pthread waitqueue double; not kernel tests."""
import pathlib
import re
import subprocess
import tempfile
from test_support import TEMP_ROOT, clang

ROOT = pathlib.Path(__file__).resolve().parents[1]
source = (ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology/fstb/fstb.c').read_text()
body = re.search(r'int fpsgo_fstb_wait_active\(void\)\n\{.*?^\}', source, re.M | re.S).group()
update = re.search(r'void fpsgo_comp2fstb_queue_time_update\(.*?^\}', source, re.M | re.S).group()
assert update.index('if (!fstb_enable)') < update.index('cur_time_us = ktime_to_us')
assert update.index('atomic64_inc(&activity_seq)') < update.rindex('mutex_unlock(&fstb_lock)')
assert update.rindex('mutex_unlock(&fstb_lock)') < update.index('wake_up_interruptible(&activity_queue)')
harness = r'''
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
typedef long long s64;
#define ERESTARTSYS 512
static atomic_llong activity_seq;
static atomic_int activity_ready;
#define atomic_read(p) atomic_load(p)
#define atomic64_read(p) atomic_load(p)
static struct {
 pthread_mutex_t lock;
 pthread_cond_t cond, observed;
 int waiters, interrupt;
} activity_queue = {PTHREAD_MUTEX_INITIALIZER,PTHREAD_COND_INITIALIZER,PTHREAD_COND_INITIALIZER};
static bool pre_wait_render;
#define wait_event_interruptible(q,condition) ({ \
 if(pre_wait_render) { pre_wait_render=false; atomic_fetch_add(&activity_seq,1); } \
 pthread_mutex_lock(&(q).lock); \
 (q).waiters++; pthread_cond_broadcast(&(q).observed); \
 while(!(condition) && !(q).interrupt) pthread_cond_wait(&(q).cond,&(q).lock); \
 int err=(q).interrupt; (q).waiters--; \
 pthread_mutex_unlock(&(q).lock); err; \
})
'''
harness += body + r'''
static void *waiter(void *output) {
 *(int *)output=fpsgo_fstb_wait_active(); return NULL;
}
static void await_waiters(int count) {
 pthread_mutex_lock(&activity_queue.lock);
 while(activity_queue.waiters!=count)
  pthread_cond_wait(&activity_queue.observed,&activity_queue.lock);
 pthread_mutex_unlock(&activity_queue.lock);
}
static void notify(int interrupt) {
 pthread_mutex_lock(&activity_queue.lock);
 activity_queue.interrupt=interrupt;
 pthread_cond_broadcast(&activity_queue.cond);
 pthread_mutex_unlock(&activity_queue.lock);
}
int main(void) {
 assert(fpsgo_fstb_wait_active()==-EAGAIN);
 atomic_store(&activity_ready,1);
 pre_wait_render=true;
 assert(!fpsgo_fstb_wait_active()); // render between snapshot and enrollment
 for(int i=0;i<100;i++) {
  pthread_t a,b; int ra=99,rb=99;
  assert(!pthread_create(&a,NULL,waiter,&ra));
  assert(!pthread_create(&b,NULL,waiter,&rb));
  await_waiters(2); // old render generations do not satisfy either new caller
  atomic_fetch_add(&activity_seq,1); notify(0);
  pthread_join(a,NULL); pthread_join(b,NULL); assert(!ra && !rb);
 }
 pthread_t t; int result=99;
 assert(!pthread_create(&t,NULL,waiter,&result)); await_waiters(1);
 notify(-ERESTARTSYS); pthread_join(t,NULL); assert(result==-ERESTARTSYS);
 notify(0);
 assert(!pthread_create(&t,NULL,waiter,&result)); await_waiters(1);
 atomic_store(&activity_ready,0); notify(0);
 pthread_join(t,NULL); assert(result==-ESHUTDOWN);
 assert(fpsgo_fstb_wait_active()==-EAGAIN);
 puts("FSTB extracted wait: 100 two-waiter render edges, enrollment race, interrupt, readiness and shutdown passed");
}
'''
with tempfile.TemporaryDirectory(dir=TEMP_ROOT, prefix='fstb-wait-') as tmp:
    binary = pathlib.Path(tmp) / 'test'
    subprocess.run([clang(),
                    '-x', 'c', '-', '-o', str(binary), '-O1', '-pthread',
                    '-Wall', '-Werror', '-Wno-missing-field-initializers',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all'],
                   input=harness, text=True, check=True)
    subprocess.run([str(binary)], check=True, timeout=30)
