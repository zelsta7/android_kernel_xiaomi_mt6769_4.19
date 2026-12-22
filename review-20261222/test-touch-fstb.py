#!/usr/bin/env python3
"""Extracted native activity predicate/input gate, both FPSGO configs; no build."""
import pathlib
import re
import subprocess
import tempfile
from test_support import TEMP_ROOT, clang as find_clang

ROOT = pathlib.Path(__file__).resolve().parents[1]
TOP = ROOT / 'drivers/misc/mediatek/performance'
touch = (TOP / 'touch_boost/touch_boost.c').read_text()
fstb = (TOP / 'fpsgo_v3_topology/fstb/fstb.c').read_text()


def function(text, name):
    return re.search(r'^[\w *]+\b' + name + r'\([^;]*?\)\n\{.*?^\}',
                     text, re.M | re.S).group()


common = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
typedef int64_t s64;
typedef int64_t ktime_t;
typedef s64 atomic64_t;
static atomic64_t last_update_ts;
#define atomic64_read(p) (*(p))
#define READ_ONCE(x) (x)
static int active_time=100000, time_to_last_touch=600000;
static ktime_t last_touch_time, now_ns;
static int clock_reads, queued, query_reads, held;
#define ktime_get() (clock_reads++, now_ns)
#define ktime_sub(a,b) ((a)-(b))
#define ktime_to_us(a) ((a)/1000)
#define ktime_to_ms(a) ((a)/1000000)
#define spin_lock_irqsave(l,f) do { (f)=0; assert(!held); held=1; } while(0)
#define spin_unlock_irqrestore(l,f) do { (void)(f); assert(held); held=0; } while(0)
#define TOUCH_DOWN 1
#define TOUCH_UP 0
#define EV_KEY 1
#define BTN_TOUCH 330
struct input_handle {};
static int enable=1, boost_down=1, boost_up=0;
static bool touch_pending;
static int touch_boost_work, wq;
static void *touch_wq=&wq;
#define queue_work(q,w) (queued++)
'''
predicate = function(fstb, 'fpsgo_fstb_is_active_at')
common += predicate + '\n'
# Instrument the call boundary without modifying either tested C function.
common += r'''
static int counted_activity(s64 now, s64 lookback) {
 query_reads++; return fpsgo_fstb_is_active_at(now,lookback);
}
#define fpsgo_fstb_is_active_at counted_activity
'''
common += '#ifdef CONFIG_MTK_FPSGO_V3\n' + function(touch, 'tb_fstb_suppresses_touch') + '\n#endif\n'
common += function(touch, 'touch_input_event') + '\n'
common += r'''
static void event(int value, s64 us) {
 now_ns=us*1000; touch_input_event(0,EV_KEY,BTN_TOUCH,value); assert(!held);
}
int main(void) {
 assert(!counted_activity(100,100000));
 last_update_ts=100;
 assert(counted_activity(100,1));
 assert(counted_activity(199,100));
 assert(!counted_activity(200,100));
 assert(!counted_activity(99,100));
 assert(!counted_activity(100,0));
 assert(!counted_activity(100,-1));
 last_update_ts=1000000; last_touch_time=0;
 clock_reads=query_reads=0;
 touch_input_event(0,0,BTN_TOUCH,1); touch_input_event(0,EV_KEY,0,1);
 event(2,1000000);
 assert(!clock_reads && !query_reads && !queued);
 enable=0; event(1,1000000);
 assert(!clock_reads && !query_reads && !queued);
 enable=1;
 event(1,1000000);
#ifdef CONFIG_MTK_FPSGO_V3
 assert(!queued && clock_reads==1 && query_reads==1);
 // Touch-up updates the time even with boost_up=0; active_time is render us.
 event(0,1050000); assert(last_touch_time==1050000000LL && !queued);
 event(1,1100000); assert(queued==1); // exact render lookback boundary
 last_update_ts=1200000;
 active_time=0; event(1,1200000); assert(queued==2);
 active_time=100000; time_to_last_touch=0;
 event(1,1200001); assert(queued==3);
 time_to_last_touch=100;
 last_touch_time=1000000LL*1000; last_update_ts=1100000;
 event(1,1100000); assert(queued==4); // exact last-touch ms boundary
 last_update_ts=1100001;
 event(1,1100001); assert(queued==4); // suppressed touch still advances timestamp
 assert(last_touch_time==1100001000LL);
 boost_up=1; event(0,1100002); assert(queued==4);
 event(0,1200002); assert(queued==5); // render expired; release selection unchanged
#else
 assert(queued==1 && !clock_reads && !query_reads);
 event(0,1000001); assert(queued==1);
 boost_up=1; event(0,1000002); assert(queued==2);
 assert(!clock_reads && !query_reads);
#endif
 puts("render activity boundary/units and touch gate checks passed");
}
'''
clang = find_clang()
with tempfile.TemporaryDirectory(dir=TEMP_ROOT, prefix='touch-fstb-') as tmp:
    for enabled in [False, True]:
        binary = pathlib.Path(tmp) / ('test-on' if enabled else 'test-off')
        subprocess.run([clang, '-x', 'c', '-', '-O1', '-o', str(binary),
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-Wall', '-Werror', '-Wno-unused-variable', '-Wno-unused-function',
                        *(['-DCONFIG_MTK_FPSGO_V3=1'] if enabled else [])],
                       input=common, text=True, check=True)
        subprocess.run([str(binary)], check=True)
        print('CONFIG_MTK_FPSGO_V3=' + ('y' if enabled else 'n'))
