#!/usr/bin/env python3
"""Extracted-function unit checks only; no kernel build/link or device access."""
import pathlib
import re
import subprocess
import tempfile
from test_support import TEMP_ROOT, clang, git_bytes

ROOT = pathlib.Path(__file__).resolve().parents[1]
FBT = 'drivers/misc/mediatek/performance/fpsgo_v3_topology/fbt/src/fbt_cpu.c'
FSTB = ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology/fstb/fstb.c'
CLANG = clang()
source = (ROOT / FBT).read_text()
# Pin the pre-fix allocation implementation: HEAD changes after publication.
REFERENCE_COMMIT = '61301e0c449d1b297928e07582aa3b922897756b'
old = git_bytes(ROOT, REFERENCE_COMMIT, FBT).decode()


def function(text, name):
    return re.search(r'^[\w *]+\b' + name + r'\([^;]*?\)\n\{.*?^\}',
                     text, re.M | re.S).group()


common = r'''
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <stdbool.h>
typedef long ssize_t;
#define NR_CPUS 8
#define NR_FREQ_CPU 16
#define GFP_KERNEL 0
#define FPSGO_HARD_NONE 0
#define FPSGO_HARD_LIMIT 1
#define FPSGO_LIMIT_NONE 0
#define max(a,b) ((a) > (b) ? (a) : (b))
#define min(a,b) ((a) < (b) ? (a) : (b))
#define MAX max
#define fpsgo_systrace_c_fbt(...) ((void)0)
#define fpsgo_systrace_c_fbt_gm(...) ((void)0)
#define FPSGO_LOGE(...) ((void)0)
static int locks, allocations;
#define mutex_lock(p) (assert(!locks), locks++)
#define mutex_unlock(p) (assert(locks == 1), locks--)
static void *kcalloc(size_t n, size_t s, int g) { allocations++; return calloc(n,s); }
static void *kzalloc(size_t n, int g) { allocations++; return calloc(1,n); }
#define kmalloc(n,g) kzalloc(n,g)
#define kfree free
struct cpu_ctrl_data { int min, max; };
struct dvfs { unsigned int power[NR_FREQ_CPU], capacity_ratio[NR_FREQ_CPU]; };
static struct dvfs cpu_dvfs[NR_CPUS];
static int cluster_num, min_cap_cluster, max_cap_cluster, bhr_opp, bhr_opp_l, bhr;
static unsigned int cpu_max_freq, base_opp[NR_CPUS], clus_max_cap[NR_CPUS];
static int suppress_ceiling, limit_policy, boost_ta, hard_vote, margin_vote, ta_vote;
static struct cpu_ctrl_data captured[NR_CPUS];
static int fbt_get_L_min_ceiling(void) { return 0; }
static void fbt_set_hard_limit_locked(int v, struct cpu_ctrl_data *p) { hard_vote=v; }
static void fbt_set_cap_margin_locked(int v) { margin_vote=v; }
static void fbt_set_boost_value(int v) { ta_vote=v; }
static void fbt_set_ceiling(struct cpu_ctrl_data *p, int pid, unsigned long long id) {
 memset(captured,0,sizeof(captured));
 memcpy(captured,p,cluster_num*sizeof(*p));
}
static int indices[NR_CPUS];
static int mt_ppm_userlimit_freq_limit_by_others(int c) { return indices[c]; }
struct kernel_param { void *arg; };
static int param_set_int(const char *s, const struct kernel_param *p) {
 char *end; errno=0; long long v=strtoll(s,&end,0);
 if (errno || v<INT_MIN || v>INT_MAX) return -ERANGE;
 if (end==s || (*end && strcmp(end,"\n"))) return -EINVAL;
 *(int *)p->arg=v; return 0;
}
static int param_get_int(char *buf, const struct kernel_param *p) {
 return sprintf(buf,"%d\n",*(int *)p->arg);
}
'''
common += function(source, 'fbt_get_opp_by_normalized_cap') + '\n'
for name in ['fbt_do_boost', 'fbt_get_max_userlimit_freq']:
    reference = function(old, name)
    # Isolate scratch-allocation equivalence from the separately checked units fix.
    reference = reference.replace('blc_wt < cpu_dvfs[min_cap_cluster].power[0]',
                                  'blc_wt < cpu_dvfs[min_cap_cluster].capacity_ratio[0]')
    common += reference.replace(name + '(', 'original_' + name + '(') + '\n'
    common += function(source, name) + '\n'
for name in ['fbt_param_set_opp', 'fbt_param_get_opp']:
    common += function(source, name) + '\n'

platform = (ROOT / FBT).parents[1] / 'platform/mt6768/fbt_cpu_platform.c'
header = (ROOT / FBT).parents[1] / 'include/fbt_cpu_platform.h'
common += re.search(r'enum FPSGO_CPU_PREFER \{.*?\};', header.read_text(), re.S).group()
cpu_header = ROOT / 'drivers/misc/mediatek/include/mt-plat/cpu_ctrl.h'
common += re.search(r'enum \{.*?CPU_MAX_KIR\n\};', cpu_header.read_text(), re.S).group()
common += r'''
struct cpumask { unsigned int bits; };
#define for_each_possible_cpu(c) for ((c)=0;(c)<NR_CPUS;(c)++)
static int arch_cpu_cluster_id(int c) { return c<6 ? 0 : 1; }
static void cpumask_clear(struct cpumask *p) { p->bits=0; }
static void cpumask_set_cpu(int c,struct cpumask *p) { p->bits|=1U<<c; }
static int cpumask_empty(struct cpumask *p) { return !p->bits; }
#define FREQ_QOS_MIN_DEFAULT_VALUE 0
#define FREQ_QOS_MAX_DEFAULT_VALUE INT_MAX
static struct cpu_ctrl_data freq_votes[CPU_MAX_KIR][NR_CPUS];
'''
common += function(platform.read_text(), 'generate_cpu_mask') + '\n'
native = ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology/fpsgo_native.c'
common += function(native.read_text(), 'aggregate_freq') + '\n'

fstb = FSTB.read_text()
common += r'''
#define MAX_NR_FPS_LEVELS 1
#define FPSGO_SYSFS_MAX_BUFF_SIZE 1024
struct kobject {};
struct kobj_attribute {};
struct fps_level { int start, end; };
static struct fps_level fps_levels[MAX_NR_FPS_LEVELS];
static int nr_fps_levels, max_fps_limit, min_fps_limit, dfps_ceiling=120;
static int scnprintf(char *b, size_t n, const char *fmt, ...) {
 va_list ap; va_start(ap,fmt); int len=vsnprintf(b,n,fmt,ap); va_end(ap);
 return n ? min((size_t)len,n-1) : 0;
}
static int kstrtoint(const char *s,int base,int *v) {
 assert(base==10 || base==0); struct kernel_param p={.arg=v}; return param_set_int(s,&p);
}
static int operation_ret, operation_pid, operation_value, operation_calls;
static int switch_thread_max_fps(int pid,int value) {
 operation_calls++; operation_pid=pid; operation_value=value; return operation_ret;
}
#define switch_thread_no_ctrl switch_thread_max_fps
#define mtk_fstb_dprintk_always(...) ((void)0)
#define fpsgo_systrace_c_fstb_man(...) ((void)0)
static int fbt_enable, fbt_idleprefer_enable, idle_calls;
static void fbt_set_idleprefer_locked(int value) { idle_calls++; }
'''
for name in ['fbt_switch_idleprefer', 'switch_idleprefer_store']:
    common += function(source, name) + '\n'
for name in ['set_soft_fps_level', 'fstb_soft_level_store',
             'set_render_max_fps_store', 'set_render_no_ctrl_store']:
    common += function(fstb, name) + '\n'
common += r'''
int main(void) {
 struct cpumask mask;
 assert(!generate_cpu_mask(FPSGO_PREFER_NONE,&mask) && mask.bits==0xff);
 assert(!generate_cpu_mask(FPSGO_PREFER_BIG,&mask) && mask.bits==0xc0);
 assert(!generate_cpu_mask(FPSGO_PREFER_LITTLE,&mask) && mask.bits==0x3f);
 assert(!generate_cpu_mask(FPSGO_PREFER_L_M,&mask) && mask.bits==0x3f);
 assert(generate_cpu_mask(FPSGO_PREFER_TOTAL,&mask)==-EINVAL);
 for(int k=0;k<CPU_MAX_KIR;k++) for(int c=0;c<NR_CPUS;c++)
  freq_votes[k][c]=(struct cpu_ctrl_data){-1,-1};
 int floor,ceiling;
 aggregate_freq(0,&floor,&ceiling); assert(floor==0 && ceiling==INT_MAX);
 freq_votes[0][0]=(struct cpu_ctrl_data){800000,1000000};
 freq_votes[1][0]=(struct cpu_ctrl_data){1000000,1200000};
 aggregate_freq(0,&floor,&ceiling); assert(floor==1000000 && ceiling==1200000);
 freq_votes[1][0]=(struct cpu_ctrl_data){-1,-1};
 aggregate_freq(0,&floor,&ceiling); assert(floor==800000 && ceiling==1000000);
 freq_votes[0][0]=(struct cpu_ctrl_data){-1,-1};
 aggregate_freq(0,&floor,&ceiling); assert(floor==0 && ceiling==INT_MAX);
 const int offsets[]={0,1,6,15,31,INT_MAX};
 unsigned long tests=0;
 // MT6768 cluster ordering: LITTLE=0, big=1. Synthetic monotone tables only.
 for (int c=0;c<2;c++) for (int o=0;o<NR_FREQ_CPU;o++) {
  cpu_dvfs[c].power[o]=1800000+c*200000-o*50000;
  cpu_dvfs[c].capacity_ratio[o]=60+c*40-o*2;
 }
 cpu_max_freq=2000000;
 for(cluster_num=1;cluster_num<=2;cluster_num++) {
   min_cap_cluster=0; max_cap_cluster=cluster_num-1;
  assert(fbt_get_opp_by_normalized_cap(50,-1)==fbt_get_opp_by_normalized_cap(50,0));
  assert(fbt_get_opp_by_normalized_cap(50,cluster_num)==fbt_get_opp_by_normalized_cap(50,0));
  for(unsigned int cap=1;cap<=100;cap++)
  for(unsigned int a=0;a<sizeof(offsets)/sizeof(*offsets);a++)
  for(unsigned int b=0;b<sizeof(offsets)/sizeof(*offsets);b++)
  for(suppress_ceiling=0;suppress_ceiling<2;suppress_ceiling++)
  for(limit_policy=0;limit_policy<2;limit_policy++)
  for(boost_ta=0;boost_ta<2;boost_ta++) {
   bhr_opp=offsets[a]; bhr_opp_l=offsets[b]; bhr=5;
   allocations=0; hard_vote=margin_vote=ta_vote=-1;
   original_fbt_do_boost(cap,123,456);
   assert(allocations==3);
   struct cpu_ctrl_data expected[NR_CPUS]; memcpy(expected,captured,sizeof(expected));
   unsigned int expected_opp[NR_CPUS]; memcpy(expected_opp,base_opp,sizeof(base_opp));
   int h=hard_vote,m=margin_vote,t=ta_vote;
   hard_vote=margin_vote=ta_vote=-1; allocations=0;
   fbt_do_boost(cap,123,456);
   assert(!allocations && !memcmp(expected,captured,sizeof(expected)));
   assert(!memcmp(expected_opp,base_opp,sizeof(base_opp)));
    assert(h==hard_vote && m==margin_vote && t==ta_vote);
    // Independent capacity and kHz expectation, not donor equivalence alone.
    for(int c=0;c<cluster_num;c++) {
     int expected_index=0;
     for(int o=0;o<NR_FREQ_CPU;o++)
      if(cpu_dvfs[c].capacity_ratio[o]>=cap) expected_index=o;
     assert(base_opp[c]==(unsigned)expected_index);
     int offset=c==min_cap_cluster && cap<=cpu_dvfs[c].capacity_ratio[0]
       ? max(bhr_opp,bhr_opp_l) : bhr_opp;
     int headroom_index=offset>expected_index ? 0 : expected_index-offset;
     unsigned int threshold=cpu_dvfs[c].power[expected_index]*100U/cpu_max_freq;
     threshold=min(threshold+5U,100U)*cpu_max_freq/100U;
     unsigned int next_freq=cpu_dvfs[c].power[0];
     for(int o=0;o<NR_FREQ_CPU;o++)
      if(cpu_dvfs[c].power[o]>threshold)
       next_freq=min(next_freq,cpu_dvfs[c].power[o]);
     int expected_max=suppress_ceiling
       ? (int)max(next_freq,cpu_dvfs[c].power[headroom_index]) : -1;
     assert(captured[c].min==-1 && captured[c].max==expected_max);
    }
    if(cluster_num==2 && suppress_ceiling && bhr_opp!=15 && !limit_policy) {
     int expected_margin=cap<cpu_dvfs[0].capacity_ratio[0]
       && captured[0].max<(int)cpu_dvfs[0].power[0];
     assert(margin_vote==expected_margin);
    }
   tests++;
  }
  for(int a=-1;a<=16;a++) for(int b=-1;b<=16;b++) {
   indices[0]=a; indices[1]=b;
   allocations=0;
   unsigned int expected=original_fbt_get_max_userlimit_freq();
   assert(allocations==1); allocations=0;
   assert(fbt_get_max_userlimit_freq()==expected && !allocations && !locks);
  }
 }
 int v=6; struct kernel_param p={.arg=&v}; char buf[32];
 const char *bad[]={"-1","-2147483648","2147483648","junk",""};
 for(unsigned int i=0;i<sizeof(bad)/sizeof(*bad);i++) {
  assert(fbt_param_set_opp(bad[i],&p)<0 && v==6 && !locks);
 }
 const char *good[]={"0","1","15","31","2147483647"};
 for(unsigned int i=0;i<sizeof(good)/sizeof(*good);i++) {
  assert(!fbt_param_set_opp(good[i],&p) && !locks);
  assert(fbt_param_get_opp(buf,&p)>0 && !locks);
  assert(atoi(buf)==atoi(good[i]));
 }
 const char *valid[]={"1 60-30","1 120-60\n","1 30"};
 const char *invalid[]={"","0","-1","2 60-30 20-10","1 0-0","1 30-60","1","junk","1 -1"};
 for(unsigned int i=0;i<sizeof(valid)/sizeof(*valid);i++) {
  size_t n=strlen(valid[i]); assert(fstb_soft_level_store(0,0,valid[i],n)==(ssize_t)n);
 }
 struct fps_level saved=fps_levels[0];
 for(unsigned int i=0;i<sizeof(invalid)/sizeof(*invalid);i++) {
  assert(fstb_soft_level_store(0,0,invalid[i],strlen(invalid[i]))==-EINVAL);
  assert(!memcmp(&saved,&fps_levels[0],sizeof(saved)) && !locks);
 }
 const char *bad_pid[]={"", "0", "-2147483648", "2147483648", "junk"};
 ssize_t (*pid_stores[])(struct kobject *,struct kobj_attribute *,const char *,size_t)={
  set_render_max_fps_store,set_render_no_ctrl_store};
 for(unsigned int f=0;f<2;f++) {
  operation_calls=0;
  for(unsigned int i=0;i<sizeof(bad_pid)/sizeof(*bad_pid);i++)
   assert(pid_stores[f](0,0,bad_pid[i],strlen(bad_pid[i]))<0);
  assert(!operation_calls);
  assert(pid_stores[f](0,0,"123",3)==3 && operation_pid==123 && operation_value==1);
  assert(pid_stores[f](0,0,"-123",4)==4 && operation_pid==123 && !operation_value);
  operation_ret=-EBUSY;
  assert(pid_stores[f](0,0,"123",3)==-EBUSY);
  operation_ret=0;
 }
 for(fbt_enable=0;fbt_enable<=1;fbt_enable++) {
  assert(switch_idleprefer_store(0,0,"1",1)==-EOPNOTSUPP);
  assert(switch_idleprefer_store(0,0,"junk",4)==-EINVAL);
  assert(switch_idleprefer_store(0,0,"-1",2)==-EINVAL);
  assert(switch_idleprefer_store(0,0,"0",1)==1);
  assert(!fbt_idleprefer_enable && !idle_calls && !locks);
 }
 printf("%lu boost-policy equivalence + independent capacity/kHz cases (LITTLE0/big1); 648 max-cap cases; OPP/PID/parser/unsupported-idle checks passed\n",tests);
}
'''
with tempfile.TemporaryDirectory(dir=TEMP_ROOT, prefix='fpsgo-static-check-') as tmp:
    binary = pathlib.Path(tmp) / 'check'
    subprocess.run([CLANG, '-x', 'c', '-', '-o', str(binary), '-O1',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    '-Wall', '-Werror', '-Wno-sign-compare'], input=common, text=True, check=True)
    subprocess.run([str(binary)], check=True)

for text, name, lock, unlock in [
    (fstb, 'fstb_soft_level_show', 'mutex_lock(&fstb_lock)', 'mutex_unlock(&fstb_lock)'),
    (fstb, 'fstb_fps_list_show', 'mutex_lock(&fstb_lock)', 'mutex_unlock(&fstb_lock)'),
    ((ROOT / FBT).with_name('xgf.c').read_text(), 'xgf_spid_list_show',
     'xgf_lock(__func__)', 'xgf_unlock(__func__)'),
]:
    body = function(text, name)
    assert body.index(lock) < body.index(unlock) < body.index('return ')
    assert body.count('return ') == 1
print('Three sysfs read paths statically checked for balanced writer-matching locks (not concurrency testing)')
print('Extracted MT6768 mask helper: 0x3f little / 0xc0 big; native kHz vote withdrawal preserves other client')
