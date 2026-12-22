/* SPDX-License-Identifier: GPL-2.0 */
/* Userspace test doubles, not kernel spinlocks, sysfs, or hardware. */
#ifndef MEDIATEK_SCHEDUTIL_HOST_SHIM_H
#define MEDIATEK_SCHEDUTIL_HOST_SHIM_H

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

typedef int64_t s64;
typedef uint64_t u64;

#define NSEC_PER_USEC 1000L
#define min(a, b) ((a) < (b) ? (a) : (b))
#define min_t(t, a, b) min((t)(a), (t)(b))
#ifdef CONFIG_MTK_FPSGO_V3
/* Services/state for the extracted production FPSGO branches; no fake callbacks. */
static int fpsgo_up_rate_ns = -1, fpsgo_down_rate_ns = -1;
static void (*cpufreq_notifier_fp)(int cid, unsigned long freq);
#endif
#define max(a, b) ((a) > (b) ? (a) : (b))
#define clamp_val(v, lo, hi) min(max(v, lo), hi)
#define READ_ONCE(x) __atomic_load_n(&(x), __ATOMIC_RELAXED)
#define WRITE_ONCE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELAXED)
#define unlikely(x) (x)
#define smp_mb() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define xchg(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define raw_spin_lock(lock) assert(!pthread_mutex_lock(lock))
#define raw_spin_unlock(lock) assert(!pthread_mutex_unlock(lock))
#define mutex_lock(lock) assert(!pthread_mutex_lock(lock))
#define mutex_unlock(lock) assert(!pthread_mutex_unlock(lock))
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define raw_spin_lock_irqsave(lock, flags) do { \
	(flags) = 0; \
	assert(!pthread_mutex_lock(lock)); \
} while (0)
#define raw_spin_unlock_irqrestore(lock, flags) do { \
	(void)(flags); \
	assert(!pthread_mutex_unlock(lock)); \
} while (0)

struct list_head {
	struct list_head *next, *prev;
};

/* Test lists are populated before threads start and never changed concurrently. */
#define list_for_each_entry(pos, head, member) \
	for (struct list_head *n = (head)->next; \
	     n != (head) && \
	     ((pos) = container_of(n, struct sugov_policy, member), 1); \
	     n = n->next)

struct gov_attr_set {
	struct list_head policy_list;
};

struct sugov_tunables {
	struct gov_attr_set attr_set;
	unsigned int up_rate_limit_us, down_rate_limit_us;
};

struct kthread_work { int unused; };

struct kobject;
struct kobj_type {
	void (*release)(struct kobject *);
};

struct kobject {
	struct kobj_type *type;
};

#define CPUFREQ_TABLE_END (~1U)
#define CPUFREQ_ENTRY_INVALID (~0U)
struct cpufreq_frequency_table {
	unsigned int frequency;
};
/* Count actual extracted resolver/table access, not a replacement resolver. */
static unsigned long policy_table_walks, policy_table_entries, vendor_freq_reads;
#define cpufreq_for_each_valid_entry(pos, table) \
	for ((pos) = (table), policy_table_walks++; \
	     (pos)->frequency != CPUFREQ_TABLE_END; (pos)++, policy_table_entries++) \
		if ((pos)->frequency != CPUFREQ_ENTRY_INVALID)
#define cpufreq_for_each_valid_entry_idx(pos, table, idx) \
	for ((idx) = 0, (pos) = (table); (pos)->frequency != CPUFREQ_TABLE_END; (idx)++, (pos)++) \
		if ((pos)->frequency != CPUFREQ_ENTRY_INVALID)
#define CPUFREQ_TABLE_SORTED_ASCENDING 1
#define CPUFREQ_TABLE_SORTED_DESCENDING 2

struct cpufreq_policy {
	bool can_update;
	unsigned int cpu, min, max, cur;
	struct { unsigned int min_freq, max_freq; } cpuinfo;
	void *governor_data;
	struct cpufreq_frequency_table *freq_table;
	struct kobject kobj;
	unsigned int cpus;
	bool fast_switch_enabled;
	unsigned int cached_target_freq, cached_resolved_idx, freq_table_sorted;
};

struct sugov_policy {
	struct cpufreq_policy *policy;
	struct sugov_tunables *tunables;
	struct list_head tunables_hook;
	unsigned int ext_up_rate_limit_us, ext_down_rate_limit_us;
	bool ext_up_set, ext_down_set;
	pthread_mutex_t update_lock;
	u64 last_freq_update_time;
	s64 min_rate_limit_ns, up_rate_delay_ns, down_rate_delay_ns;
	unsigned int next_freq, cached_raw_freq, prev_cached_raw_freq;
#if defined(CONFIG_MACH_MT6768) && defined(CONFIG_MTK_TINYSYS_SSPM_SUPPORT) && \
	defined(CONFIG_NONLINEAR_FREQ_CTL)
	struct cpufreq_frequency_table *resolved_table;
	unsigned int resolved_raw_freq, resolved_min, resolved_max, resolved_freq;
#endif
	bool work_in_progress, limits_changed, need_freq_update;
	struct sugov_ext *ext;
	int irq_work;
	struct kthread_work work;
	pthread_mutex_t work_lock;
};

struct attribute {
	const char *name;
};

struct kobj_attribute {
	struct attribute attr;
	ssize_t (*show)(struct kobject *, struct kobj_attribute *, char *);
	ssize_t (*store)(struct kobject *, struct kobj_attribute *, const char *, size_t);
};

struct sugov_ext {
	struct kobject kobj;
	struct sugov_policy *sg_policy;
	struct kobj_attribute up_rate_limit_attr, down_rate_limit_attr;
};

static struct sugov_tunables *to_sugov_tunables(struct gov_attr_set *set)
{
	return container_of(set, struct sugov_tunables, attr_set);
}

static bool cpufreq_this_cpu_can_update(struct cpufreq_policy *policy)
{
	return policy->can_update;
}

static unsigned int resolver_result;
static unsigned int test_resolve_override(struct cpufreq_policy *policy,
					       unsigned int target)
{
	return resolver_result ? resolver_result : clamp_val(target, policy->min, policy->max);
}

struct cpufreq_driver {
	bool target_index;
	unsigned int (*resolve_freq)(struct cpufreq_policy *, unsigned int);
};
static struct cpufreq_driver test_driver = { .resolve_freq = test_resolve_override };
static struct cpufreq_driver *cpufreq_driver = &test_driver;
static int cpufreq_table_find_index_l(struct cpufreq_policy *, unsigned int);
/* Real sorted L lookup helpers are extracted. Core resolver only requests L. */
static int cpufreq_frequency_table_target(struct cpufreq_policy *p,
					  unsigned int f, unsigned int relation)
{
	assert(relation == 0);
	return cpufreq_table_find_index_l(p, f);
}

static struct cpufreq_frequency_table *vendor_table;
static unsigned int arch_cpu_cluster_id(unsigned int cpu) { return cpu == 6; }
enum mt_cpu_dvfs_id { MT_CPU_DVFS_LL, MT_CPU_DVFS_L };
struct mt_cpu_dvfs { int nr_opp_tbl; };
#define CPUFREQ_RELATION_L 0
#define CPUFREQ_RELATION_H 1

/* Driver fixtures are descending contiguous OPPs, as in the target driver. */
static struct mt_cpu_dvfs *id_to_cpu_dvfs(enum mt_cpu_dvfs_id id)
{
	static struct mt_cpu_dvfs dvfs;

	if (id > MT_CPU_DVFS_L)
		return NULL;
	dvfs.nr_opp_tbl = 0;
	while (vendor_table[dvfs.nr_opp_tbl].frequency != CPUFREQ_TABLE_END)
		dvfs.nr_opp_tbl++;
	return &dvfs;
}

static unsigned int cpu_dvfs_get_freq_by_idx(struct mt_cpu_dvfs *p, int idx)
{
	assert(idx >= 0 && idx < p->nr_opp_tbl);
	vendor_freq_reads++;
	return vendor_table[idx].frequency;
}

static unsigned int mt_cpufreq_get_freq_by_idx(enum mt_cpu_dvfs_id id, int idx)
{
	struct mt_cpu_dvfs *p = id_to_cpu_dvfs(id);
	assert(p);
	/* set_by_wfi's platform contract has16 OPPs; endpoint fixtures also work. */
	if (idx == 15)
		idx = p->nr_opp_tbl - 1;
	return cpu_dvfs_get_freq_by_idx(p, idx);
}

/* Relevant base-10 kstrtouint contract only; not the kernel parser itself. */
static int kstrtouint(const char *s, unsigned int base, unsigned int *result)
{
	unsigned long long value = 0;

	assert(base == 10);
	if (*s == '+')
		s++;
	if (*s < '0' || *s > '9')
		return -EINVAL;
	while (*s >= '0' && *s <= '9') {
		unsigned int digit = (unsigned int)(*s++ - '0');

		if (value > (UINT_MAX - digit) / 10ULL)
			return -ERANGE;
		value = value * 10 + digit;
	}
	if (*s == '\n')
		s++;
	if (*s)
		return -EINVAL;
	*result = (unsigned int)value;
	return 0;
}

#endif
