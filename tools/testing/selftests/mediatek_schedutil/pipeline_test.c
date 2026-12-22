// SPDX-License-Identifier: GPL-2.0
/* Execute production single/shared callbacks; scheduler/hardware APIs are doubles. */
#include "host_shim.h"
#include "lifecycle_shim.h"
#include "vendor_helpers.h"
#include "core_helpers.h"
#include "sugov_helpers.h"

struct update_util_data { int unused; };
struct sugov_cpu {
	struct update_util_data update_util;
	struct sugov_policy *sg_policy;
	unsigned int cpu;
	unsigned long max;
	unsigned long min;
	u64 last_update;
};

static struct sugov_cpu cpus[2];
#define per_cpu(name, cpu) cpus[cpu]
#define for_each_cpu(cpu, mask) for ((cpu) = 0; (unsigned int)(cpu) < (mask); (cpu)++)
static unsigned int mapped_target, submissions, submitted, queued;
static bool cpu_busy;
static unsigned int hooks_added, hooks_removed, hook_drains;

#define SCHED_CAPACITY_SCALE 1024
static bool policy_is_shared(struct cpufreq_policy *p) { return p->cpus > 1; }
static void cpufreq_add_update_util_hook(unsigned int cpu, struct update_util_data *data,
		void (*fn)(struct update_util_data *, u64, unsigned int))
{ (void)cpu; (void)data; (void)fn; hooks_added++; }
static void cpufreq_remove_update_util_hook(unsigned int cpu)
{ (void)cpu; hooks_removed++; }
static void synchronize_sched(void) { hook_drains++; }
static void irq_work_sync(int *work) { (void)work; }
static void kthread_cancel_work_sync(struct kthread_work *work) { (void)work; }

static void sugov_iowait_boost(struct sugov_cpu *c, u64 t, unsigned int f)
{ (void)c; (void)t; (void)f; }
static void ignore_dl_rate_limit(struct sugov_cpu *c, struct sugov_policy *p)
{ (void)c; (void)p; }
static bool sugov_cpu_is_busy(struct sugov_cpu *c) { (void)c; return cpu_busy; }
static unsigned long sugov_get_util(struct sugov_cpu *c) { c->max = 1024; return 1000; }
static unsigned long sugov_iowait_apply(struct sugov_cpu *c, u64 t,
				       unsigned long util, unsigned long cap)
{ (void)c; (void)t; (void)cap; return util; }
static bool arch_scale_freq_invariant(void) { return true; }
static unsigned int map_util_freq(unsigned long util, unsigned int freq, unsigned long cap)
{ (void)util; (void)freq; (void)cap; return mapped_target; }
static unsigned int mtk_map_util_freq(int cpu, unsigned long util)
{ (void)cpu; (void)util; return mapped_target; }

static int cpuhvfs_set_dvfs(int cid, unsigned int freq)
{
	int idx = _search_available_freq_idx(id_to_cpu_dvfs(cid), freq, CPUFREQ_RELATION_L);
	unsigned int actual = cpu_dvfs_get_freq_by_idx(id_to_cpu_dvfs(cid), idx);

	/* Execute real vendor lookup/submission bodies; no silent second round-up. */
	assert(actual == freq);
	submitted = actual;
	submissions++;
	return 0;
}

/* Extracted real API wrapper, including hardware endpoint clamping. */
#include "vendor_submit.h"

static unsigned int cpufreq_driver_fast_switch(struct cpufreq_policy *policy,
					      unsigned int freq)
{
	assert(freq >= policy->min && freq <= policy->max);
	assert(mt_cpufreq_find_close_freq(0, freq) == freq);
	submitted = freq;
	submissions++;
	return freq;
}
static bool trace_cpu_frequency_enabled(void) { return false; }
static void trace_cpu_frequency(unsigned int f, int cpu) { (void)f; (void)cpu; }
static void irq_work_queue(int *work) { (void)work; queued++; }
static int __cpufreq_driver_target(struct cpufreq_policy *p, unsigned int freq,
				   unsigned int relation)
{
	int idx;
	unsigned int actual;

	freq = clamp_val(freq, p->min, p->max);
	idx = cpufreq_frequency_table_target(p, freq, relation);
	actual = p->freq_table[idx].frequency;
	assert(actual == freq && actual >= p->min && actual <= p->max);
	submitted = actual;
	submissions++;
	return 0;
}

#include "pipeline_helpers.h"

#ifdef CONFIG_MTK_FPSGO_V3
static unsigned int notifications;
static struct cpufreq_policy *notified_policy;
static void test_notify(int cid, unsigned long freq)
{
	assert(notified_policy);
	assert(cid >= 0 && (unsigned int)cid == arch_cpu_cluster_id(notified_policy->cpu));
	assert(freq == submitted && freq >= notified_policy->min &&
	       freq <= notified_policy->max);
	notifications++;
}
#endif

static void update(struct sugov_policy *p, bool shared, u64 time)
{
#ifdef CONFIG_MTK_FPSGO_V3
	unsigned int before = notifications, commits = submissions;
	notified_policy = p->policy;
#endif
	if (shared)
		sugov_update_shared(&cpus[0].update_util, time, 0);
	else
		sugov_update_single(&cpus[0].update_util, time, 0);
#ifndef CONFIG_MTK_TINYSYS_SSPM_SUPPORT
	if (!p->policy->fast_switch_enabled && p->work_in_progress) {
		sugov_work(&p->work);
	}
#else
	(void)p;
#endif
#ifdef CONFIG_MTK_FPSGO_V3
#ifdef CONFIG_MTK_TINYSYS_SSPM_SUPPORT
	assert(notifications - before == submissions - commits);
#else
	/* Generic deferred worker has no FPSGO notification contract. */
	assert(notifications - before == (p->policy->fast_switch_enabled ?
					 submissions - commits : 0));
#endif
#endif
}

#if defined(CONFIG_MACH_MT6768) && defined(CONFIG_MTK_TINYSYS_SSPM_SUPPORT) && \
	defined(CONFIG_NONLINEAR_FREQ_CTL)
static void lookup_update(struct sugov_policy *p, u64 time, bool miss)
{
	unsigned long walks = policy_table_walks, entries = policy_table_entries;
	unsigned long reads = vendor_freq_reads;
	unsigned int count = submissions;

	update(p, true, time);
	assert(policy_table_walks == walks + (miss ? 1 : 0));
	assert(policy_table_entries == entries + (miss ? 16 : 0));
	if (!miss && count == submissions)
		assert(vendor_freq_reads == reads);
}

static unsigned int locked_next(struct sugov_policy *p)
{
	unsigned int f;

	raw_spin_lock(&p->update_lock);
	f = get_next_freq(p, 1000, 1024);
	raw_spin_unlock(&p->update_lock);
	return f;
}

static void cache_tests(struct cpufreq_frequency_table *table)
{
	struct cpufreq_frequency_table replacement[17];
	struct cpufreq_policy policy = { .can_update = true,
		.min = 500000, .max = 1475000, .cur = 1500000,
		.cpuinfo = { .min_freq = 500000, .max_freq = 1700000 },
		.freq_table = table, .cpus = 2 };
	struct sugov_tunables t = { 0 };
	struct sugov_policy p = { .policy = &policy, .tunables = &t };
	struct cpufreq_policy other = policy;
	struct sugov_policy p2 = { .policy = &other, .tunables = &t };
	u64 now = 100;
	unsigned int count, added = hooks_added, removed = hooks_removed;
	unsigned int drained = hook_drains;
	unsigned long entries, reads;

	assert(!pthread_mutex_init(&p.update_lock, NULL));
	assert(!pthread_mutex_init(&p2.update_lock, NULL));
	policy.governor_data = &p;
	other.governor_data = &p2;
	test_driver.target_index = false; /* Actual selected MTK .target contract. */
	resolver_result = 0;
	vendor_table = table;
	cpu_busy = false;
	assert(!sugov_start(&policy));
	assert(!p.resolved_freq && hooks_added == added + 2);
	mapped_target = 1700000;
	lookup_update(&p, ++now, true);
	assert(p.next_freq == 1450000 && p.resolved_freq == 1450000);
	count = submissions;
	entries = policy_table_entries;
	reads = vendor_freq_reads;
	for (unsigned int i = 0; i < 1000; i++) {
		/* Same non-OPP cap, already eligible; test hits, not the rate gate. */
		policy.cached_target_freq = UINT_MAX;
		lookup_update(&p, ++now, false);
		assert(policy.cached_target_freq == 1450000);
	}
	assert(submissions == count && p.last_freq_update_time == 101);
	assert(policy_table_entries == entries && vendor_freq_reads == reads);

	/* Key bounds immediately, even before the limits callback/notification. */
	assert(!p.limits_changed && !p.need_freq_update);
	policy.max = 1376000;
	lookup_update(&p, ++now, true);
	assert(p.next_freq == 1375000);
	lookup_update(&p, ++now, false);
	policy.min = 774000; /* Key changes even when the resulting OPP is identical. */
	lookup_update(&p, ++now, true);
	assert(p.next_freq == 1375000);
	policy.max = 1700000;
	lookup_update(&p, ++now, true);
	assert(p.next_freq == 1700000);
	mapped_target = 500000;
	policy.min = 1475000;
	lookup_update(&p, ++now, true);
	assert(p.next_freq == 1500000); /* Do not relax the minimum's ceiling. */
	lookup_update(&p, ++now, false);
	policy.min = 500000;
	policy.max = 1475000;
	mapped_target = 1700000;
	lookup_update(&p, ++now, true);
	assert(p.next_freq == 1450000);

	/* Same-frequency force must invalidate, resolve, and submit once. */
	count = submissions;
	p.limits_changed = true;
	lookup_update(&p, ++now, true);
	assert(submissions == count + 1 && p.last_freq_update_time == now);
	assert(!p.need_freq_update && !p.limits_changed);
	lookup_update(&p, ++now, false);
	assert(submissions == count + 1);
	/* A contradictory core resolver must fail closed even on a cache hit. */
	resolver_result = 1500000;
	update(&p, true, ++now);
	assert(!p.resolved_freq && submissions == count + 1);
	resolver_result = 0;
	lookup_update(&p, ++now, true);
	assert(p.next_freq == 1450000);

	/* A new table identity is a miss even with identical bounds and bytes. */
	memcpy(replacement, table, sizeof(replacement));
	policy.freq_table = replacement;
	vendor_table = replacement;
	lookup_update(&p, ++now, true);
	lookup_update(&p, ++now, false);
	assert(p.resolved_table == replacement);
	policy.freq_table = NULL;
	count = submissions;
	update(&p, true, ++now);
	assert(!p.resolved_freq && submissions == count);
	policy.freq_table = replacement;
	lookup_update(&p, ++now, true);

	/* Execute actual stop/start C, including quiescence-before-invalidation. */
	sugov_stop(&policy);
	assert(!p.resolved_freq && hooks_removed == removed + 2);
	assert(hook_drains == drained + 1);
	p.resolved_freq = 1450000; /* Poison: prove start independently invalidates. */
	replacement[3].frequency = 1443000; /* Same address, only while stopped. */
	assert(!sugov_start(&policy));
	assert(!p.resolved_freq && hooks_added == added + 4);
	lookup_update(&p, ++now, true);
	assert(p.next_freq == 1443000);
	lookup_update(&p, ++now, false);

	/* Another policy cannot populate/evict this policy's resolution cache. */
	other.cpu = 6;
	other.freq_table = replacement;
	other.max = 1625000;
	entries = policy_table_entries;
	assert(locked_next(&p2) == 1625000);
	assert(policy_table_entries == entries + 16);
	entries = policy_table_entries;
	assert(locked_next(&p) == 1443000 && policy_table_entries == entries);
	assert(locked_next(&p2) == 1625000 && policy_table_entries == entries);
	assert(other.cached_target_freq == 1625000 && policy.cached_target_freq == 1443000);

	/* Cache a candidate, not next_freq: repeated direction rejection is safe. */
	policy.max = 1700000;
	t.up_rate_limit_us = 2000;
	t.down_rate_limit_us = 1000;
	sugov_update_rate_limit_us(&p);
	p.next_freq = 1000000;
	p.last_freq_update_time = 0;
	p.cached_raw_freq = 999;
	count = submissions;
	lookup_update(&p, 1500000, true);
	assert(p.next_freq == 1000000 && p.cached_raw_freq == 999);
	assert(p.resolved_freq == 1700000 && submissions == count);
	lookup_update(&p, 1500001, false);
	assert(p.next_freq == 1000000 && p.cached_raw_freq == 999);
	lookup_update(&p, 2000000, false);
	assert(p.next_freq == 1700000 && submissions == count + 1);
	lookup_update(&p, 4000000, false);

	t.up_rate_limit_us = 1000;
	t.down_rate_limit_us = 2000;
	sugov_update_rate_limit_us(&p);
	p.last_freq_update_time = 10000000;
	mapped_target = 500000;
	count = submissions;
	lookup_update(&p, 11500000, true);
	assert(p.next_freq == 1700000 && p.cached_raw_freq == 1700000);
	assert(p.resolved_freq == 500000 && submissions == count);
	lookup_update(&p, 11500001, false);
	assert(p.next_freq == 1700000 && p.cached_raw_freq == 1700000);
	lookup_update(&p, 12000000, false);
	assert(p.next_freq == 500000 && submissions == count + 1);
	lookup_update(&p, 14000000, false);
	count = submissions;
	for (unsigned int i = 0; i < 1000; i++)
		lookup_update(&p, 14000001 + i, false);
	assert(submissions == count);

	sugov_stop(&policy);
	assert(!p.resolved_freq);
	assert(!pthread_mutex_destroy(&p.update_lock));
	assert(!pthread_mutex_destroy(&p2.update_lock));
	vendor_table = table;
	puts("PASS: selected actual-C cache lookup counts: 1000 eligible unchanged/non-OPP-cap hits = zero table entries/vendor reads");
	puts("PASS: pre-notification bounds, minimum ceiling, force/same-OPP, table identity/NULL, actual stop/start, policy isolation, rejected up/down cache candidates");
}
#endif

int main(void)
{
#ifdef CONFIG_MTK_FPSGO_V3
	/* Missing callback and zero-frequency paths must not dispatch. */
	fpsgo_sugov_notify(0, 1000);
	cpufreq_notifier_fp = test_notify;
	fpsgo_sugov_notify(0, 0);
	assert(!notifications);
#endif
	struct cpufreq_frequency_table table[] = {
		{ 1700000 }, { 1625000 }, { 1500000 }, { 1450000 },
		{ 1375000 }, { 1325000 }, { 1275000 }, { 1175000 },
		{ 1100000 }, { 1050000 }, { 999000 }, { 950000 },
		{ 900000 }, { 850000 }, { 774000 }, { 500000 },
		{ CPUFREQ_TABLE_END }
	};
	vendor_table = table;
	for (unsigned int shared = 0; shared <= 1; shared++)
	for (unsigned int target_index = 0; target_index <= 1; target_index++)
	for (unsigned int fast = 0; fast <= 1; fast++) {
		struct cpufreq_policy policy = { .can_update = true,
			.min = 500000, .max = 1700000, .cur = 1500000,
			.cpuinfo = { .max_freq = 1700000 }, .freq_table = table,
			.cpus = shared ? 2 : 1, .fast_switch_enabled = fast,
			.freq_table_sorted = CPUFREQ_TABLE_SORTED_DESCENDING };
		struct sugov_tunables t = { .up_rate_limit_us = 100000,
			.down_rate_limit_us = 200000 };
		struct sugov_policy p = { .policy = &policy, .tunables = &t,
			.next_freq = 1500000, .last_freq_update_time = 100 };
		unsigned int count;

		assert(!pthread_mutex_init(&p.update_lock, NULL));
		assert(!pthread_mutex_init(&p.work_lock, NULL));
		test_driver.target_index = target_index;
		sugov_update_rate_limit_us(&p);
		for (unsigned int cpu = 0; cpu < 2; cpu++) {
			cpus[cpu].sg_policy = &p;
			cpus[cpu].cpu = cpu;
		}
		mapped_target = 1700000;
		cpu_busy = true;
		policy.max = 1475000;
		p.limits_changed = true;
		count = submissions;
		update(&p, shared, 101);
		assert(submissions == count + 1 && submitted == 1450000);
		assert(p.next_freq == submitted && p.last_freq_update_time == 101);
		assert(policy.cached_target_freq == submitted);
		if (target_index)
			assert(table[policy.cached_resolved_idx].frequency == submitted);
		assert(!p.need_freq_update && !p.limits_changed);
		update(&p, shared, 102);
		assert(submissions == count + 1);
		/* Same-OPP forced limits notification is accounted/submitted once. */
		p.limits_changed = true;
		update(&p, shared, 103);
		assert(submissions == count + 2 && p.last_freq_update_time == 103);
		update(&p, shared, 104);
		assert(submissions == count + 2);
		/* Release and raised minimum both bypass the up-direction delay. */
		policy.max = 1700000;
		p.limits_changed = true;
		update(&p, shared, 105);
		assert(submissions == count + 3 && submitted == 1700000);
		mapped_target = 500000;
		policy.min = 1475000;
		p.limits_changed = true;
		update(&p, shared, 106);
		assert(submissions == count + 4 && submitted == 1500000);
		/* An empty OPP intersection cannot change accounting or submit. */
		policy.max = 1490000;
		p.limits_changed = true;
		update(&p, shared, 107);
		assert(submissions == count + 4 && !p.need_freq_update);
		assert(p.next_freq == 1500000 && p.last_freq_update_time == 106);
		policy.max = 1500000;
		p.limits_changed = true;
		update(&p, shared, 108);
		assert(submissions == count + 5 && submitted == 1500000);
		assert(!p.need_freq_update);
		/* Ineligible remote requests retain the notification for the owner. */
		policy.can_update = false;
		p.limits_changed = true;
		update(&p, shared, 109);
		assert(p.limits_changed && submissions == count + 5);
		policy.can_update = true;
		update(&p, shared, 110);
		assert(!p.need_freq_update && submissions == count + 6);
		/* Ordinary up-rate limiting resumes after the forced release. */
		policy.min = 500000;
		policy.max = 1700000;
		mapped_target = 500000;
		p.limits_changed = true;
		update(&p, shared, 111);
		assert(submissions == count + 7 && submitted == 500000);
		mapped_target = 1700000;
		update(&p, shared, 112);
		assert(submissions == count + 7);
		update(&p, shared, 100000111);
		assert(submissions == count + 8 && submitted == 1700000);
#ifndef CONFIG_MTK_TINYSYS_SSPM_SUPPORT
		/* The real worker re-resolves a stale queued OPP against new bounds. */
		if (!fast) {
			policy.max = 1475000;
			p.work_in_progress = true;
			sugov_work(&p.work);
			assert(submissions == count + 9 && submitted == 1450000);
			assert(p.limits_changed && !p.work_in_progress);
			update(&p, shared, 100000112);
			assert(p.next_freq == 1450000 && !p.need_freq_update);
			count = submissions;
			policy.min = 1475000;
			policy.max = 1490000;
			p.work_in_progress = true;
			sugov_work(&p.work);
			assert(submissions == count && p.limits_changed);
		}
#endif
		assert(!pthread_mutex_destroy(&p.work_lock));
		assert(!pthread_mutex_destroy(&p.update_lock));
	}
	assert(queued || submissions);
#if defined(CONFIG_MACH_MT6768) && defined(CONFIG_MTK_TINYSYS_SSPM_SUPPORT) && \
	defined(CONFIG_NONLINEAR_FREQ_CTL)
	cache_tests(table);
#endif
	assert(hooks_added == hooks_removed && hooks_added == 2 * hook_drains);
#ifdef CONFIG_MTK_FPSGO_V3
	assert(notifications);
	puts("PASS: FPSGO notifications match committed bounded kHz/cluster; rejected, cached and rate-limited paths stay silent");
#endif
	puts("PASS: production single/shared callbacks + real vendor lookup/API, forced limits/release/same-OPP, interval bounds, no-intersection and remote retry");
	return 0;
}
