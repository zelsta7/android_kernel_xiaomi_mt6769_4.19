#!/usr/bin/env python3
"""Actual FSTB sample-window setter/store; lock/parser service doubles only."""
import pathlib
import re
import subprocess
import sys
import tempfile
from test_support import TEMP_ROOT, clang

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology/fstb/fstb.c'
text = (pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else SOURCE).read_text()
header = (SOURCE.parent / 'fstb_usedext.h').read_text()
size = re.search(r'^#define FRAME_TIME_BUFFER_SIZE\s+\d+.*$', header, re.M)[0]


def function(name):
    return re.search(r'^[\w *]+\b' + name + r'\([^;]*?\)\n\{.*?^}', text, re.M | re.S)[0]


harness = r'''
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
struct kobject {}; struct kobj_attribute {};
#define FPSGO_SYSFS_MAX_BUFF_SIZE 4096
#define PAGE_SIZE 4096
#define scnprintf snprintf
#define READ_ONCE(x) (x)
static int fstb_lock, locked, locks;
static long long FRAME_TIME_WINDOW_SIZE_US=1000000, ADJUST_INTERVAL_US=1000000;
#define mutex_lock(p) ((void)(p),assert(!locked),locked=1,locks++)
#define mutex_unlock(p) ((void)(p),assert(locked),locked=0)
static int kstrtoll(const char *s, unsigned int base, long long *value) {
 char *end;errno=0;long long n=strtoll(s,&end,base);
 if(end==s) return -EINVAL;
 if(errno==ERANGE) return -ERANGE;
 if(*end=='\n') end++;
 if(*end) return -EINVAL;
 *value=n;return 0;
}
static int kstrtoint(const char *s,unsigned int base,int *value) {
 long long n;int ret=kstrtoll(s,base,&n);if(ret) return ret;
 if(n<INT_MIN || n>INT_MAX) return -ERANGE;
 *value=n;return 0;
}
'''
harness += size + '\n' + function('switch_sample_window') + '\n'
harness += function('fstb_tune_window_size_store') + '\n' + function('fstb_tune_window_size_show')
harness += r'''
int main(void) {
 const long long max=1000000LL*FRAME_TIME_BUFFER_SIZE/120;
 const long long invalid[]={LLONG_MIN,-1,0,max+1,LLONG_MAX};
 for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++) {
  FRAME_TIME_WINDOW_SIZE_US=ADJUST_INTERVAL_US=1234;locks=0;
  assert(switch_sample_window(invalid[i])==-EINVAL);
  assert(FRAME_TIME_WINDOW_SIZE_US==1234 && ADJUST_INTERVAL_US==1234 && !locks && !locked);
 }
 const long long valid[]={1,1000,1000000,max};
 for(unsigned i=0;i<sizeof(valid)/sizeof(valid[0]);i++) {
  locks=0;assert(!switch_sample_window(valid[i]));
  assert(FRAME_TIME_WINDOW_SIZE_US==valid[i] && ADJUST_INTERVAL_US==valid[i] && locks==1 && !locked);
 }
 const char *bad[]={"0","-1","bad","10 junk","9999999999999999999999999999"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);i++) {
  FRAME_TIME_WINDOW_SIZE_US=ADJUST_INTERVAL_US=1234;
  assert(fstb_tune_window_size_store(NULL,NULL,bad[i],strlen(bad[i]))<0);
  assert(FRAME_TIME_WINDOW_SIZE_US==1234 && ADJUST_INTERVAL_US==1234);
 }
 assert(fstb_tune_window_size_store(NULL,NULL,"1000000\n",8)==8);
 assert(FRAME_TIME_WINDOW_SIZE_US==1000000 && ADJUST_INTERVAL_US==1000000);
 assert(fstb_tune_window_size_store(NULL,NULL,"",0)==-EINVAL);
 assert(fstb_tune_window_size_store(NULL,NULL,"1",4096)==-EINVAL);
 char output[4096];assert(fstb_tune_window_size_show(NULL,NULL,output)==8);
 assert(!strcmp(output,"1000000\n"));
 puts("PASS: zero/negative/oversized sample windows rejected, paired updates locked, sysfs errors propagated");
}
'''
with tempfile.TemporaryDirectory(prefix='fstb-window-', dir=TEMP_ROOT) as tmp:
    source, binary = pathlib.Path(tmp) / 'test.c', pathlib.Path(tmp) / 'test'
    source.write_text(harness)
    subprocess.run([clang(), '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
