#!/usr/bin/env python3
"""Host arithmetic and cross-target layout checks, not device tests."""
import pathlib
import re
import subprocess
import tempfile
from test_support import TEMP_ROOT, clang as find_clang

root = pathlib.Path(__file__).resolve().parents[1]
clang = find_clang()
header = (root / 'drivers/misc/mediatek/performance/perf_ioctl/perf_ioctl.h').read_text()
package = re.search(r'struct _FPSGO_PACKAGE \{.*?\n\};', header, re.S).group()
layout = '''typedef unsigned int __u32; typedef int __s32;
typedef unsigned long long __u64;
''' + package + '''
_Static_assert(sizeof(struct _FPSGO_PACKAGE) == 40, "package size");
_Static_assert(__builtin_offsetof(struct _FPSGO_PACKAGE, identifier) == 32, "identifier");
_Static_assert(__builtin_offsetof(struct _FPSGO_PACKAGE, bufID) == 8, "bufID");
_Static_assert(__builtin_offsetof(struct _FPSGO_PACKAGE, queue_SF) == 24, "queue_SF");
'''
for target in ['aarch64-linux-gnu', 'armv7a-linux-gnueabi']:
    subprocess.run([clang, '-target', target, '-std=c11', '-fsyntax-only', '-x', 'c', '-'],
                   input=layout, text=True, check=True)
    print(target, '40-byte ioctl package layout passed')

source = (root / 'kernel/sched/cpufreq_schedutil.c').read_text()
function = re.search(r'static void sugov_update_rate_limit_us_locked\(.*?\n\}', source, re.S).group()
harness = '''#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
typedef int64_t s64;
#define CONFIG_MTK_FPSGO_V3 1
#define READ_ONCE(x) (x)
#define NSEC_PER_USEC 1000LL
#define min(a,b) ((a) < (b) ? (a) : (b))
#define min_t(t,a,b) min((t)(a),(t)(b))
static int fpsgo_up_rate_ns, fpsgo_down_rate_ns;
struct sugov_tunables { unsigned int up_rate_limit_us, down_rate_limit_us; };
struct sugov_policy {
 struct sugov_tunables *tunables;
 unsigned int ext_up_rate_limit_us, ext_down_rate_limit_us;
 bool ext_up_set, ext_down_set;
 s64 up_rate_delay_ns, down_rate_delay_ns, min_rate_limit_ns;
};
''' + function + '''
int main(void) {
 const unsigned int values[] = {0, 1, 1000, 4000, 4294967295U};
 const int votes[] = {-1, 0, 1, 4000000, 2147483647};
 struct sugov_tunables t;
 struct sugov_policy p = {.tunables = &t};
 for (unsigned int a=0; a<5; a++) for (unsigned int b=0; b<5; b++)
 for (unsigned int ext=0; ext<4; ext++) for (unsigned int v=0; v<5; v++) {
  t.up_rate_limit_us=values[a]; t.down_rate_limit_us=values[b];
  p.ext_up_set=ext&1; p.ext_down_set=ext&2;
  p.ext_up_rate_limit_us=values[b]; p.ext_down_rate_limit_us=values[a];
  s64 up=(s64)(p.ext_up_set?values[b]:values[a])*1000;
  s64 down=(s64)(p.ext_down_set?values[a]:values[b])*1000;
  fpsgo_up_rate_ns=fpsgo_down_rate_ns=votes[v];
  sugov_update_rate_limit_us_locked(&p);
  assert(p.up_rate_delay_ns==(votes[v]<0?up:min(up,votes[v])));
  assert(p.down_rate_delay_ns==(votes[v]<0?down:min(down,votes[v])));
  assert(p.min_rate_limit_ns==min(p.up_rate_delay_ns,p.down_rate_delay_ns));
  fpsgo_up_rate_ns=fpsgo_down_rate_ns=-1;
  sugov_update_rate_limit_us_locked(&p);
  assert(p.up_rate_delay_ns==up && p.down_rate_delay_ns==down);
 }
 return 0;
}
'''
with tempfile.TemporaryDirectory(dir=TEMP_ROOT, prefix='fpsgo-interfaces-') as tmp:
    binary = pathlib.Path(tmp) / 'rates'
    subprocess.run([clang, '-Wall', '-Werror', '-x', 'c', '-', '-o', str(binary)],
                   input=harness, text=True, check=True)
    subprocess.run([str(binary)], check=True)
print('500 schedutil rate combinations plus vote withdrawals passed against extracted helper')
