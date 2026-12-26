// SPDX-License-Identifier: GPL-2.0
/* Userspace extraction test, NOT a kernel build or hardware test.
 * The driver (except includes) and four freq_qos functions are extracted source.
 * Kernel allocation, cpufreq, proc, mutex and plist backend are test doubles.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#ifdef NDEBUG
#error "This regression harness requires enabled assertions"
#endif

#define __user
#define __init
#define GFP_KERNEL 0
#define PAGE_SIZE 4096
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#define DEFINE_MUTEX(name) pthread_mutex_t name = PTHREAD_MUTEX_INITIALIZER
#define mutex_lock pthread_mutex_lock
#define mutex_unlock pthread_mutex_unlock
#define MODULE_LICENSE(x)
#define MODULE_DESCRIPTION(x)
#define late_initcall_sync(x)
#define pr_info(...) ((void)0)
#define pr_err(...) ((void)0)
#define WARN(cond, ...) ({ bool w = !!(cond); assert(!w); w; })
#define IS_ERR_OR_NULL(x) (!(x))
#define THIS_MODULE NULL
#define PDE_DATA(x) NULL
#define PM_QOS_DEFAULT_VALUE (-1)
typedef int32_t s32;

struct plist_node { int prio; struct plist_node *next; };
struct pm_qos_constraints { struct plist_node *head; int target_value; bool is_min; };
struct freq_constraints { struct pm_qos_constraints min_freq, max_freq; };
enum freq_qos_req_type { FREQ_QOS_MIN = 1, FREQ_QOS_MAX };
enum pm_qos_req_action { PM_QOS_ADD_REQ, PM_QOS_UPDATE_REQ, PM_QOS_REMOVE_REQ };
struct freq_qos_request { struct plist_node pnode; struct freq_constraints *qos; enum freq_qos_req_type type; };
static int freq_qos_request_active(struct freq_qos_request *r) { return !!r->qos; }
static int qos_add_calls, fail_add_at, qos_update_calls, fail_update_at, min_positive_adds;
static void verify_remove(struct plist_node *node);
static int pm_qos_update_target(struct pm_qos_constraints *c, struct plist_node *n,
                               enum pm_qos_req_action action, int value, bool unused)
{
    (void)unused;
    if (action == PM_QOS_ADD_REQ && ++qos_add_calls == fail_add_at) return -EIO;
    if (action == PM_QOS_UPDATE_REQ && ++qos_update_calls == fail_update_at) return -EIO;
    int old = c->target_value;
    if (action == PM_QOS_REMOVE_REQ) {
        verify_remove(n);
        struct plist_node **it = &c->head;
        while (*it && *it != n) it = &(*it)->next;
        assert(*it == n);
        *it = n->next;
        n->next = NULL;
    } else {
        if (action == PM_QOS_ADD_REQ) { n->next = c->head; c->head = n; }
        n->prio = value == PM_QOS_DEFAULT_VALUE ? (c->is_min ? 0 : INT_MAX) : value;
    }
    int current = c->head ? c->head->prio : (c->is_min ? 0 : INT_MAX);
    for (struct plist_node *it = c->head; it; it = it->next)
        if (c->is_min ? it->prio > current : it->prio < current) current = it->prio;
    c->target_value = current;
    int changed = old != current;
    if (action == PM_QOS_ADD_REQ && c->is_min && changed) min_positive_adds++;
    return changed;
}
#include "native_qos.inc"

static int alloc_calls, fail_alloc_at, allocations;
static void *kcalloc(size_t n, size_t size, int flags)
{
    (void)flags;
    if (++alloc_calls == fail_alloc_at) return NULL;
    void *p = calloc(n, size);
    if (p) allocations++;
    return p;
}
static void kfree(void *p) { if (p) { allocations--; free(p); } }
static void sort(void *p, size_t n, size_t sz, int (*cmp)(const void *, const void *), void *unused)
{ (void)unused; qsort(p, n, sz, cmp); }
static char *perfmgr_copy_from_user_for_proc(const char *s, size_t n)
{ char *p = malloc(PAGE_SIZE); assert(p); memcpy(p, s, n); p[n] = 0; return p; }
static void free_page(unsigned long p) { free((void *)p); }
static char *strim(char *s)
{ while (isspace((unsigned char)*s)) s++; size_t n = strlen(s); while (n && isspace((unsigned char)s[n-1])) s[--n] = 0; return s; }
static int kstrtoint(const char *s, unsigned int base, int *out)
{
    char *end;
    errno = 0;
    if (!*s || isspace((unsigned char)*s)) return -EINVAL;
    long val = strtol(s, &end, base);
    if (end == s || *end || errno || val < INT_MIN || val > INT_MAX) return -EINVAL;
    *out = val;
    return 0;
}

enum pid_type { PIDTYPE_PID = 0 };
struct pid { int refs; bool alive; };
struct task_struct { struct pid *tgid; };
static struct task_struct default_task;
static struct pid default_pid;
static __thread struct task_struct *fake_current;
#define current (fake_current ? fake_current : &default_task)
static inline struct pid *task_tgid(struct task_struct *tsk) { return tsk->tgid; }
static int live_pid_refs;
static struct pid *get_pid(struct pid *pid)
{ assert(pid); pid->refs++; live_pid_refs++; return pid; }
static void put_pid(struct pid *pid)
{ assert(pid && pid->refs > 0); pid->refs--; live_pid_refs--; }
static struct task_struct *pid_task(struct pid *pid, enum pid_type type)
{ (void)type; assert(pid); return pid->alive ? &default_task : NULL; }
static void rcu_read_lock(void) {}
static void rcu_read_unlock(void) {}

struct sim_proc { struct pid pid; struct task_struct task; };
static void sim_init(struct sim_proc *p)
{ memset(p, 0, sizeof(*p)); p->pid.alive = true; p->task.tgid = &p->pid; }
static void sim_enter(struct sim_proc *p) { fake_current = &p->task; }
static void sim_kill(struct sim_proc *p) { p->pid.alive = false; }

struct cpumask { uint64_t bits; };
struct cpufreq_frequency_table { unsigned int frequency; };
struct cpufreq_policy {
    struct cpufreq_frequency_table *freq_table;
    struct cpumask *related_cpus;
    struct freq_constraints constraints;
    int refs;
};
static int nr_cpu_ids = 8;
static struct cpufreq_policy policies_test[12], *cpu_policies[64];
static struct cpumask masks_test[12];
static struct cpufreq_frequency_table tables_test[12][5];
#define for_each_possible_cpu(cpu) for ((cpu) = 0; (cpu) < nr_cpu_ids; (cpu)++)
#define for_each_cpu(cpu, mask) for ((cpu) = 0; (cpu) < nr_cpu_ids; (cpu)++) if ((mask)->bits & (UINT64_C(1) << (cpu)))
#define cpufreq_for_each_valid_entry(pos, table) for ((pos) = (table); (pos)->frequency != UINT_MAX; (pos)++) if ((pos)->frequency)
static struct cpufreq_policy *cpufreq_cpu_get(int cpu)
{ struct cpufreq_policy *p = cpu_policies[cpu]; if (p) p->refs++; return p; }
static void cpufreq_cpu_put(struct cpufreq_policy *p) { assert(p->refs > 0); p->refs--; }

struct file {};
struct inode {};
struct seq_file { char text[1024]; size_t used; };
static void seq_printf(struct seq_file *m, const char *fmt, ...)
{ va_list ap; va_start(ap, fmt); m->used += vsnprintf(m->text + m->used, sizeof(m->text) - m->used, fmt, ap); va_end(ap); }
static void seq_puts(struct seq_file *m, const char *s) { seq_printf(m, "%s", s); }
static int single_open(struct file *f, int (*show)(struct seq_file *, void *), void *p)
{ (void)f; (void)show; (void)p; return 0; }
#define seq_read NULL
#define seq_lseek NULL
#define single_release NULL
struct file_operations {
    void *owner;
    int (*open)(struct inode *, struct file *);
    void *read, *llseek, *release;
    ssize_t (*write)(struct file *, const char *, size_t, loff_t *);
};
#define PROC_FOPS_RW(name) static const struct file_operations perfmgr_ ## name ## _proc_fops = { .write = perfmgr_ ## name ## _proc_write }
struct proc_dir_entry {
    bool live;
    struct proc_dir_entry *parent;
    const struct file_operations *fops;
};
static struct proc_dir_entry roots_test[2], procs_test[16];
static struct proc_dir_entry *perfmgr_legacy_root = &roots_test[0], *perfmgr_cpu_ctrl_root = &roots_test[1];
static int proc_calls, proc_live, fail_proc_at, proc_drains;
static void verify_ready(void);
static void simulate_rundown(const struct file_operations *fops);
static struct proc_dir_entry *new_proc(struct proc_dir_entry *parent, const struct file_operations *fops)
{
    verify_ready();
    if (++proc_calls == fail_proc_at) return NULL;
    for (size_t i = 0; i < ARRAY_SIZE(procs_test); i++) if (!procs_test[i].live) {
        procs_test[i] = (struct proc_dir_entry) { .live = true, .parent = parent, .fops = fops };
        proc_live++;
        return &procs_test[i];
    }
    abort();
}
static struct proc_dir_entry *proc_mkdir(const char *name, void *parent)
{ (void)name; return new_proc(parent, NULL); }
static struct proc_dir_entry *proc_create(const char *name, int mode, void *parent, const struct file_operations *fops)
{ (void)name; (void)mode; assert(parent); return new_proc(parent, fops); }
static void proc_remove(struct proc_dir_entry *p)
{
    if (!p) return;
    assert(p->live);
    for (size_t i = 0; i < ARRAY_SIZE(procs_test); i++)
        if (procs_test[i].live && procs_test[i].parent == p) proc_remove(&procs_test[i]);
    if (p->fops) { simulate_rundown(p->fops); proc_drains++; }
    p->live = false;
    proc_live--;
}
static void remove_all_procs(void)
{
    for (size_t i = 0; i < ARRAY_SIZE(procs_test); i++)
        if (procs_test[i].live) proc_remove(&procs_test[i]);
}

#include "driver.inc"

static void verify_remove(struct plist_node *node)
{
    for (int p = 0; p < CLUSTER_MAX; p++)
        if (node == &freq_min_request[p].pnode || node == &freq_max_request[p].pnode)
            assert(!proc_live); /* All callbacks drained before driver QoS release. */
}
static void simulate_rundown(const struct file_operations *fops)
{
    verify_ready();
    /* An in-flight callback may still write while proc_remove waits for it. */
    if (fops == &perfmgr_perfserv_freq_proc_fops)
        assert(fops->write(NULL, "0 100000 0", 10, NULL) == 10);
    else {
        struct seq_file m = {0};
        assert(!perfmgr_perfserv_freq_pair_proc_show(&m, NULL) && m.used);
    }
}
static void verify_ready(void)
{
    assert(policy_num > 0);
    for (int p = 0; p < policy_num; p++) {
        assert(opp_table[p] && opp_count[p] > 0);
        assert(freq_qos_request_active(&freq_min_request[p]));
        assert(freq_qos_request_active(&freq_max_request[p]));
    }
}
static void check_clean(void)
{
    assert(!policy_num && !allocations && !proc_live);
    assert(!live_pid_refs);
    for (int i = 0; i < 16; i++) assert(!clients[i].pid);
    for (int p = 0; p < 10; p++) {
        assert(!opp_table[p] && !opp_count[p]);
        assert(!freq_qos_request_active(&freq_min_request[p]));
        assert(!freq_qos_request_active(&freq_max_request[p]));
    }
    for (int cpu = 0; cpu < 8; cpu++) assert(cpu_mapping_policy[cpu] == -1);
    for (int p = 0; p < 12; p++) {
        assert(!policies_test[p].refs);
        assert(!policies_test[p].constraints.min_freq.head);
        assert(!policies_test[p].constraints.max_freq.head);
    }
}
static void setup(int num, bool interleaved)
{
    remove_all_procs();
    phcc_cleanup_policies();
    check_clean();
    fake_current = NULL;
    memset(&default_pid, 0, sizeof(default_pid));
    memset(&default_task, 0, sizeof(default_task));
    default_task.tgid = &default_pid;
    default_pid.alive = true;
    live_pid_refs = 0;
    memset(policies_test, 0, sizeof(policies_test));
    memset(cpu_policies, 0, sizeof(cpu_policies));
    memset(masks_test, 0, sizeof(masks_test));
    memset(tables_test, 0, sizeof(tables_test));
    nr_cpu_ids = num > 2 ? num : 8;
    for (int p = 0; p < num; p++) {
        policies_test[p].freq_table = tables_test[p];
        policies_test[p].related_cpus = &masks_test[p];
        policies_test[p].constraints.min_freq.is_min = true;
        policies_test[p].constraints.max_freq.target_value = INT_MAX;
        tables_test[p][0].frequency = 500000;
        tables_test[p][1].frequency = p ? 2300000 : 1800000;
        tables_test[p][2].frequency = 0; /* invalid OPP skipped */
        tables_test[p][3].frequency = 1000000;
        tables_test[p][4].frequency = UINT_MAX;
    }
    if (num) for (int cpu = 0; cpu < nr_cpu_ids; cpu++) {
        int p = num == 2 ? (interleaved ? cpu % 2 : cpu / 4) : cpu % num;
        cpu_policies[cpu] = &policies_test[p];
        masks_test[p].bits |= UINT64_C(1) << cpu;
    }
    alloc_calls = fail_alloc_at = qos_add_calls = fail_add_at = 0;
    qos_update_calls = fail_update_at = min_positive_adds = 0;
    proc_calls = proc_live = fail_proc_at = proc_drains = 0;
    perfmgr_legacy_root = &roots_test[0]; perfmgr_cpu_ctrl_root = &roots_test[1];
}
static ssize_t pair(const char *s) { return perfmgr_perfserv_freq_pair_proc_write(NULL, s, strlen(s), NULL); }
static ssize_t core(const char *s) { return perfmgr_perfserv_freq_proc_write(NULL, s, strlen(s), NULL); }
static void consistent(void)
{
    for (int p = 0; p < policy_num; p++) {
        assert(freq_min_request[p].pnode.prio == policy_freq_to_set[p].min);
        assert(freq_max_request[p].pnode.prio == policy_freq_to_set[p].max);
    }
    for (int cpu = 0; cpu < 8; cpu++) if (cpu_mapping_policy[cpu] >= 0) {
        int p = cpu_mapping_policy[cpu];
        assert(core_freq_to_set[cpu].min == policy_freq_to_set[p].min);
        assert(core_freq_to_set[cpu].max == policy_freq_to_set[p].max);
    }
}
static void test_init(void)
{
    for (int topology = 0; topology < 2; topology++) {
        setup(2, topology);
        assert(!powerhal_cpu_ctrl_init());
        assert(policy_num == 2 && qos_add_calls == 4 && proc_live == 4);
        for (int cpu = 0; cpu < 8; cpu++) assert(cpu_mapping_policy[cpu] == (topology ? cpu % 2 : cpu / 4));
        consistent();
    }
    for (int fail = 1; fail <= 2; fail++) {
        setup(2, true); fail_alloc_at = fail;
        assert(powerhal_cpu_ctrl_init() == -ENOMEM && !proc_calls);
        check_clean();
    }
    for (int fail = 1; fail <= 4; fail++) {
        setup(2, true); fail_add_at = fail;
        assert(powerhal_cpu_ctrl_init() == -EIO && !proc_calls);
        check_clean();
    }
    for (int fail = 1; fail <= 4; fail++) {
        setup(2, true); fail_proc_at = fail;
        assert(powerhal_cpu_ctrl_init() == -ENOMEM && !proc_live);
        assert(proc_drains == (fail > 2 ? fail - 2 : 0));
        check_clean();
    }
    for (int parent = 0; parent < 2; parent++) {
        setup(2, true);
        if (parent) perfmgr_cpu_ctrl_root = NULL; else perfmgr_legacy_root = NULL;
        assert(powerhal_cpu_ctrl_init() == -ENOMEM && !proc_calls);
        check_clean();
    }
    setup(0, false); assert(powerhal_cpu_ctrl_init() == -ENODEV && !proc_calls); check_clean();
    setup(11, false); assert(powerhal_cpu_ctrl_init() == -E2BIG && !proc_calls); check_clean();
    setup(2, true); policies_test[1].freq_table = NULL;
    assert(powerhal_cpu_ctrl_init() == -EINVAL && !proc_calls); check_clean();
    setup(2, true); tables_test[1][0].frequency = UINT_MAX;
    assert(powerhal_cpu_ctrl_init() == -EINVAL && !proc_calls); check_clean();
    setup(10, false); assert(!powerhal_cpu_ctrl_init());
    assert(policy_num == 10 && qos_add_calls == 20);
    assert(pair("0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0") > 0);
    consistent();
    setup(2, true); cpu_policies[7] = NULL; masks_test[1].bits &= ~(UINT64_C(1) << 7);
    assert(!powerhal_cpu_ctrl_init());
    assert(cpu_mapping_policy[7] == -1 && core("7 0 0") == -EINVAL);
    /* Native add returns 1 when adding min=0 over an existing min=-2 request. */
    setup(2, true);
    struct freq_qos_request other = {0};
    assert(freq_qos_add_request(&policies_test[0].constraints, &other, FREQ_QOS_MIN, -2) == 1);
    min_positive_adds = 0; qos_add_calls = 0;
    assert(!powerhal_cpu_ctrl_init());
    assert(min_positive_adds == 1 && qos_add_calls == 4);
    assert(freq_qos_request_active(&freq_max_request[0]));
    assert(freq_qos_remove_request(&other) >= 0);
    puts("PASS init: topology, positive min add, allocation/add failures, missing/empty/excess policies, all four mandatory proc failures, both absent vendor parents; callbacks drain before QoS/table unwind");
}
static void test_writes(void)
{
    setup(2, true); assert(!powerhal_cpu_ctrl_init());
    assert(pair("2000000 -1 -1 -1") > 0);
    assert(policy_freq_to_set[0].min == 1800000 && policy_freq_to_set[0].max == 1800000);
    assert(policy_freq_to_set[1].min == 0 && policy_freq_to_set[1].max == 2300000);
    assert(pair("-2147483648 2147483647 0 0") > 0);
    assert(policy_freq_to_set[0].min == 0 && policy_freq_to_set[0].max == 1800000);
    assert(pair("1500000 1800000 1600000 2300000") > 0);
    assert(pair("100000 500000 200000 600000") > 0); /* lower min before max */
    consistent();
    assert(core("3 1200000 0") > 0);
    assert(policy_freq_to_set[1].min == 1200000 && policy_freq_to_set[1].max == 2300000);
    assert(core("3 0 0") > 0);
    assert(policy_freq_to_set[1].min == 0 && policy_freq_to_set[1].max == 2300000);
    const char *bad_pairs[] = {"", " ", "0", "0 0", "0 0 0", "0 0 0 0 0 0", "1 0 x 0", "2147483648 0 0 0", "1000000 500000 0 0", "0 0 0 0 junk"};
    for (size_t i = 0; i < ARRAY_SIZE(bad_pairs); i++) assert(pair(bad_pairs[i]) == -EINVAL);
    const char *bad_cores[] = {"8 0 0", "-1 0 0", "0 -1 0", "0 0 -1", "0 2000000 0", "0 1000000 500000", "0 0", "0 0 0 1", "999999999999 0 0"};
    for (size_t i = 0; i < ARRAY_SIZE(bad_cores); i++) assert(core(bad_cores[i]) == -EINVAL);
    char nul[] = "0 0 0 0\0junk";
    assert(perfmgr_perfserv_freq_pair_proc_write(NULL, nul, sizeof(nul) - 1, NULL) == -EINVAL);
    char large[PAGE_SIZE + 1]; memset(large, ' ', sizeof(large));
    assert(perfmgr_perfserv_freq_pair_proc_write(NULL, large, PAGE_SIZE, NULL) == -EINVAL);
    char many[100] = "0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0";
    assert(pair(many) == -EINVAL);
    assert(pair(" \t0\n0\r 0 0 \n") > 0);
    consistent();
    puts("PASS writes: native clamp/release, legacy shared-policy mirror/release, lowering interval, malformed/overflow/too-many/NUL/PAGE_SIZE inputs");
}
static void test_rollback(void)
{
    for (int fail = 1; fail <= 4; fail++) {
        setup(2, true); assert(!powerhal_cpu_ctrl_init());
        assert(pair("100000 1500000 200000 2000000") > 0);
        qos_update_calls = 0; fail_update_at = fail;
        assert(pair("300000 1200000 400000 1700000") == -EIO);
        assert(policy_freq_to_set[0].min == 100000 && policy_freq_to_set[0].max == 1500000);
        assert(policy_freq_to_set[1].min == 200000 && policy_freq_to_set[1].max == 2000000);
        consistent();
    }
    for (int fail = 1; fail <= 2; fail++) {
        setup(2, true); assert(!powerhal_cpu_ctrl_init());
        assert(core("2 1600000 1800000") > 0);
        qos_update_calls = 0; fail_update_at = fail;
        assert(core("2 200000 500000") == -EIO);
        assert(policy_freq_to_set[0].min == 1600000 && policy_freq_to_set[0].max == 1800000);
        consistent();
    }
    puts("PASS rollback: all four pair update failure positions and both legacy decreasing-interval failure positions restore requests and readback");
}
static void test_independence(void)
{
    setup(2, true); assert(!powerhal_cpu_ctrl_init());
    struct freq_qos_request thermal = {0}, boost = {0};
    assert(freq_qos_add_request(&policies_test[0].constraints, &thermal, FREQ_QOS_MAX, 900000) >= 0);
    assert(freq_qos_add_request(&policies_test[0].constraints, &boost, FREQ_QOS_MIN, 1000000) >= 0);
    assert(pair("1600000 -1 -1 -1") > 0);
    assert(freq_min_request[0].pnode.prio == 1600000);
    assert(freq_max_request[0].pnode.prio == 1800000);
    assert(policies_test[0].constraints.max_freq.target_value == 900000);
    assert(pair("-1 -1 -1 -1") > 0);
    assert(policies_test[0].constraints.min_freq.target_value == 1000000);
    assert(policies_test[0].constraints.max_freq.target_value == 900000);
    assert(freq_qos_remove_request(&thermal) >= 0);
    assert(freq_qos_remove_request(&boost) >= 0);
    assert(policies_test[0].constraints.min_freq.target_value == 0);
    assert(policies_test[0].constraints.max_freq.target_value == 1800000);
    consistent();
    puts("PASS independence: external min boost/max thermal requests remain independent, own release does not overwrite or latch their aggregate");
}
static struct sim_proc writer_procs[4];
static void *writer(void *arg)
{
    uintptr_t id = (uintptr_t)arg;
    sim_enter(&writer_procs[id]);
    for (int i = 0; i < 10000; i++) {
        if (id & 1) assert(pair(i & 1 ? "100000 1500000 200000 2000000" : "-1 -1 -1 -1") > 0);
        else assert(core(i & 1 ? "3 400000 1700000" : "2 0 0") > 0);
        struct seq_file m = {0};
        assert(!perfmgr_perfserv_freq_pair_proc_show(&m, NULL));
        assert(m.used && m.used < sizeof(m.text));
    }
    fake_current = NULL;
    return NULL;
}
static void test_clients(void)
{
    static struct sim_proc a, b, c, procs[17];

    setup(2, true); assert(!powerhal_cpu_ctrl_init());
    sim_init(&a); sim_init(&b); sim_init(&c);

    sim_enter(&a);
    assert(pair("1500000 1800000 -1 -1") > 0);
    assert(a.pid.refs == 1 && live_pid_refs == 1);
    assert(policy_freq_to_set[0].min == 1500000 && policy_freq_to_set[0].max == 1800000);
    assert(policy_freq_to_set[1].min == 0 && policy_freq_to_set[1].max == 2300000);
    sim_enter(&b);
    assert(core("2 300000 1600000") > 0);
    assert(live_pid_refs == 2);
    assert(policy_freq_to_set[0].min == 1500000);
    assert(policy_freq_to_set[0].max == 1600000);
    consistent();
    assert(core("2 0 0") > 0);
    assert(policy_freq_to_set[0].min == 1500000 && policy_freq_to_set[0].max == 1800000);
    assert(core("3 1100000 1500000") > 0);
    assert(policy_freq_to_set[0].min == 1500000);
    assert(policy_freq_to_set[1].min == 1100000 && policy_freq_to_set[1].max == 1500000);
    consistent();
    sim_enter(&a);
    assert(pair("-1 -1 -1 -1") > 0);
    assert(policy_freq_to_set[0].min == 0 && policy_freq_to_set[0].max == 1800000);
    assert(policy_freq_to_set[1].min == 1100000 && policy_freq_to_set[1].max == 1500000);
    assert(core("3 0 0") > 0);
    assert(policy_freq_to_set[1].min == 1100000 && policy_freq_to_set[1].max == 1500000);
    consistent();
    sim_enter(&b);
    assert(pair("-1 -1 -1 -1") > 0);
    assert(policy_freq_to_set[1].min == 0 && policy_freq_to_set[1].max == 2300000);
    consistent();

    sim_enter(&a);
    assert(pair("1600000 1800000 -1 -1") > 0);
    sim_enter(&b);
    assert(core("2 200000 500000") > 0);
    assert(policy_freq_to_set[0].min == 500000 && policy_freq_to_set[0].max == 500000);
    consistent();
    assert(core("2 0 0") > 0);
    assert(policy_freq_to_set[0].min == 1600000 && policy_freq_to_set[0].max == 1800000);
    consistent();

    sim_kill(&a);
    assert(a.pid.refs == 1);
    {
        struct seq_file m = {0};
        assert(!perfmgr_perfserv_freq_pair_proc_show(&m, NULL) && m.used);
        assert(strstr(m.text, "0 1800000 0 2300000") == m.text);
    }
    assert(a.pid.refs == 0 && live_pid_refs == 1);
    assert(policy_freq_to_set[0].min == 0 && policy_freq_to_set[0].max == 1800000);
    consistent();
    sim_enter(&c);
    assert(core("2 0 700000") > 0);
    assert(policy_freq_to_set[0].max == 700000);
    sim_kill(&c);
    assert(c.pid.refs == 1);
    sim_enter(&b);
    assert(core("2 0 0") > 0);
    assert(c.pid.refs == 0 && live_pid_refs == 1);
    assert(policy_freq_to_set[0].max == 1800000);
    consistent();

    setup(2, true); assert(!powerhal_cpu_ctrl_init());
    for (int i = 0; i < 17; i++) sim_init(&procs[i]);
    for (int i = 0; i < 16; i++) {
        sim_enter(&procs[i]);
        assert(core("2 100000 0") > 0);
    }
    sim_enter(&procs[16]);
    assert(core("2 100000 0") == -EBUSY);
    assert(procs[16].pid.refs == 0);
    assert(policy_freq_to_set[0].min == 100000);
    sim_kill(&procs[5]);
    assert(core("2 100000 0") > 0);
    assert(procs[5].pid.refs == 0 && procs[16].pid.refs == 1);
    consistent();
    puts("PASS clients: per-process min/max aggregation, independent release, cap precedence, dead-writer reap on read/write, slot exhaustion/reuse");
}
static void test_concurrency_and_fuzz(void)
{
    setup(2, true); assert(!powerhal_cpu_ctrl_init());
    pthread_t threads[4];
    for (int i = 0; i < 4; i++) sim_init(&writer_procs[i]);
    for (uintptr_t i = 0; i < 4; i++) assert(!pthread_create(&threads[i], NULL, writer, (void *)i));
    for (int i = 0; i < 4; i++) assert(!pthread_join(threads[i], NULL));
    assert(live_pid_refs == 4);
    consistent();
    unsigned int seed = 12345;
    char input[512];
    for (int i = 0; i < 50000; i++) {
        size_t n = rand_r(&seed) % sizeof(input);
        for (size_t j = 0; j < n; j++) input[j] = (char)(rand_r(&seed) % 128);
        perfmgr_perfserv_freq_pair_proc_write(NULL, input, n, NULL);
        perfmgr_perfserv_freq_proc_write(NULL, input, n, NULL);
    }
    consistent();
    puts("PASS concurrency/fuzz: four threads, 40,000 mixed native/legacy writes plus locked reads; 50,000 bounded byte inputs to both parsers");
}
int main(void)
{
    test_init(); test_writes(); test_rollback(); test_independence(); test_clients(); test_concurrency_and_fuzz();
    remove_all_procs(); phcc_cleanup_policies(); check_clean();
    puts("ALL TESTS PASSED (userspace extraction, not hardware validation)");
    return 0;
}
