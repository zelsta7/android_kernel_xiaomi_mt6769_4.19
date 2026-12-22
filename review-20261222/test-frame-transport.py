#!/usr/bin/env python3
"""Execute extracted frame ioctl with explicit user-copy/callback test doubles."""
import pathlib
import re
import subprocess
import tempfile
from test_support import TEMP_ROOT, clang

ROOT = pathlib.Path(__file__).resolve().parents[1]
transport = ROOT / 'drivers/misc/mediatek/performance/perf_ioctl'
header = (transport / 'perf_ioctl.h').read_text()
source = (transport / 'perf_ioctl.c').read_text()
package = re.search(r'struct _FPSGO_PACKAGE \{.*?\n\};', header, re.S).group()
commands = '\n'.join(re.findall(r'^#define FPSGO_.*$', header, re.M))
callbacks = source[source.index('void (*fpsgo_notify_qudeq_fp)'):source.index('static long device_ioctl')]
body = re.search(r'static long device_ioctl\(.*?^\}', source, re.M | re.S).group()
harness = r'''
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
typedef uint32_t __u32;
typedef int32_t __s32;
typedef uint64_t __u64;
#define __user
#define PID_MAX_LIMIT 4194304
#define S64_MAX INT64_MAX
#define BUILD_BUG_ON(c) _Static_assert(!(c),#c)
struct file {};
static int from_fault,to_fault;
#define copy_from_user(d,s,n) (from_fault ? 1 : (memcpy(d,s,n),0))
#define copy_to_user(d,s,n) (to_fault ? 1 : (memcpy(d,s,n),0))
static long long now_us=1000000, last_render_us=999950, seen_lookback;
#define ktime_get() now_us
#define ktime_to_us(t) (t)
static int fpsgo_fstb_is_active_at(long long now,long long lookback) {
 seen_lookback=lookback; return lookback>0 && now-last_render_us<lookback;
}
static int wait_ret,wait_calls;
static int fpsgo_fstb_wait_active(void) { wait_calls++; return wait_ret; }
static int calls,seen_pid,seen_start,seen_queue;
static unsigned long long seen_id;
static void queue_cb(int q,unsigned int start,int pid,unsigned long long id) {
 calls++; seen_queue=q; seen_start=start; seen_pid=pid; seen_id=id;
}
static void fps_cb(int *pid,int *fps) { *pid=123; *fps=60; }
'''
harness += package + '\n' + commands + '\n' + callbacks + '\n' + body + '\n'
harness += r'''
int main(void) {
 struct _FPSGO_PACKAGE msg={.tid=123,.start=1,.identifier=0x123456789abcdef0ULL};
 unsigned long arg=(unsigned long)&msg;
 assert(FPSGO_GET_FSTB_ACTIVE==0x40286714U);
 assert(device_ioctl(0,FPSGO_QUEUE,arg)==-EAGAIN);
 fpsgo_notify_qudeq_fp=queue_cb;
 assert(!device_ioctl(0,FPSGO_QUEUE,arg));
 assert(calls==1 && seen_queue==1 && seen_start==1 && seen_pid==123 && seen_id==msg.identifier);
 msg.start=0; assert(!device_ioctl(0,FPSGO_DEQUEUE,arg));
 assert(calls==2 && !seen_queue && !seen_start);
 msg.start=2; assert(device_ioctl(0,FPSGO_QUEUE,arg)==-EINVAL && calls==2);
 msg.start=0; msg.tid=0; assert(device_ioctl(0,FPSGO_QUEUE,arg)==-EINVAL);
 assert(device_ioctl(0,FPSGO_GET_FPS,arg)==-EAGAIN);
 fpsgo_get_fps_fp=fps_cb; assert(!device_ioctl(0,FPSGO_GET_FPS,arg));
 assert(msg.tid==123 && msg.value1==60);
 msg.frame_time=100000; assert(!device_ioctl(0,FPSGO_GET_FSTB_ACTIVE,arg));
 assert(msg.tid==1 && seen_lookback==100000);
 msg.frame_time=50; assert(!device_ioctl(0,FPSGO_GET_FSTB_ACTIVE,arg) && !msg.tid);
 msg.frame_time=0; assert(!device_ioctl(0,FPSGO_GET_FSTB_ACTIVE,arg) && !msg.tid);
 msg.frame_time=UINT64_MAX; assert(device_ioctl(0,FPSGO_GET_FSTB_ACTIVE,arg)==-EINVAL);
 msg.frame_time=100000; from_fault=1;
 assert(device_ioctl(0,FPSGO_GET_FSTB_ACTIVE,arg)==-EFAULT); from_fault=0;
 to_fault=1; assert(device_ioctl(0,FPSGO_GET_FSTB_ACTIVE,arg)==-EFAULT); to_fault=0;
 assert(device_ioctl(0,FPSGO_TOUCH,arg)==-EOPNOTSUPP);
 assert(device_ioctl(0,FPSGO_GET_CMD,arg)==-EOPNOTSUPP);
 assert(device_ioctl(0,FPSGO_GBE_GET_CMD,arg)==-EOPNOTSUPP);
 assert(!device_ioctl(0,FPSGO_WAIT_FSTB_ACTIVE,arg) && wait_calls==1);
 wait_ret=-EINTR;
 assert(device_ioctl(0,FPSGO_WAIT_FSTB_ACTIVE,arg)==-EINTR && wait_calls==2);
 wait_ret=-EAGAIN;
 assert(device_ioctl(0,FPSGO_WAIT_FSTB_ACTIVE,arg)==-EAGAIN && wait_calls==3);
 assert(device_ioctl(0,_IOW('g',22,struct _FPSGO_PACKAGE),arg)==-ENOTTY);
 puts("extracted frame ioctl: callback/readback/error paths, activity-query and wait routing passed; SBE remains unsupported");
}
'''
with tempfile.TemporaryDirectory(dir=TEMP_ROOT, prefix='frame-ioctl-') as tmp:
    binary = pathlib.Path(tmp) / 'test'
    subprocess.run([clang(),
                    '-x', 'c', '-', '-o', str(binary), '-O1', '-Wall', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all'],
                   input=harness, text=True, check=True)
    subprocess.run([str(binary)], check=True)
