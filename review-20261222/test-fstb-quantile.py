#!/usr/bin/env python3
"""Extract real FSTB CPU/GPU percentile paths; host ASan/UBSan, mocked sort/lock."""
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
defines = '\n'.join(re.findall(r'^#define (?:FRAME_TIME_BUFFER_SIZE|JUMP_VOTE_MAX_I)\s+\d+.*$', header, re.M))
frame = re.search(r'struct FSTB_FRAME_INFO \{.*?^};', header, re.M | re.S)[0]


def function(name):
    return re.search(r'^[\w *]+\b' + name + r'\([^;]*?\)\n\{.*?^}', text, re.M | re.S)[0]


harness = r'''
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct hlist_node { void *next, **pprev; };
static int QUANTILE=50, fstb_lock, locked, locks;
#define mutex_lock(p) ((void)(p),assert(!locked),locked=1,locks++)
#define mutex_unlock(p) ((void)(p),assert(locked),locked=0)
#define fpsgo_systrace_c_fstb_man(...) ((void)0)
#define min(a,b) ((a)<(b)?(a):(b))
#define min_t(type,a,b) ((type)(a)<(type)(b)?(type)(a):(type)(b))
static void sort(void *p,size_t n,size_t size,int (*cmp)(const void *,const void *),void *swap) {
 (void)swap;qsort(p,n,size,cmp);
}
'''
harness += defines + '\n' + frame + '\n' + function('switch_percentile_frametime') + '\n' + function('cmplonglong') + '\n'
if 'static int fstb_frame_time_quantile(' in text:
    harness += function('fstb_frame_time_quantile') + '\n'
harness += function('get_cpu_frame_time') + '\n' + function('get_gpu_frame_time')
harness += r'''
int main(void) {
 static struct FSTB_FRAME_INFO f;
 unsigned checks=0;
 for(int n=1;n<=FRAME_TIME_BUFFER_SIZE;n++) {
  int begin=FRAME_TIME_BUFFER_SIZE-n;
  for(int q=0;q<=100;q++) {
   assert(!switch_percentile_frametime(q));
   for(int k=0;k<FRAME_TIME_BUFFER_SIZE;k++) {
    f.weighted_cpu_time[k]=f.weighted_gpu_time[k]=0;
    f.sorted_weighted_cpu_time[k]=f.sorted_weighted_gpu_time[k]=ULLONG_MAX;
   }
   for(int k=0;k<n;k++) f.weighted_cpu_time[begin+k]=f.weighted_gpu_time[begin+k]=(n-k)*1000ULL;
   f.weighted_cpu_time_begin=f.weighted_gpu_time_begin=begin;
   f.weighted_cpu_time_end=f.weighted_gpu_time_end=FRAME_TIME_BUFFER_SIZE;
   int rank=q*n/100;if(rank==n) rank=n-1;
   assert(get_cpu_frame_time(&f)==(rank+1)*1000);
   assert(get_gpu_frame_time(&f)==(rank+1)*1000);
   checks+=2;
  }
 }
 const unsigned long long values[]={0,1,INT_MAX,(unsigned long long)INT_MAX+1,LLONG_MAX,ULLONG_MAX};
 for(unsigned i=0;i<sizeof(values)/sizeof(values[0]);i++)
  for(unsigned j=0;j<sizeof(values)/sizeof(values[0]);j++) {
   int expected=(values[i]>values[j])-(values[i]<values[j]);
   assert(cmplonglong(&values[i],&values[j])==expected);
  }
 f.weighted_cpu_time_begin=f.weighted_gpu_time_begin=0;
 f.weighted_cpu_time_end=f.weighted_gpu_time_end=1;
 f.weighted_cpu_time[0]=f.weighted_gpu_time[0]=ULLONG_MAX;
 assert(!switch_percentile_frametime(100));
 assert(get_cpu_frame_time(&f)==INT_MAX && get_gpu_frame_time(&f)==INT_MAX);
 const int invalid[][2]={{0,0},{1,0},{-1,2},{0,FRAME_TIME_BUFFER_SIZE+1}};
 for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++) {
  f.weighted_cpu_time_begin=f.weighted_gpu_time_begin=invalid[i][0];
  f.weighted_cpu_time_end=f.weighted_gpu_time_end=invalid[i][1];
  assert(get_cpu_frame_time(&f)==-1 && get_gpu_frame_time(&f)==-1);
 }
 int saved=QUANTILE;locks=0;
 assert(switch_percentile_frametime(-1)==-EINVAL && switch_percentile_frametime(101)==-EINVAL);
 assert(QUANTILE==saved && !locked && !locks);
 assert(!switch_percentile_frametime(50) && locks==1 && !locked);
 printf("PASS: %u CPU/GPU sample/rank cases, 100%% boundary, unsigned ordering, saturation and invalid spans\n",checks);
}
'''
with tempfile.TemporaryDirectory(prefix='fstb-quantile-', dir=TEMP_ROOT) as tmp:
    source, binary = pathlib.Path(tmp) / 'test.c', pathlib.Path(tmp) / 'test'
    source.write_text(harness)
    subprocess.run([clang(), '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
