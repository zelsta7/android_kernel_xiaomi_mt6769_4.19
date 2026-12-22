/* SPDX-License-Identifier: GPL-2.0 */
/* Userspace test doubles, not kernel spinlocks, sysfs, or hardware. */
#ifndef MEDIATEK_SCHEDUTIL_HOST_SHIM_H
#define MEDIATEK_SCHEDUTIL_HOST_SHIM_H

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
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
#define READ_ONCE(x) __atomic_load_n(&(x), __ATOMIC_RELAXED)
#define WRITE_ONCE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELAXED)
#define unlikely(x) (x)
#define smp_mb() __atomic_thread_fence(__ATOMIC_SEQ_CST)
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

struct cpufreq_policy {
	bool can_update;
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
	bool work_in_progress, limits_changed, need_freq_update;
};

struct kobject {
	int unused;
};

struct kobj_attribute {
	int unused;
};

struct sugov_ext {
	struct kobject kobj;
	struct sugov_policy *sg_policy;
};

static struct sugov_tunables *to_sugov_tunables(struct gov_attr_set *set)
{
	return container_of(set, struct sugov_tunables, attr_set);
}

static bool cpufreq_this_cpu_can_update(struct cpufreq_policy *policy)
{
	return policy->can_update;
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
