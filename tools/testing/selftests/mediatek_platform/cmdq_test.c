// SPDX-License-Identifier: GPL-2.0
/* Host boundary: real helper/VCU submit C, real mailbox early-exit C. */
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#define IS_ENABLED(x) 0
#define EXPORT_SYMBOL(x)
/* BACKEND_SHIMS */
#define GFP_KERNEL 1
#define GFP_ATOMIC 2
#define WARN_ON(x) ((void)(x))
#define cmdq_err(...) ((void)atomic_fetch_add(&error_logs,1))
#define pr_info(...) ((void)0)
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
typedef int s32;
typedef uint64_t dma_addr_t;
typedef pthread_mutex_t spinlock_t;
#define spin_lock_init(l) assert(!pthread_mutex_init(l, NULL))
#define spin_lock_irqsave(l, f) do { (f)=0; assert(!pthread_mutex_lock(l)); } while (0)
#define spin_unlock_irqrestore(l, f) do { (void)(f); assert(!pthread_mutex_unlock(l)); } while (0)
#define mutex_lock(l) do { assert(!pthread_mutex_lock(l)); atomic_store(&submit_access,1); } while (0)
#define mutex_unlock(l) do { atomic_store(&submit_access,0); assert(!pthread_mutex_unlock(l)); } while (0)
struct cmdq_cb_data { int err; void *data; };
typedef void (*cmdq_async_flush_cb)(struct cmdq_cb_data);
struct work_struct { void (*fn)(struct work_struct *); };
#define INIT_WORK(w, f) ((w)->fn=(f))
struct client_priv { void *flushq; };
struct cmdq_pkt;
struct cmdq_client { void *chan; pthread_mutex_t chan_mutex; struct client_priv *cl_priv; };
struct cmdq_pkt_buffer { dma_addr_t pa_base; };
struct cmdq_pkt { struct cmdq_client *cl; struct {cmdq_async_flush_cb cb; void *data;} cb;
    bool task_alloc; struct cmdq_pkt_buffer *buf; };
struct cmdq { bool suspended; };
struct cmdq_task { int unused; };
struct fake_chan { struct {void *dev;} *mbox; };
struct cmdq_thread { struct fake_chan *chan; };
#define dev_get_drvdata(d) ((struct cmdq *)(d))
#define list_first_entry_or_null(p, t, m) (*(p))
static int mode, fail_item, completed, complete_err, active, cleanup, pending;
static int alloc_attempts, finalize_calls, send_calls, queues;
static atomic_int submit_access;
static atomic_int error_logs;
static pthread_t callback_thread;
static bool callback_started;
static struct cmdq_pkt *deferred;
enum { NORMAL, FINALIZE_FAIL, REJECT, TASK_FAIL, EMPTY, EARLY, RACE, DEFERRED_ERROR };
static void *alloc(size_t n, int flags) {
    alloc_attempts++;
    if ((flags == GFP_KERNEL && fail_item) || (flags == GFP_ATOMIC && mode == TASK_FAIL))
        return NULL;
    void *p=calloc(1,n); assert(p); active++; return p;
}
#define kzalloc alloc
static void release(void *p) { if(p) { active--; free(p); } }
#define kfree release
static void cmdq_task_callback(struct cmdq_pkt *p, int err);
static void cmdq_task_exec(struct cmdq_pkt *, struct cmdq_thread *);
static int cmdq_pkt_finalize(struct cmdq_pkt *p) { finalize_calls++; return mode==FINALIZE_FAIL ? -EINVAL : 0; }
static void *race_callback(void *arg) { cmdq_task_callback(arg, 0); return NULL; }
static int mbox_send_message(void *c, struct cmdq_pkt *p) {
    send_calls++;
    if(mode==REJECT) return -ENOBUFS;
    if(mode==TASK_FAIL || mode==EMPTY) {
        struct cmdq controller={0}; struct {void *dev;} box={&controller};
        struct fake_chan chan={(void *)&box}; struct cmdq_thread t={&chan};
        struct cmdq_pkt_buffer b={0}; p->buf=mode==EMPTY?NULL:&b;
        cmdq_task_exec(p,&t);
    } else if(mode==EARLY) cmdq_task_callback(p,0);
    else if(mode==RACE) { callback_started=true; assert(!pthread_create(&callback_thread,NULL,race_callback,p)); }
    else deferred=p;
    if(mode!=TASK_FAIL && mode!=EMPTY)p->task_alloc=true;
    return 7;
}
static void mbox_client_txdone(void *c, int e) { assert(atomic_load(&submit_access)); }
static bool queue_work(void *q, struct work_struct *w) { queues++; w->fn(w); return true; }
struct gce_callback_data { struct cmdq_pkt *pkt; };
struct mtk_vcu { struct {int flush_pending; struct gce_callback_data buff[1];} gce_info[1]; };
#define atomic_inc(p) (++*(p))
static void vcu_gce_flush_callback(struct cmdq_cb_data d) {
    struct gce_callback_data *b=d.data;
    assert(!atomic_load(&submit_access)); completed++; complete_err=d.err;
    assert(b->pkt); free(b->pkt); b->pkt=NULL; cleanup++; pending--;
}
/* PRODUCTION_C */
/* cmdq async finishes accessing pkt before unlocking chan_mutex. */
static void run_case(int which) {
    mode=which; completed=cleanup=0; pending=1; complete_err=99; deferred=NULL;
    struct client_priv priv={0}; struct cmdq_client cl={.chan=&native_channel,.cl_priv=&priv};
    assert(!pthread_mutex_init(&cl.chan_mutex,NULL));
    struct mtk_vcu v={0}; struct cmdq_pkt *p=calloc(1,sizeof(*p)); assert(p);
    p->cl=&cl; v.gce_info[0].buff[0].pkt=p;
    /* No helper access occurs after chan_mutex is released. Instrument it by
     * the shim below rather than pretending all of submit_vcu is protected. */
    atomic_store(&submit_access,0);
    int ret=submit_vcu(&v,p);
    if(callback_started) { assert(!pthread_join(callback_thread,NULL)); callback_started=false; }
    if(deferred) cmdq_task_callback(deferred,which==DEFERRED_ERROR?-EIO:0);
    assert(completed==1 && cleanup==1 && pending==0 && active==0);
    if(which==FINALIZE_FAIL || which==REJECT || which==TASK_FAIL || which==EMPTY || fail_item) assert(ret<0);
    else assert(ret==7);
    if(which==TASK_FAIL && !fail_item) assert(complete_err==-ENOMEM);
    if(which==EMPTY && !fail_item) assert(complete_err==-EINVAL);
    if(which==DEFERRED_ERROR && !fail_item) assert(complete_err==-EIO);
    assert(!pthread_mutex_destroy(&cl.chan_mutex));
}
static int raw_completions,raw_error;
static void raw_cb(struct cmdq_cb_data d) {raw_completions++;raw_error=d.err;}
static void raw_case(int which,bool with_cb) {
    mode=which;deferred=NULL;raw_completions=0;raw_error=99;
    atomic_store(&error_logs,0);
    struct client_priv priv={0};struct cmdq_client cl={.chan=&native_channel,.cl_priv=&priv};
    assert(!pthread_mutex_init(&cl.chan_mutex,NULL));
    struct cmdq_pkt *p=calloc(1,sizeof(*p));assert(p);p->cl=&cl;
    int ret=cmdq_pkt_flush_async(p,with_cb?raw_cb:NULL,NULL);
    if(deferred)cmdq_task_callback(deferred,which==DEFERRED_ERROR?-EIO:0);
    if(which==REJECT || which==FINALIZE_FAIL) {assert(ret<0 && !raw_completions);}
    else {
        if(which==TASK_FAIL || which==EMPTY)assert(ret==-ENOMEM);
        else assert(ret==7);
        assert(raw_completions==(with_cb?1:0));
        int expected=which==TASK_FAIL?-ENOMEM:which==EMPTY?-EINVAL:which==DEFERRED_ERROR?-EIO:0;
        if(with_cb)assert(raw_error==expected);
        else if(expected)assert(atomic_load(&error_logs)>0);
    }
    assert(!active);free(p); /* Raw async never owned or freed this packet. */
    assert(!pthread_mutex_destroy(&cl.chan_mutex));
}
static void backend_rejections(void) {
    struct mbox_controller controllers[]={{&secure_ops},{&bridge_ops},{&unknown_ops},{NULL}};
    struct client_priv priv={0};struct cmdq_client cl={.cl_priv=&priv};
    struct cmdq_pkt p={.cl=&cl,.cb={raw_cb,(void *)0x1234},.task_alloc=true},before;
    memcpy(&before,&p,sizeof(p));
    assert(cmdq_mbox_is_native(&native_channel));
    assert(!cmdq_mbox_is_native(NULL));
    for(int k=0;k<6;k++)for(int cb=0;cb<2;cb++)for(int oom=0;oom<2;oom++) {
        struct mbox_chan chan={k<4?&controllers[k]:NULL};
        cl.chan=k==5?NULL:&chan;fail_item=oom;deferred=NULL;
        alloc_attempts=finalize_calls=send_calls=queues=raw_completions=0;
        assert(!cmdq_mbox_is_native(cl.chan));
        assert(cmdq_pkt_flush_threaded(&p,cb?raw_cb:NULL,NULL)==-EOPNOTSUPP);
        assert(!memcmp(&before,&p,sizeof(p)));
        assert(!alloc_attempts && !finalize_calls && !send_calls && !queues);
        assert(!raw_completions && !deferred && !callback_started && !active);
    }
    fail_item=0;
    p.cl=NULL;assert(cmdq_pkt_flush_threaded(&p,NULL,NULL)==-EOPNOTSUPP);
    assert(cmdq_pkt_flush_threaded(NULL,NULL,NULL)==-EOPNOTSUPP);
    puts("PASS non-EXT backend gate: actual provider identity body; secure/bridge/unknown/null rejected before alloc/finalize/callback write/send/queue, including NULL cb and forced OOM");
}
static void native_null_case(int which) {
    mode=which;deferred=NULL;
    struct client_priv priv={0};struct cmdq_client cl={.chan=&native_channel,.cl_priv=&priv};
    assert(!pthread_mutex_init(&cl.chan_mutex,NULL));
    struct cmdq_pkt p={.cl=&cl};
    int ret=cmdq_pkt_flush_threaded(&p,NULL,NULL);
    if(callback_started){assert(!pthread_join(callback_thread,NULL));callback_started=false;}
    if(deferred)cmdq_task_callback(deferred,which==DEFERRED_ERROR?-EIO:0);
    assert(!active);
    if(which==FINALIZE_FAIL || which==REJECT || which==TASK_FAIL || which==EMPTY || fail_item)assert(ret<0);
    else assert(ret==7);
    assert(!pthread_mutex_destroy(&cl.chan_mutex));
}
int main(void) {
    backend_rejections();
    for(int m=NORMAL;m<=DEFERRED_ERROR;m++) run_case(m);
    fail_item=1; run_case(NORMAL); fail_item=0;
    for(int i=0;i<2000;i++) run_case(RACE);
    for(int m=NORMAL;m<=DEFERRED_ERROR;m++)native_null_case(m);
    fail_item=1;native_null_case(NORMAL);fail_item=0;
    for(int cb=0;cb<2;cb++)for(int m=NORMAL;m<=DEFERRED_ERROR;m++)
        if(m!=RACE)raw_case(m,cb);
    puts("PASS raw non-EXT async: NULL/non-NULL callback acceptance/errors, no task/item leak; caller retains packet lifetime");
    puts("PASS CMDQ/VCU: rejection, finalize/allocation/empty failures, early/deferred/racing completion (2000 races), exactly-once cleanup");
}
