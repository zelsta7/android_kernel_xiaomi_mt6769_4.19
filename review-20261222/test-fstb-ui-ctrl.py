#!/usr/bin/env python3
"""Real UI-control parser, frame allocation and queue code with service doubles."""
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
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#define FPSGO_SYSFS_MAX_BUFF_SIZE 1024
#define PID_MAX_LIMIT 4194304
#define RENDER_INFO_HWUI_TYPE 1
#define min(a,b) ((a)<(b)?(a):(b))
#define fpsgo_systrace_c_fstb_man(...) ((void)0)
#define fpsgo_systrace_c_fstb(...) ((void)0)
#define fpsgo_main_trace(...) ((void)0)
struct kobject {}; struct kobj_attribute {};
struct hlist_node { struct hlist_node *next; };
struct hlist_head { struct hlist_node *first; };
#define container_of(p,t,m) ((t *)((char *)(p)-offsetof(t,m)))
#define hlist_for_each_entry(p,head,member) \
 for(p=(head)->first ? container_of((head)->first,__typeof__(*p),member):NULL; p; \
 p=p->member.next ? container_of(p->member.next,__typeof__(*p),member):NULL)
static void hlist_add_head(struct hlist_node *n,struct hlist_head *h) { n->next=h->first;h->first=n; }
static struct hlist_head fstb_frame_infos;
static int fstb_lock,locked,rcu,refs,alloc_fail,allocs,adds,timers,wakes;
static int fstb_enable=1,fstb_active,fstb_active_dbncd;
static int max_fps_limit=60,margin_mode_dbnc_a=9,margin_mode_dbnc_b=1;
static int margin_mode_gpu_dbnc_a=9,margin_mode_gpu_dbnc_b=1;
static int JUMP_CHECK_NUM,JUMP_CHECK_Q_PCT=33,activity_queue;
static long long FRAME_TIME_WINDOW_SIZE_US=1000000,last_update_ts,activity_seq;
typedef long long ktime_t;
static ktime_t ktime_get(void) { return 10000000; }
static long long ktime_to_us(ktime_t t) { return t; }
#define atomic64_set(p,v) (*(p)=(v))
#define atomic64_inc(p) (++*(p))
#define wake_up_interruptible(p) ((void)(p),assert(!locked),wakes++)
#define mutex_lock(p) ((void)(p),assert(!locked),locked=1)
#define mutex_unlock(p) ((void)(p),assert(locked),locked=0)
#define rcu_read_lock() (rcu++)
#define rcu_read_unlock() (assert(rcu),rcu--)
struct task_struct { int pid,tgid;char comm[16]; };
static struct task_struct leader={100,100,"ui-test"}, thread={101,100,"RenderThread"};
static struct task_struct *find_task_by_vpid(int pid) {
 assert(rcu);return pid==100 ? &leader : pid==101 ? &thread : NULL;
}
static void get_task_struct(struct task_struct *p) { (void)p;assert(rcu);refs++; }
static void put_task_struct(struct task_struct *p) { (void)p;assert(refs>0);refs--; }
static void *vzalloc(size_t size) { assert(locked);if(alloc_fail)return NULL;allocs++;return calloc(1,size); }
static int kstrtoint(const char *s,unsigned int base,int *value) {
 char *end;errno=0;long long n=strtoll(s,&end,base);
 if(end==s)return -EINVAL;if(errno==ERANGE || n<INT_MIN || n>INT_MAX)return -ERANGE;
 if(*end=='\n')end++;if(*end)return -EINVAL;*value=n;return 0;
}
static void switch_fstb_active(void) { assert(locked);timers++; }
#define POB_FPSGO_QTSK_ADD 1
struct pob_fpsgo_qtsk_info { int pid; };
static void pob_fpsgo_qtsk_update(int event,struct pob_fpsgo_qtsk_info *p) {
 assert(locked && event==POB_FPSGO_QTSK_ADD && p->pid==101);adds++;
}
'''
harness += defines + '\n' + frame + '\n'
harness += r'''
static int fstb_get_queue_fps2(struct FSTB_FRAME_INFO *p) { (void)p;abort(); }
static int calculate_fps_limit(struct FSTB_FRAME_INFO *p,int fps) { (void)p;(void)fps;abort(); }
static int mode(int *p,int n) { (void)p;(void)n;abort(); }
static void fstb_change_tfps(struct FSTB_FRAME_INFO *p,int fps,int notify) { (void)p;(void)fps;(void)notify;abort(); }
'''
for name in ('fstb_alloc_frame_info', 'switch_ui_ctrl', 'set_ui_ctrl_store', 'fpsgo_comp2fstb_queue_time_update'):
    harness += function(name) + '\n'
harness += r'''
static void clear(void) {
 while(fstb_frame_infos.first) {
  struct hlist_node *n=fstb_frame_infos.first;fstb_frame_infos.first=n->next;
  free(container_of(n,struct FSTB_FRAME_INFO,hlist));
 }
}
int main(void) {
 const char *invalid[]={"0","-2147483648","4194305","-4194305","bad","1 garbage","999999999999999999999"};
 for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++)
  assert(set_ui_ctrl_store(NULL,NULL,invalid[i],strlen(invalid[i]))<0);
 assert(!allocs && !locked && !rcu && !refs);
 assert(set_ui_ctrl_store(NULL,NULL,"",0)==-EINVAL);
 assert(set_ui_ctrl_store(NULL,NULL,"101",1024)==-EINVAL);
 assert(set_ui_ctrl_store(NULL,NULL,"999",3)==-ESRCH);
 alloc_fail=1;assert(set_ui_ctrl_store(NULL,NULL,"101",3)==-ENOMEM);alloc_fail=0;
 assert(!fstb_frame_infos.first && !locked && !refs);
 for(int initial=0;initial<=1;initial++) {
  clear();allocs=adds=timers=wakes=0;fstb_active=fstb_active_dbncd=0;last_update_ts=activity_seq=0;
  const char *value=initial ? "101" : "-101";
  assert(set_ui_ctrl_store(NULL,NULL,value,strlen(value))==(ssize_t)strlen(value));
  struct FSTB_FRAME_INFO *p=container_of(fstb_frame_infos.first,struct FSTB_FRAME_INFO,hlist);
  assert(p->pid==101 && !p->bufid && p->sbe_state==(initial?0:-1));
  assert(p->proc_id==100 && !strcmp(p->proc_name,"ui-test"));
  assert(p->target_fps==60 && p->queue_fps==60 && p->quantile_cpu_time==-1 && p->quantile_gpu_time==-1);
  assert(!adds && !timers && !wakes && !activity_seq && !last_update_ts);
  fstb_enable=0;fpsgo_comp2fstb_queue_time_update(101,42,0,2000000000ULL,0,1);
  assert(!p->bufid && !activity_seq && !timers && !adds);
  fstb_enable=1;fpsgo_comp2fstb_queue_time_update(101,42,0,2000000000ULL,0,1);
  assert(allocs==1 && p->bufid==42 && p->sbe_state==(initial?0:-1));
  assert(p->queue_time_end==1 && adds==1 && activity_seq==1 && timers==1 && wakes==1);
  fpsgo_comp2fstb_queue_time_update(101,42,0,2010000000ULL,0,1);
  assert(allocs==1 && adds==1 && p->queue_time_end==2 && activity_seq==2);
  p->sbe_state=1;assert(set_ui_ctrl_store(NULL,NULL,"101",3)==3 && p->sbe_state==1);
  assert(set_ui_ctrl_store(NULL,NULL,"-101",4)==4 && p->sbe_state==-1);
  assert(set_ui_ctrl_store(NULL,NULL,"101",3)==3 && p->sbe_state==0);
  assert(!locked && !rcu && !refs);
 }
 clear();allocs=adds=0;
 fpsgo_comp2fstb_queue_time_update(101,43,0,2000000000ULL,0,1);
 struct FSTB_FRAME_INFO *p=container_of(fstb_frame_infos.first,struct FSTB_FRAME_INFO,hlist);
 assert(p->sbe_state==0 && p->bufid==43 && adds==1 && allocs==1);
 clear();
 puts("PASS: signed UI controls, pending-frame binding, default preservation, max-FPS preservation, failure paths; kernel concurrency/hardware not modeled");
}
'''
with tempfile.TemporaryDirectory(prefix='fstb-ui-ctrl-', dir=TEMP_ROOT) as tmp:
    source, binary = pathlib.Path(tmp) / 'test.c', pathlib.Path(tmp) / 'test'
    source.write_text(harness)
    subprocess.run([clang(), '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
