#!/usr/bin/env python3
"""Extract actual tuning stores; host ASan/UBSan with locking/list test doubles."""
import hashlib
import json
import pathlib
import re
import subprocess
import tempfile
from test_support import clang

ROOT = pathlib.Path(__file__).resolve().parents[1]
HERE = ROOT / 'review-20261222'
BASE = ROOT / 'drivers/misc/mediatek/performance/fpsgo_v3_topology/fbt/src'
fbt, xgf = (BASE / 'fbt_cpu.c').read_text(), (BASE / 'xgf.c').read_text()


def function(text, name):
    return re.search(r'^[\w *]+\b' + name + r'\([^;]*?\)\n\{.*?^}', text, re.M | re.S)[0]


program = r'''
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef long ssize_t;
struct kernel_param { void *arg; };
struct kobject {}; struct kobj_attribute {};
#define FPSGO_SYSFS_MAX_BUFF_SIZE 4096
#define FPSGO_TPOLICY_NONE 0
#define FPSGO_TPOLICY_PREFER 1
#define FPSGO_TPOLICY_AFFINITY 2
#define FPSGO_TPOLICY_MAX 3
#define fpsgo_main_trace(...) ((void)0)
static int locks, xlocks, clears, scheduled;
static int fbt_mlock, llf_switch_policy_work;
static int bhr=5, loading_th, qr_t2wnt_y_p=100, gcc_enq_bound_thrs=20;
static int gcc_deq_bound_thrs=20, gcc_deq_bound_quota=6, gcc_reserved_up_quota_pct=100, gcc_up_sec_pct=25;
static int loading_policy, llf_task_policy, gcc_enable, qr_enable, boost_affinity;
static int xgf_cfg_spid; static unsigned long long last_update2spid_ts;
#define mutex_lock(p) (assert(!locks), locks++)
#define mutex_unlock(p) (assert(locks==1), locks--)
#define xgf_lock(tag) (assert(!xlocks), xlocks++)
#define xgf_unlock(tag) (assert(xlocks==1), xlocks--)
static void xgf_reset_wspid_list(void) { assert(xlocks==1); clears++; }
static void schedule_work(int *p) { scheduled++; }
static int param_set_int(const char *s, const struct kernel_param *p) {
 char *end; errno=0; long long value=strtoll(s,&end,0);
 if(errno || value<INT_MIN || value>INT_MAX) return -ERANGE;
 if(end==s || (*end && strcmp(end,"\n"))) return -EINVAL;
 *(int *)p->arg=value; return 0;
}
static int kstrtoint(const char *s, int base, int *p) {
 struct kernel_param kp={p}; return param_set_int(s,&kp);
}
static int param_get_int(char *buf, const struct kernel_param *p) {
 return sprintf(buf,"%d\n",*(int *)p->arg);
}
'''
for name in ['fbt_param_set_tuning', 'fbt_param_set_unavailable', 'fbt_param_get_opp',
             'light_loading_policy_store', 'llf_task_policy_store']:
    program += function(fbt, name) + '\n'
for name in ['xgf_set_cfg_spid', 'xgf_param_set_cfg_spid', 'xgf_param_get_cfg_spid', 'xgf_cfg_spid_store']:
    program += function(xgf, name) + '\n'
program += r'''
int main(void) {
 int *targets[]={&bhr,&loading_th,&qr_t2wnt_y_p,&gcc_enq_bound_thrs,&gcc_deq_bound_thrs,&gcc_deq_bound_quota,&gcc_reserved_up_quota_pct,&gcc_up_sec_pct};
 int maxima[]={100,100,100,200,200,200,100,100}; char buf[100]; unsigned checks=0;
 for(int i=0;i<8;i++) {
  struct kernel_param kp={targets[i]};
  for(int v=-2;v<=202;v++) {
   int old=*targets[i]; sprintf(buf,"%d\n",v);
   int ret=fbt_param_set_tuning(buf,&kp);
   assert(ret==(v<0||v>maxima[i]?-EINVAL:0));
   assert(*targets[i]==(ret?old:v)); assert(!locks); checks++;
  }
  const char *bad[]={"bad","1 2","2147483648","-2147483649",""};
  for(int j=0;j<5;j++) { int old=*targets[i]; assert(fbt_param_set_tuning(bad[j],&kp)<0); assert(*targets[i]==old); checks++; }
 }
 int *optional[]={&gcc_enable,&qr_enable,&boost_affinity};
 for(int i=0;i<3;i++) {
  struct kernel_param kp={optional[i]};
  assert(fbt_param_set_unavailable("1",&kp)==-EOPNOTSUPP);
  assert(fbt_param_set_unavailable("2",&kp)==-EINVAL);
  assert(fbt_param_set_unavailable("-1",&kp)==-EINVAL);
  assert(fbt_param_set_unavailable("bad",&kp)==-EINVAL);
  assert(!fbt_param_set_unavailable("0",&kp) && !*optional[i]); checks+=5;
 }
 for(int i=0;i<=100;i++) { sprintf(buf,"%d",i); assert(light_loading_policy_store(0,0,buf,strlen(buf))==(ssize_t)strlen(buf)); assert(loading_policy==i); checks++; }
 assert(light_loading_policy_store(0,0,"bad",3)==-EINVAL);
 assert(light_loading_policy_store(0,0,"101",3)==-EINVAL);
 assert(light_loading_policy_store(0,0,"0",0)==-EINVAL);
 assert(llf_task_policy_store(0,0,"1",1)==-EOPNOTSUPP);
 assert(llf_task_policy_store(0,0,"2",1)==-EOPNOTSUPP);
 assert(llf_task_policy_store(0,0,"bad",3)==-EINVAL);
 llf_task_policy=2; assert(llf_task_policy_store(0,0,"0",1)==1 && !llf_task_policy && scheduled==1); checks+=7;
 struct kernel_param kp={&xgf_cfg_spid};
 last_update2spid_ts=123;
 assert(xgf_param_set_cfg_spid("1",&kp)==0 && xgf_cfg_spid==1 && clears==1 && !last_update2spid_ts);
 assert(xgf_param_set_cfg_spid("1",&kp)==0 && clears==1);
 assert(xgf_param_get_cfg_spid(buf,&kp)==2 && !strcmp(buf,"1\n"));
 assert(xgf_cfg_spid_store(0,0,"0",1)==1 && !xgf_cfg_spid && clears==2);
 assert(xgf_cfg_spid_store(0,0,"2",1)==-EINVAL);
 assert(xgf_cfg_spid_store(0,0,"bad",3)==-EINVAL);
 assert(xgf_cfg_spid_store(0,0,"1",0)==-EINVAL); checks+=7;
 assert(!locks && !xlocks);
 printf("%u tuning/parser/gate checks passed; mocked mutex/list services, no algorithm or kernel concurrency proof\n",checks);
}
'''
out = pathlib.Path(tempfile.mkdtemp(prefix='canonical-tuning-', dir=HERE))
(out / 'test.c').write_text(program)
command = [clang(), '-O1', '-g', '-fsanitize=address,undefined',
           '-fno-sanitize-recover=all', str(out / 'test.c'), '-o', str(out / 'test')]
subprocess.run(command, check=True)
result = subprocess.run([str(out / 'test')], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
(out / 'result.json').write_text(json.dumps(dict(command=command, exit=result.returncode, output=result.stdout,
    source_sha256={str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in [BASE / 'fbt_cpu.c', BASE / 'xgf.c']}), indent=2)+'\n')
print(result.stdout, end='')
raise SystemExit(result.returncode)
