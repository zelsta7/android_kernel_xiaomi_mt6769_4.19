// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#define IS_ENABLED(x) 1
#define EXPORT_SYMBOL(x)
#define GFP_KERNEL 0
typedef int s32;
typedef pthread_mutex_t spinlock_t;
#define spin_lock_init(l) assert(!pthread_mutex_init(l,NULL))
#define spin_lock_irqsave(l,f) do{(f)=0;assert(!pthread_mutex_lock(l));}while(0)
#define spin_unlock_irqrestore(l,f) do{(void)(f);assert(!pthread_mutex_unlock(l));}while(0)
#define container_of(p,t,m) ((t *)((char *)(p)-offsetof(t,m)))
struct work_struct {void (*fn)(struct work_struct *);};
#define INIT_WORK(w,f) ((w)->fn=(f))
struct cmdq_cb_data {int err;void *data;};
typedef void (*cmdq_async_flush_cb)(struct cmdq_cb_data);
struct client_priv {void *flushq;};
struct cmdq_client {struct client_priv *cl_priv;};
struct cmdq_pkt {void *cl;};
static int fail_alloc,live,submit_err,wait_err,callbacks,last_err;
static bool async_access;
static void *kzalloc(size_t n,int f) {if(fail_alloc)return NULL;live++;return calloc(1,n);}
static void kfree(void *p) {if(p){live--;free(p);}}
static int cmdq_pkt_flush_async(struct cmdq_pkt *p,cmdq_async_flush_cb cb,void *d) {
    async_access=true;assert(!cb && !d);async_access=false;return submit_err;
}
static int cmdq_pkt_wait_complete(struct cmdq_pkt *p) {assert(!async_access);return wait_err;}
static bool queue_work(void *q,struct work_struct *w) {w->fn(w);return true;}
/* PRODUCTION_C */
static void cb(struct cmdq_cb_data d) {assert(!async_access);callbacks++;last_err=d.err;free(d.data);}
int main(void) {
    struct client_priv priv={0};struct cmdq_client cl={&priv};struct cmdq_pkt p={&cl};
    fail_alloc=1;assert(cmdq_pkt_flush_threaded(&p,cb,NULL)==-ENOMEM && !live && !callbacks);
    fail_alloc=0;submit_err=-ENOMEM;
    assert(cmdq_pkt_flush_threaded(&p,cb,NULL)==-ENOMEM && !live && !callbacks);
    submit_err=-ENOBUFS;assert(cmdq_pkt_flush_threaded(&p,cb,NULL)==-ENOBUFS && !live);
    submit_err=8;wait_err=-EIO;
    assert(cmdq_pkt_flush_threaded(&p,cb,malloc(1))==8 && !live && callbacks==1 && last_err==-EIO);
    wait_err=0;assert(cmdq_pkt_flush_threaded(&p,cb,malloc(1))==8 && !live && callbacks==2 && !last_err);
    assert(cmdq_pkt_flush_threaded(&p,NULL,NULL)==8 && !live && callbacks==2);
    puts("PASS EXT threaded: actual wait worker/submit handoff, NULL cb, reject/alloc unwind, wait error forwarding");
}
