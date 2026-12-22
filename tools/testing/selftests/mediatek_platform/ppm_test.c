// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EPROBE_DEFER 517
#define GFP_KERNEL 0
#define FREQ_QOS_MAX 2
#define FREQ_QOS_MIN 1
#define FREQ_QOS_MAX_DEFAULT_VALUE 2147483647
#define FUNC_ENTER(x) ((void)0)
#define FUNC_EXIT(x) ((void)0)
#define ppm_err(...) ((void)0)
#define ppm_lock(l) assert(!pthread_mutex_lock(l))
#define ppm_unlock(l) assert(!pthread_mutex_unlock(l))
enum ppm_client {PPM_CLIENT_DVFS, PPM_CLIENT_HOTPLUG, NR_PPM_CLIENTS};
struct ppm_cpu_limit {int min_cpufreq_idx,max_cpufreq_idx;};
struct ppm_client_req {struct ppm_cpu_limit *cpu_limit;};
struct freq_constraints {int cpu;};
struct freq_qos_request {bool active;};
struct cpufreq_policy {struct freq_constraints constraints; int refs;};
struct ppm_cluster_info {unsigned cpu_id; struct freq_qos_request *min_freq_req,*max_freq_req;
    struct cpufreq_policy *qos_policy; void *dvfs_tbl;};
struct ppm_client_data {const char *name; int client; void (*limit_cb)(struct ppm_client_req);};
static struct {pthread_mutex_t lock; bool is_initialized; unsigned cluster_num; struct ppm_cluster_info *cluster_info;
    struct ppm_client_req last_req;
    struct ppm_client_data client_info[NR_PPM_CLIENTS];} ppm_main_info={.lock=PTHREAD_MUTEX_INITIALIZER};
static struct cpufreq_policy policies[8];
static bool host_policies_ready = true;
static int allocations, requests, calls, fail_at, missing_cpu=-1, add_success;
#define for_each_ppm_clusters(i) for((i)=0;(i)<ppm_main_info.cluster_num;(i)++)
static int mt_ppm_main(void) {return 0;}
static void *kzalloc(size_t n,int flags) {
    if(++calls==fail_at) return NULL;
    void *p=calloc(1,n); assert(p); allocations++; return p;
}
static void kfree(void *p) {if(p) {allocations--;free(p);}}
static struct cpufreq_policy *cpufreq_cpu_get(unsigned cpu) {
    if(!host_policies_ready) return NULL;
    assert(cpu==0 || cpu==6); if((int)cpu==missing_cpu) return NULL;
    policies[cpu].refs++; return &policies[cpu];
}
static void cpufreq_cpu_put(struct cpufreq_policy *p) {assert(p->refs>0);p->refs--;}
static int freq_qos_add_request(struct freq_constraints *c,struct freq_qos_request *r,int type,int v) {
    assert(r && !r->active);
    if(++calls==fail_at) return -EIO;
    r->active=true;requests++;return add_success;
}
static int freq_qos_request_active(struct freq_qos_request *r) {return r->active;}
static int freq_qos_remove_request(struct freq_qos_request *r) {
    assert(r->active);r->active=false;requests--;return 1;
}
/* PRODUCTION_C */
static void callback(struct ppm_client_req r) {}
static void empty(void) {
    assert(!allocations && !requests && !policies[0].refs && !policies[6].refs);
    for(unsigned i=0;i<2;i++) {struct ppm_cluster_info *c=&ppm_main_info.cluster_info[i];
        assert(!c->qos_policy && !c->min_freq_req && !c->max_freq_req);}
}
static void reset(void) {
    calls=0;fail_at=0;missing_cpu=-1;
    memset(ppm_main_info.client_info,0,sizeof(ppm_main_info.client_info));
}
static void *register_thread(void *unused) {
    assert(!mt_ppm_register_client(PPM_CLIENT_DVFS,callback));return NULL;
}
int main(void) {
    struct ppm_cluster_info clusters[2]={{.cpu_id=0,.dvfs_tbl=(void *)1},{.cpu_id=6,.dvfs_tbl=(void *)1}};
    struct ppm_cpu_limit last[2]={0};ppm_main_info.last_req.cpu_limit=last;
    ppm_main_info.cluster_info=clusters;ppm_main_info.cluster_num=2;
    assert(mt_ppm_register_client(PPM_CLIENT_DVFS,callback)==-EPROBE_DEFER);
    ppm_main_info.is_initialized=true;
    assert(mt_ppm_register_client(-1,callback)==-EINVAL);
    assert(mt_ppm_register_client(NR_PPM_CLIENTS,callback)==-EINVAL);
    assert(mt_ppm_register_client(PPM_CLIENT_DVFS,NULL)==-EINVAL);
    for(int success=0;success<=1;success++) {
        add_success=success;
        for(int fault=1;fault<=8;fault++) {
            reset();fail_at=fault;
            assert(mt_ppm_register_client(PPM_CLIENT_DVFS,callback)<0);
            assert(!ppm_main_info.client_info[PPM_CLIENT_DVFS].limit_cb);empty();
            fail_at=0;calls=0;
            assert(!mt_ppm_register_client(PPM_CLIENT_DVFS,callback));
            assert(requests==4 && allocations==4);
            ppm_remove_qos_request();empty();
        }
        for(int cpu=0;cpu<=6;cpu+=6) {
            reset();missing_cpu=cpu;
            assert(mt_ppm_register_client(PPM_CLIENT_DVFS,callback)==-EPROBE_DEFER);
            empty();
        }
        reset();pthread_t t[16];
        for(int i=0;i<16;i++) assert(!pthread_create(&t[i],NULL,register_thread,NULL));
        for(int i=0;i<16;i++) assert(!pthread_join(t[i],NULL));
        assert(requests==4 && allocations==4 && policies[0].refs==1 && policies[6].refs==1);
        assert(ppm_main_info.client_info[PPM_CLIENT_DVFS].limit_cb==callback);
        mt_ppm_unregister_client(PPM_CLIENT_DVFS,callback);empty();
        assert(!ppm_main_info.client_info[PPM_CLIENT_DVFS].limit_cb);
    }
    puts("PASS PPM: all allocation/add failures, missing policies, rollback/retry, nonnegative QoS success, 16 concurrent duplicate registrations");
}
