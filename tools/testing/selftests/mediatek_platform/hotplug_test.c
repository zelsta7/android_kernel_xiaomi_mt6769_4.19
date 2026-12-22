// SPDX-License-Identifier: GPL-2.0
/* Real selected hotplug initialization plus real PPM registration. */
/* PPM_SHIMS */
#include <stdint.h>
#ifndef TEST_NO_PM
#define CONFIG_PM_SLEEP 1
#endif
#define __init
#define pr_info(...) ((void)0)
#define pr_notice(...) ((void)0)
#define pr_debug(...) ((void)0)
#define CPUHP_BP_PREPARE_DYN 200
#define ERR_PTR(e) ((void *)(intptr_t)(e))
#define IS_ERR(p) ((uintptr_t)(p) >= (uintptr_t)-4095)
#define PTR_ERR(p) ((int)(intptr_t)(p))
struct task_struct {int unused;};struct wakeup_source {int unused;};
struct device_node {int unused;};
static struct device_node node;
static struct task_struct *ppm_kthread;
static struct wakeup_source *hps_ws;
static int ppm_online_cpus,online_cpus;
#define cpu_online_mask (&online_cpus)
#define cpumask_copy(a,b) (*(a)=*(b))
#define for_each_present_cpu(c) for((c)=0;(c)<8;(c)++)
static int node_refs,disabled,thread_fail,wake_fail,threads,wakes;
static struct device_node *of_get_cpu_node(unsigned c,void *p) {node_refs++;return &node;}
static const char *of_get_property(void *n,const char *s,void *l) {return disabled?"disabled":"psci";}
static void of_node_put(void *n) {assert(node_refs);node_refs--;}
static int ppm_thread_fn(void *p) {return 0;}
static struct task_struct *kthread_create(void *f,void *d,const char *s) {
    if(thread_fail)return ERR_PTR(-ENOMEM);
    threads++;return calloc(1,sizeof(struct task_struct));
}
static void kthread_stop(struct task_struct *t) {assert(t && threads==1);threads--;free(t);}
static struct wakeup_source *wakeup_source_register(void *d,const char *s) {
    if(wake_fail)return NULL;wakes++;return calloc(1,sizeof(struct wakeup_source));
}
static void wakeup_source_unregister(struct wakeup_source *w) {assert(w && wakes==1);wakes--;free(w);}
static void ppm_limit_callback(struct ppm_client_req r) {}
static int hp_error,platform_error,pm_error,hp_live,pm_live,cpuhp_pm_nb;
static int cpuhp_cpu_up(unsigned c) {return 0;}
static int cpuhp_cpu_dead(unsigned c) {return 0;}
static int cpuhp_setup_state_nocalls(int s,const char *n,void *a,void *b) {
    assert(!hp_live);if(hp_error)return hp_error;hp_live=1;return 213;
}
static void cpuhp_remove_state_nocalls(int n) {assert(n==213 && hp_live);hp_live=0;}
static int cpuhp_platform_init(void) {return platform_error;}
static int register_pm_notifier(void *n) {assert(!pm_live);if(pm_error)return pm_error;pm_live=1;return 0;}
static void unregister_pm_notifier(void *n) {assert(pm_live);pm_live=0;}
/* PRODUCTION_C */
static void reset(void) {
    assert(!threads && !wakes && !hp_live && !pm_live && !node_refs);
    assert(!ppm_main_info.client_info[PPM_CLIENT_HOTPLUG].limit_cb);
    thread_fail=wake_fail=hp_error=platform_error=pm_error=disabled=0;
    ppm_main_info.is_initialized=true;
}
static void attempt(int expected) {
    assert(cpuhp_init()==expected);
    assert(!threads && !wakes && !hp_live && !pm_live && !node_refs);
    assert(!ppm_main_info.client_info[PPM_CLIENT_HOTPLUG].limit_cb);
}
static void retry(void) {
    reset();assert(!cpuhp_init());assert(threads==1 && hp_live && pm_live);
#ifdef CONFIG_PM_SLEEP
    assert(wakes==1);
#else
    assert(!wakes);
#endif
    assert(ppm_main_info.client_info[PPM_CLIENT_HOTPLUG].limit_cb==ppm_limit_callback);
    /* Fixture teardown of successful built-in lifetime resources. */
    mt_ppm_unregister_client(PPM_CLIENT_HOTPLUG,ppm_limit_callback);
    kthread_stop(ppm_kthread);ppm_kthread=NULL;
#ifdef CONFIG_PM_SLEEP
    wakeup_source_unregister(hps_ws);hps_ws=NULL;
#endif
    unregister_pm_notifier(&cpuhp_pm_nb);cpuhp_remove_state_nocalls(213);
}
int main(void) {
    reset();hp_error=-ENOMEM;attempt(-ENOMEM);retry();
    reset();platform_error=-EIO;attempt(-EIO);retry();
    reset();pm_error=-ENOMEM;attempt(-ENOMEM);retry();
    reset();thread_fail=1;attempt(-ENOMEM);retry();
#ifdef CONFIG_PM_SLEEP
    reset();wake_fail=1;attempt(-ENOMEM);retry();
#endif
    reset();ppm_main_info.is_initialized=false;attempt(-EPROBE_DEFER);retry();
    reset();disabled=1;assert(!cpuhp_init() && !threads && !wakes && !node_refs);
    unregister_pm_notifier(&cpuhp_pm_nb);cpuhp_remove_state_nocalls(213);
    puts("PASS HOTPLUG caller: CPUHP/platform/PM/thread/wakeup/PPM failures, resource unwind and retry; explicit DTS debug bypass preserved");
}
