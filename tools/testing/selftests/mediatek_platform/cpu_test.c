// SPDX-License-Identifier: GPL-2.0
/* Real CPU probe/remove, table init, procfs and regulator-map functions.
 * Real PPM transaction/detach C; the cpufreq core is a checked host boundary. */
/* PPM_SHIMS */
#include <stdint.h>
#define CONFIG_HYBRID_CPU_DVFS 1
#ifndef TEST_NO_PROC
#define CONFIG_PROC_FS 1
#endif
#define __init
#define tag_pr_notice(...) ((void)0)
#define FUNC_LV_MODULE 0
#define CPUHP_AP_ONLINE_DYN 100
#define CPUFREQ_TABLE_END (~0U)
#define NR_MT_CPU_DVFS 3
#define MT_CPU_DVFS_CCI 2
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define ERR_PTR(e) ((void *)(intptr_t)(e))
#define IS_ERR(p) ((uintptr_t)(p) >= (uintptr_t)-4095)
#define PTR_ERR(p) ((int)(intptr_t)(p))
struct cpufreq_frequency_table {unsigned driver_data,frequency;};
struct mt_cpu_freq_info {unsigned cpufreq_khz;};
struct mt_cpu_dvfs {const char *name; unsigned cpu_id,Pll_id,nr_opp_tbl;
    struct cpufreq_frequency_table *freq_tbl_for_cpufreq; struct mt_cpu_freq_info *opp_tbl;};
static struct mt_cpu_dvfs cpu_dvfs[3]={{.name="LL",.cpu_id=0},{.name="L",.cpu_id=6},{.name="CCI"}};
#define for_each_cpu_dvfs(j,p) for((j)=0;(j)<3 && ((p)=&cpu_dvfs[j]);(j)++)
static struct mt_cpu_dvfs *id_to_cpu_dvfs(int i) {return &cpu_dvfs[i];}
static unsigned _mt_cpufreq_get_cpu_level(void) {return 0;}
static struct mt_cpu_freq_info opps[2]={{1000},{500}};
struct opp_tbl_info {struct mt_cpu_freq_info *opp_tbl; int size;};
static struct opp_tbl_info opp_tbls[3][1]={{{opps,2}},{{opps,2}},{{opps,2}}};
struct device {int unused;}; struct platform_device {struct device dev;};
struct regulator {int unused;};
static struct regulator regs[4],*regulator_proc11,*regulator_proc12,*regulator_sram11,*regulator_sram12;
static int regulator_fault,regulator_calls,regulator_refs;
static struct regulator *devm_regulator_get(struct device *d,const char *s) {
    if(++regulator_calls==regulator_fault) return ERR_PTR(-EPROBE_DEFER);
    regulator_refs++;return &regs[regulator_calls-1];
}
static int mt_cpufreq_regulator_map(struct platform_device *pdev);
static void _mt_cpufreq_aee_init(void) {}
static void cpuhvfs_set_init_sta(void) {}
static void cpuhvfs_set_sched_dvfs_disable(int v) {}
static void prepare_pll_addr(int i) {}
static void prepare_pmic_config(struct mt_cpu_dvfs *p) {}
static void _sync_opp_tbl_idx(struct mt_cpu_dvfs *p) {}
static void mt_ppm_set_dvfs_table(unsigned c,struct cpufreq_frequency_table *t,unsigned n,unsigned lv) {}
static int _mt_cpufreq_driver,cpufreq_pm_nb,hp_online,dvfs_init_flag;
static int driver_error,hp_error,pm_error,driver_live,hp_live,pm_live,unregisters;
static void ppm_limit_callback(struct ppm_client_req r) {}
static int cpuhp_cpufreq_online(unsigned c) {return 0;}
static int cpuhp_cpufreq_offline(unsigned c) {return 0;}
static int cpufreq_register_driver(void *d) {
    assert(!driver_live); if(driver_error) return driver_error;
    driver_live=1;host_policies_ready=true;dvfs_init_flag=1;return 0;
}
static int cpufreq_unregister_driver(void *d) {
    assert(driver_live && !hp_live && !pm_live);
    /* The real core waits for these references; assert instead of hanging. */
    assert(!policies[0].refs && !policies[6].refs && !requests);
    assert(!pthread_mutex_trylock(&ppm_main_info.lock));
    assert(!ppm_main_info.client_info[PPM_CLIENT_DVFS].limit_cb);
    assert(!pthread_mutex_unlock(&ppm_main_info.lock));
    driver_live=0;host_policies_ready=false;unregisters++;return 0;
}
static int cpuhp_setup_state_nocalls(int state,const char *s,void *a,void *b) {
    assert(driver_live && !hp_live);if(hp_error)return hp_error;hp_live=1;return 117;
}
static void cpuhp_remove_state_nocalls(int n) {assert(n==117 && hp_live);hp_live=0;}
static int register_pm_notifier(void *p) {assert(!pm_live);if(pm_error)return pm_error;pm_live=1;return 0;}
static void unregister_pm_notifier(void *p) {assert(pm_live);pm_live=0;}
struct file_operations {int unused;};
struct proc_dir_entry {struct proc_dir_entry *next;};
static struct proc_dir_entry *proc_nodes,*cpufreq_proc_dir;
static int proc_fail,proc_calls,proc_count;
#define PROC_ENTRY(x) {#x,NULL}
static struct proc_dir_entry *new_proc(void) {
    if(++proc_calls==proc_fail) return NULL;
    struct proc_dir_entry *p=calloc(1,sizeof(*p));assert(p);
    p->next=proc_nodes;proc_nodes=p;proc_count++;return p;
}
static struct proc_dir_entry *proc_mkdir(const char *s,void *p) {return new_proc();}
static struct proc_dir_entry *proc_create(const char *s,int m,void *p,const void *f) {return new_proc();}
static struct proc_dir_entry *proc_create_data(const char *s,int m,void *p,const void *f,void *d) {return new_proc();}
static void proc_remove(void *p) {
    if(!p)return;while(proc_nodes) {struct proc_dir_entry *n=proc_nodes->next;free(proc_nodes);proc_nodes=n;proc_count--;}
}
/* PRODUCTION_C */
static struct platform_device dev;
static struct cpufreq_frequency_table stable[3][3];
static void reset(void) {
    assert(!driver_live && !hp_live && !pm_live && !proc_count && !allocations && !requests);
    assert(!policies[0].refs && !policies[6].refs);
    assert(!ppm_main_info.client_info[PPM_CLIENT_DVFS].limit_cb);
    driver_error=hp_error=pm_error=regulator_fault=regulator_calls=regulator_refs=0;
    fail_at=calls=proc_calls=proc_fail=0;missing_cpu=-1;
    ppm_main_info.is_initialized=true;host_policies_ready=false;
    for(int i=0;i<3;i++)cpu_dvfs[i].freq_tbl_for_cpufreq=stable[i];
}
static void failed(int expected) {
    int ret=_mt_cpufreq_pdrv_probe(&dev);assert(ret==expected);
    assert(!driver_live && !hp_live && !pm_live && !proc_count && !allocations && !requests);
    assert(!ppm_main_info.client_info[PPM_CLIENT_DVFS].limit_cb);
    regulator_refs=0; /* platform core devres release after failed probe */
}
static void retry(void) {
    reset();assert(!_mt_cpufreq_pdrv_probe(&dev));
    assert(driver_live && hp_live && pm_live && regulator_refs==4);
#ifdef CONFIG_PROC_FS
    assert(proc_count==21);
#else
    assert(!proc_count);
#endif
    assert(requests==4 && policies[0].refs==1 && policies[6].refs==1);
    assert(ppm_main_info.client_info[PPM_CLIENT_DVFS].limit_cb==ppm_limit_callback);
    assert(!_mt_cpufreq_pdrv_remove(&dev));regulator_refs=0;
    assert(!driver_live && !hp_live && !pm_live && !requests && !allocations && !proc_count);
}
int main(void) {
    struct ppm_cluster_info clusters[2]={{.cpu_id=0,.dvfs_tbl=(void *)1},{.cpu_id=6,.dvfs_tbl=(void *)1}};
    struct ppm_cpu_limit last[2]={0};ppm_main_info.last_req.cpu_limit=last;
    ppm_main_info.cluster_info=clusters;ppm_main_info.cluster_num=2;
    reset();cpu_dvfs[0].freq_tbl_for_cpufreq=NULL;failed(-ENOMEM);retry();
    for(int i=1;i<=4;i++){reset();regulator_fault=i;failed(-EPROBE_DEFER);retry();}
    reset();driver_error=-EIO;int n=unregisters;failed(-EIO);assert(unregisters==n);retry();
    reset();driver_error=-EPROBE_DEFER;failed(-EPROBE_DEFER);retry();
    reset();hp_error=-ENOMEM;failed(-ENOMEM);retry();
    reset();pm_error=-EIO;failed(-EIO);retry();
    reset();ppm_main_info.is_initialized=false;failed(-EPROBE_DEFER);retry();
    for(int c=0;c<=6;c+=6){reset();missing_cpu=c;failed(-EPROBE_DEFER);retry();}
    for(int i=1;i<=8;i++){reset();fail_at=i;failed(i%4==1 || i%4==2 ? -ENOMEM:-EIO);retry();}
#ifdef CONFIG_PROC_FS
    for(int i=1;i<=21;i++){reset();proc_fail=i;failed(-ENOMEM);retry();}
#endif
    /* Table initcall allocation rollback frees only this attempt's objects. */
    for(int fault=1;fault<=3;fault++) {
        reset();for(int i=0;i<3;i++)cpu_dvfs[i].freq_tbl_for_cpufreq=NULL;
        fail_at=fault;assert(_mt_cpufreq_tbl_init()==-ENOMEM);assert(!allocations);
        for(int i=0;i<3;i++)assert(!cpu_dvfs[i].freq_tbl_for_cpufreq);
    }
    reset();cpu_dvfs[0].freq_tbl_for_cpufreq=stable[0];
    cpu_dvfs[1].freq_tbl_for_cpufreq=cpu_dvfs[2].freq_tbl_for_cpufreq=NULL;
    fail_at=2;assert(_mt_cpufreq_tbl_init()==-ENOMEM);
    assert(cpu_dvfs[0].freq_tbl_for_cpufreq==stable[0] && !allocations);
    puts("PASS CPU caller: signed errors, regulator/core/CPUHP/PM/PPM/21 proc faults, exact unwind, policy refs drained before unregister, retry/remove, table allocation rollback");
}
