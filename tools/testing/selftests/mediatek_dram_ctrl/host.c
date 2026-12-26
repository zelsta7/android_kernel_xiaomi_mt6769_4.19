// SPDX-License-Identifier: GPL-2.0
/* Host services only; production implementation is inserted without rewrites. */
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#define THIS_MODULE NULL
#define GFP_KERNEL 0
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define __stringify(x) #x
#define READ_ONCE(x) __atomic_load_n(&(x), __ATOMIC_RELAXED)
#define WRITE_ONCE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELAXED)
#define pr_debug(...) do { } while (0)
#define DEFINE_MUTEX(name) pthread_mutex_t name = PTHREAD_MUTEX_INITIALIZER
#define mutex_lock(p) assert(!pthread_mutex_lock(p))
#define mutex_unlock(p) assert(!pthread_mutex_unlock(p))
#define of_match_ptr(x) (x)
/* This is the existing MTK request release default, NOT an OPP invented here. */
#define MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE 16
#define MTK_PM_QOS_DDR_OPP 1
/* Host boundary fixture, not a platform OPP table or device claim. */
#define DDR_OPP_NUM 4
#define TYPE_LPDDR5 5
#define KIR_PERF 1

struct mtk_pm_qos_request { int active, value; char owner[20]; };
struct device_node { int qos, count; int perfs[4]; };
struct device { struct device_node *of_node; void *allocs[8]; int nalloc, performance; };
struct platform_device { struct device dev; void *data; int bound; };
struct inode { void *data; };
struct file { struct inode inode; };
struct seq_file { void *private; };
struct file_operations {
	void *owner;
	int (*open)(struct inode *, struct file *);
	ssize_t (*read)(struct file *, char *, size_t, loff_t *);
	loff_t (*llseek)(struct file *, loff_t, int);
	int (*release)(struct inode *, struct file *);
	ssize_t (*write)(struct file *, const char *, size_t, loff_t *);
};
struct proc_dir_entry {
	char name[32]; struct proc_dir_entry *parent;
	const struct file_operations *fops; void *data; bool removed;
};
struct of_device_id { const char *compatible; };
struct platform_driver {
	int (*probe)(struct platform_device *);
	int (*remove)(struct platform_device *);
	struct { const char *name; const struct of_device_id *of_match_table; } driver;
};
static struct proc_dir_entry root = { .name = "boost_ctrl" };
static struct proc_dir_entry *nodes[32];
static int nnode, proc_attempt, fail_proc, alloc_attempt, fail_alloc;
static int adds, removes, updates, active_requests, copy_fault;
static int reg_error, reg_calls, unreg_calls, probe_result;
static int publish_checks, drain_calls, vcore_value = -1;
static struct platform_driver *registered;
static struct platform_device *registration_device;
static void (*publication_hook)(const char *, void *);
static void (*drain_hook)(struct proc_dir_entry *);
static pthread_mutex_t drain_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t drain_cv = PTHREAD_COND_INITIALIZER;
static bool drain_entered, drain_continue;
static bool blocking_drain;

static void *PDE_DATA(struct inode *i) { return i->data; }
static struct inode *file_inode(struct file *f) { return &f->inode; }
static int single_open(struct file *f, int (*show)(struct seq_file *, void *), void *p)
{ struct seq_file s = { .private = p }; return show(&s, NULL); }
static ssize_t seq_read(struct file *f, char *s, size_t n, loff_t *p) { return 0; }
static loff_t seq_lseek(struct file *f, loff_t p, int w) { return p; }
static int single_release(struct inode *i, struct file *f) { return 0; }
static void seq_printf(struct seq_file *s, const char *fmt, ...) { }
static int copy_from_user(void *d, const void *s, size_t n)
{ if (copy_fault) return 1; memcpy(d, s, n); return 0; }
static int kstrtoint(const char *s, int base, int *value)
{
	char *end; long v;
	errno = 0; v = strtol(s, &end, base);
	if (errno || v > INT_MAX || v < INT_MIN) return -ERANGE;
	if (s == end || (*end && strcmp(end, "\n"))) return -EINVAL;
	*value = v; return 0;
}
static void mtk_pm_qos_add_request(struct mtk_pm_qos_request *q, int cls, int v)
{ assert(!q->active); q->active = 1; q->value = v; adds++; active_requests++; }
static void mtk_pm_qos_update_request(struct mtk_pm_qos_request *q, int v)
{ assert(q->active); q->value = v; updates++; }
static void mtk_pm_qos_remove_request(struct mtk_pm_qos_request *q)
{ assert(q->active); q->active = 0; removes++; active_requests--; }
static int mtk_dramc_get_ddr_type(void) { return TYPE_LPDDR5; }
static int vcorefs_request_dvfs_opp(int k, int value) { vcore_value = value; return 0; }
static int dev_pm_genpd_set_performance_state(struct device *d, int state)
{ d->performance = state; return 0; }
static int of_count_phandle_with_args(struct device_node *n, const char *s, void *v)
{ return n->count; }
static int dvfsrc_get_required_opp_performance_state(struct device_node *n, int i)
{ assert(i >= 0 && i < n->count); return n->perfs[i]; }
static bool of_device_is_compatible(struct device_node *n, const char *s)
{ return n->qos; }
static void *devm_kzalloc(struct device *d, size_t n, int flags)
{
	void *p;
	if (++alloc_attempt == fail_alloc) return NULL;
	assert(d->nalloc < 8); p = calloc(1, n); assert(p);
	d->allocs[d->nalloc++] = p; return p;
}
static void release_device(struct platform_device *d)
{
	for (int i = 0; i < d->dev.nalloc; i++) free(d->dev.allocs[i]);
	d->dev.nalloc = 0;
}
static void platform_set_drvdata(struct platform_device *d, void *p) { d->data = p; }
static void *platform_get_drvdata(struct platform_device *d) { return d->data; }
static struct proc_dir_entry *new_proc(const char *name, struct proc_dir_entry *parent,
		const struct file_operations *fops, void *data)
{
	assert(parent && !parent->removed);
	if (++proc_attempt == fail_proc) return NULL;
	for (int i = 0; i < nnode; i++)
		assert(nodes[i]->removed || nodes[i]->parent != parent || strcmp(nodes[i]->name, name));
	assert(nnode < 32);
	struct proc_dir_entry *p = calloc(1, sizeof(*p)); assert(p);
	snprintf(p->name, sizeof(p->name), "%s", name);
	p->parent = parent; p->data = data; p->fops = fops; nodes[nnode++] = p;
	if (publication_hook) publication_hook(name, data);
	return p;
}
static struct proc_dir_entry *proc_mkdir(const char *n, struct proc_dir_entry *p)
{ return new_proc(n, p, NULL, NULL); }
static struct proc_dir_entry *proc_create_data(const char *n, int mode,
	struct proc_dir_entry *p, const struct file_operations *fops, void *data)
{ return new_proc(n, p, fops, data); }
static struct proc_dir_entry *proc_create(const char *n, int mode,
	struct proc_dir_entry *p, const struct file_operations *fops)
{ return proc_create_data(n, mode, p, fops, NULL); }
static bool descendant(struct proc_dir_entry *p, struct proc_dir_entry *dir)
{ while (p && p != &root) { if (p == dir) return true; p = p->parent; } return false; }
static void proc_remove(struct proc_dir_entry *p)
{
	if (!p) return;
	assert(!p->removed); drain_calls++;
	if (blocking_drain) {
		pthread_mutex_lock(&drain_lock); drain_entered = true;
		pthread_cond_broadcast(&drain_cv);
		while (!drain_continue) pthread_cond_wait(&drain_cv, &drain_lock);
		pthread_mutex_unlock(&drain_lock);
	}
	if (drain_hook) drain_hook(p);
	for (int i = 0; i < nnode; i++)
		if (!nodes[i]->removed && descendant(nodes[i], p)) nodes[i]->removed = true;
}
static int platform_driver_register(struct platform_driver *d)
{
	reg_calls++; assert(!registered);
	if (reg_error) return reg_error;
	registered = d;
	if (registration_device) {
		probe_result = d->probe(registration_device);
		registration_device->bound = !probe_result;
		if (probe_result) release_device(registration_device);
	}
	/* Real driver registration does not propagate individual probe errors. */
	return 0;
}
static void platform_driver_unregister(struct platform_driver *d)
{
	assert(registered == d); unreg_calls++;
	if (registration_device && registration_device->bound) {
		d->remove(registration_device); registration_device->bound = 0;
		release_device(registration_device);
	}
	registered = NULL;
}

enum pid_type { PIDTYPE_PID = 0 };
struct pid { int refs; bool alive; };
static struct pid default_pid = { .alive = true };
struct task_struct { struct pid *tgid; };
static struct task_struct default_task = { .tgid = &default_pid };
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

/* PROC_MACROS */
/* PRODUCTION_C */

static void assert_clean(void)
{
	assert(!registered && !dram_driver_registered && !dram_proc_parent && !dram_owner);
	assert(!live_pid_refs);
	assert(!active_requests && adds == removes);
	assert(vcore_value >= -1);
#ifdef MTK_K14_DRM_BOOST
	assert(!dram_fallback_owned && !dram_fallback_dir);
#endif
	for (int i = 0; i < nnode; i++) assert(nodes[i]->removed);
}
static void reset(void)
{
	assert_clean();
	for (int i = 0; i < nnode; i++) free(nodes[i]);
	nnode = proc_attempt = fail_proc = alloc_attempt = fail_alloc = 0;
	adds = removes = updates = active_requests = copy_fault = 0;
	reg_error = reg_calls = unreg_calls = publish_checks = drain_calls = 0;
	registered = NULL; registration_device = NULL; publication_hook = NULL; drain_hook = NULL;
	blocking_drain = drain_entered = drain_continue = false;
}
static void check_publication(const char *name, void *data)
{
	struct mtk_dram_ctrl *d = data;
	publish_checks++;
	if (d) {
		assert(dram_owner == d && d->dev && d->curr_opp == d->num_perf);
		assert(!d->qos_ctrl || d->ddr_request.active);
	} else if (!strcmp(name, "dram_ctrl") && dram_owner) {
		assert(!dram_owner->qos_ctrl || dram_owner->ddr_request.active);
	}
#ifdef MTK_K14_DRM_BOOST
	else {
		assert(dram_fallback_owned);
#ifdef MTK_QOS_SUPPORT
		assert(emi_request.active && emi_request_lp5.active && emi_request_lp5_hfr.active);
		assert(ddr_now == -1 && ddr_lp5_now == -1 && ddr_lp5_hfr_now == -1);
		assert(hfr_fps == 66 && emi_opp == DDR_OPP_NUM - 1);
#endif
	}
#endif
}
static ssize_t write_node(struct proc_dir_entry *p, const char *text)
{
	struct file f = { .inode.data = p->data }; loff_t pos = 0;
	assert(p->fops && p->fops->write && !p->removed);
	return p->fops->write(&f, text, strlen(text), &pos);
}
static struct proc_dir_entry *find_node(const char *name)
{
	for (int i = 0; i < nnode; i++)
		if (!nodes[i]->removed && !strcmp(nodes[i]->name, name)) return nodes[i];
	return NULL;
}
static ssize_t write_node_as(struct sim_proc *p, struct proc_dir_entry *node, const char *text)
{
	sim_enter(p);
	return write_node(node, text);
}
static void show_node(struct proc_dir_entry *node)
{
	struct file f = { .inode.data = node->data };
	assert(node->fops && node->fops->open && !node->fops->open(&f.inode, &f));
}
static void callback_during_drain(struct proc_dir_entry *dir)
{
	struct proc_dir_entry *p = find_node("ddr");
	if (p && descendant(p, dir)) {
		struct file f = { .inode.data = p->data };
		assert(!p->fops->open(&f.inode, &f));
		assert(write_node(p, "-1") == 2);
		assert(!p->fops->release(&f.inode, &f));
	}
}
static void *exit_thread(void *unused) { dram_ctrl_exit(); return NULL; }
static void check_blocking_exit(int expected_requests)
{
	pthread_t thread;
	blocking_drain = true; drain_hook = callback_during_drain;
	assert(!pthread_create(&thread, NULL, exit_thread, NULL));
	pthread_mutex_lock(&drain_lock);
	while (!drain_entered) pthread_cond_wait(&drain_cv, &drain_lock);
	assert(active_requests == expected_requests);
	/* DTS fops do not take the owner lock; fallback DFRC does. */
	struct proc_dir_entry *ddr = find_node("ddr");
	if (ddr) assert(write_node(ddr, "-1") == 2);
	if (!dram_owner) dram_ctl_update_dfrc_fps(90);
	drain_continue = true; pthread_cond_broadcast(&drain_cv);
	pthread_mutex_unlock(&drain_lock);
	assert(!pthread_join(thread, NULL)); assert_clean();
}
static struct device_node dt = { .qos = 1, .count = 3, .perfs = { 2, 1, 0 } };
static struct platform_device device(void)
{ return (struct platform_device) { .dev.of_node = &dt }; }

static void test_entry_errors(void)
{
	reset(); assert(dram_ctrl_init(NULL) == -EINVAL); assert(!reg_calls); assert_clean();
	reg_error = -EIO; assert(dram_ctrl_init(&root) == -EIO);
	assert(reg_calls == 1 && !unreg_calls && !proc_attempt); assert_clean();
	dram_ctrl_exit(); assert(!unreg_calls); assert_clean();
	struct platform_device d = device();
	assert(mtk_dram_ctrl_probe(&d) == -ENODEV); assert(!alloc_attempt); assert_clean();
}
static void test_dts(void)
{
	reset(); struct platform_device d = device(), second = device();
	registration_device = &d; publication_hook = check_publication;
	assert(!dram_ctrl_init(&root) && !probe_result);
	assert(d.data && active_requests == 1 && proc_attempt == 2 && publish_checks == 2);
	assert(mtk_dram_ctrl_probe(&second) == -EBUSY && !second.data);
	assert(dram_ctrl_init(&root) == -EBUSY && reg_calls == 1);
	struct mtk_dram_ctrl *state = d.data;
	struct proc_dir_entry *ddr = find_node("ddr");
	assert(write_node(ddr, "0") == 1 && state->ddr_request.value == 2);
	assert(write_node(ddr, "2") == 1 && state->ddr_request.value == 0);
	assert(write_node(ddr, "-1") == 2 && state->ddr_request.value == MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE);
	assert(write_node(ddr, "3") == 1 && state->ddr_request.value == MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE);
	assert(state->curr_opp == 3);
	assert(write_node(ddr, "bad") == -EINVAL);
	copy_fault = 1; assert(write_node(ddr, "1") == -EFAULT); copy_fault = 0;
	check_blocking_exit(1); dram_ctrl_exit(); assert(unreg_calls == 1); assert_clean();
}
static void test_dts_faults(void)
{
	for (int kind = 0; kind < 2; kind++) for (int fault = 1; fault <= 2; fault++) {
		reset(); struct platform_device d = device();
		/* Probe directly with a live parent, before fallback can be selected. */
		dram_proc_parent = &root;
		if (kind) fail_proc = fault; else fail_alloc = fault;
		assert(mtk_dram_ctrl_probe(&d) == -ENOMEM && !d.data);
		assert(!dram_owner && !active_requests && adds == removes);
		for (int i = 0; i < nnode; i++) assert(nodes[i]->removed);
		release_device(&d); dram_proc_parent = NULL; assert_clean();
	}
}
static void test_genpd_and_rebind(void)
{
	reset(); struct device_node genpd = dt; genpd.qos = 0;
	struct platform_device d = device(), next = device(); d.dev.of_node = &genpd;
	registration_device = &d; assert(!dram_ctrl_init(&root));
	assert(!active_requests);
	assert(write_node(find_node("ddr"), "0") == 1 && d.dev.performance == 2);
	assert(write_node(find_node("ddr"), "-1") == 2 && d.dev.performance == 0);
	assert(!mtk_dram_ctrl_remove(&d)); d.bound = 0; release_device(&d);
	assert(!d.data && !dram_owner);
	assert(!mtk_dram_ctrl_probe(&next) && next.data);
	assert(active_requests == 1);
	assert(!mtk_dram_ctrl_remove(&next)); release_device(&next);
	dram_ctrl_exit(); assert_clean();
}
static void test_empty_opps(void)
{
	reset(); struct device_node empty = dt; empty.count = -ENOENT;
	struct platform_device d = device(); d.dev.of_node = &empty;
	registration_device = &d; assert(!dram_ctrl_init(&root));
	struct mtk_dram_ctrl *state = d.data;
	assert(state->num_perf == 0 && !state->perfs && state->curr_opp == 0);
	assert(write_node(find_node("ddr"), "0") == 1);
	assert(state->ddr_request.value == MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE);
	dram_ctrl_exit(); assert_clean();
}
#ifdef MTK_K14_DRM_BOOST
static int fallback_nodes(void)
{
	int count = 2;
#ifdef MTK_QOS_SUPPORT
	count += 3;
#endif
#ifdef VCORE_DVFS_OPP_SUPPORT
	count++;
#endif
	return count;
}
static void test_fallback(void)
{
	reset(); publication_hook = check_publication;
	dram_ctl_update_dfrc_fps(60); assert(!updates);
	assert(!dram_ctrl_init(&root));
	assert(proc_attempt == fallback_nodes() && publish_checks == fallback_nodes());
	struct platform_device late = device(); assert(mtk_dram_ctrl_probe(&late) == -EBUSY);
	assert(dram_ctrl_init(&root) == -EBUSY);
#ifdef MTK_QOS_SUPPORT
	assert(active_requests == 3);
	assert(write_node(find_node("ddr"), "0") == 1 && emi_request.value == 0);
	assert(write_node(find_node("ddr"), "-1") == 2 && emi_request.value == -1);
	assert(write_node(find_node("ddr"), "3") == 1 && emi_request.value == 3);
	int prior = updates;
	assert(write_node(find_node("ddr"), "4") == -1 && updates == prior);
	assert(write_node(find_node("ddr_lp5"), "-1") == 2);
	assert(write_node(find_node("ddr_lp5_hfr"), "-1") == 2);
#ifdef CONFIG_MEDIATEK_DRAMC
	assert(write_node(find_node("ddr_lp5"), "1") == 1);
	dram_ctl_update_dfrc_fps(60); assert(emi_request_lp5.value == 1);
	assert(write_node(find_node("ddr_lp5_hfr"), "2") == 1);
	dram_ctl_update_dfrc_fps(90); assert(emi_request_lp5_hfr.value == 2);
#endif
	check_blocking_exit(3);
#else
#ifdef VCORE_DVFS_OPP_SUPPORT
	assert(write_node(find_node("vcore"), "2") == 1 && vcore_value == 2);
#endif
	check_blocking_exit(0);
#ifdef VCORE_DVFS_OPP_SUPPORT
	assert(vcore_value == -1);
#endif
#endif
	int prior_updates = updates; dram_ctl_update_dfrc_fps(120);
	assert(updates == prior_updates); assert_clean();
}
static void test_fallback_faults(void)
{
	for (int fault = 1; fault <= fallback_nodes(); fault++) {
		reset(); fail_proc = fault; publication_hook = check_publication;
		struct proc_dir_entry *parent = calloc(1, sizeof(*parent)); assert(parent);
		snprintf(parent->name, sizeof(parent->name), "temporary_parent");
		assert(dram_ctrl_init(parent) == -ENOMEM);
		assert(reg_calls == 1 && unreg_calls == 1); assert_clean();
		/* Parent may disappear as soon as init returns an error. */
		free(parent);
		struct platform_device d = device(); assert(mtk_dram_ctrl_probe(&d) == -ENODEV);
		fail_proc = 0; publication_hook = NULL;
		assert(!dram_ctrl_init(&root)); dram_ctrl_exit(); assert_clean();
	}
	/* Real register success + probe failure must not leak its request. */
	reset(); struct platform_device d = device(); registration_device = &d;
	fail_proc = 2; assert(!dram_ctrl_init(&root));
	assert(probe_result == -ENOMEM && !d.data && dram_fallback_owned);
	dram_ctrl_exit(); assert_clean();
}
#endif
static void test_dts_clients(void)
{
	static struct sim_proc a, b;

	reset(); struct platform_device d = device();
	registration_device = &d; assert(!dram_ctrl_init(&root) && !probe_result);
	struct mtk_dram_ctrl *state = d.data;
	struct proc_dir_entry *ddr = find_node("ddr");
	sim_init(&a); sim_init(&b);

	/* perfs fixture is {2,1,0}: val 0 is strongest state 2, val 2 state 0. */
	assert(write_node_as(&a, ddr, "0") == 1 && state->ddr_request.value == 2);
	assert(a.pid.refs == 1 && live_pid_refs == 1);
	assert(write_node_as(&b, ddr, "2") == 1);
	assert(state->ddr_request.value == 0 && state->curr_opp == 2);
	assert(write_node_as(&b, ddr, "-1") == 2);
	assert(state->ddr_request.value == 2 && state->curr_opp == 0);
	sim_kill(&a);
	assert(a.pid.refs == 1);
	show_node(ddr);
	assert(a.pid.refs == 0 && live_pid_refs == 1);
	assert(state->ddr_request.value == MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE);
	sim_kill(&b);
	dram_ctrl_exit(); assert(unreg_calls == 1); assert_clean();
}
#ifdef MTK_K14_DRM_BOOST
#ifdef MTK_QOS_SUPPORT
static void test_fallback_clients(void)
{
	static struct sim_proc a, b, procs[17];

	reset(); assert(!dram_ctrl_init(&root));
	struct proc_dir_entry *ddr = find_node("ddr");
	sim_init(&a); sim_init(&b);
	assert(write_node_as(&a, ddr, "1") == 1 && emi_request.value == 1 && ddr_now == 1);
	assert(write_node_as(&b, ddr, "2") == 1 && emi_request.value == 1 && ddr_now == 1);
	assert(write_node_as(&a, ddr, "-1") == 2 && emi_request.value == 2 && ddr_now == 2);
	sim_kill(&b);
	show_node(ddr);
	assert(b.pid.refs == 0 && emi_request.value == -1 && ddr_now == -1);
	dram_ctrl_exit(); assert_clean();

	reset(); assert(!dram_ctrl_init(&root));
	ddr = find_node("ddr");
	for (int i = 0; i < 17; i++) sim_init(&procs[i]);
	for (int i = 0; i < 16; i++)
		assert(write_node_as(&procs[i], ddr, "1") == 1);
	assert(write_node_as(&procs[16], ddr, "1") == -EBUSY);
	assert(procs[16].pid.refs == 0);
	sim_kill(&procs[5]);
	assert(write_node_as(&procs[16], ddr, "1") == 1);
	assert(procs[5].pid.refs == 0 && procs[16].pid.refs == 1);
	dram_ctrl_exit(); assert_clean();
}
#endif
#endif
int main(void)
{
	test_entry_errors(); test_dts(); test_dts_faults(); test_genpd_and_rebind();
	test_empty_opps(); test_dts_clients();
#ifdef MTK_K14_DRM_BOOST
	test_fallback(); test_fallback_faults();
#ifdef MTK_QOS_SUPPORT
	test_fallback_clients();
#endif
#endif
	reset(); puts("PASS: actual C lifecycle/publication/QoS/fault-injection/rundown tests");
	return 0;
}
