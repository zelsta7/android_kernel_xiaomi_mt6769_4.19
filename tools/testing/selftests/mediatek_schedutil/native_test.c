// SPDX-License-Identifier: GPL-2.0
#include "host_shim.h"
#include "lifecycle_shim.h"
#include "vendor_helpers.h"
#include "core_helpers.h"
#include "sugov_helpers.h"

static struct cpufreq_policy cp = { .can_update = true };

static void init_tunables(struct sugov_tunables *t)
{
	memset(t, 0, sizeof(*t));
	t->attr_set.policy_list.next = &t->attr_set.policy_list;
	t->attr_set.policy_list.prev = &t->attr_set.policy_list;
	t->up_rate_limit_us = 1000;
	t->down_rate_limit_us = 2000;
}

static void init_policy(struct sugov_policy *p, struct sugov_tunables *t)
{
	struct list_head *head = &t->attr_set.policy_list;

	memset(p, 0, sizeof(*p));
	p->policy = &cp;
	p->tunables = t;
	assert(!pthread_mutex_init(&p->update_lock, NULL));
	p->tunables_hook.next = head;
	p->tunables_hook.prev = head->prev;
	head->prev->next = &p->tunables_hook;
	head->prev = &p->tunables_hook;
	sugov_update_rate_limit_us(p);
}

static void check(struct sugov_policy *p, unsigned int up, unsigned int down)
{
	assert(!pthread_mutex_lock(&p->update_lock));
	assert(p->up_rate_delay_ns == (s64)up * 1000);
	assert(p->down_rate_delay_ns == (s64)down * 1000);
	assert(p->min_rate_limit_ns == min(p->up_rate_delay_ns,
					p->down_rate_delay_ns));
	assert(!pthread_mutex_unlock(&p->update_lock));
}

struct stress {
	struct sugov_ext *ext;
	bool up;
};

static void *writer(void *arg)
{
	struct stress *s = arg;

	for (unsigned int i = 0; i < 60000; i++) {
		const char *v = (i & 1) ? "0" : "4294967295";
		ssize_t n;

		if (s->up)
			n = sugov_ext_up_rate_limit_us_store(&s->ext->kobj,
							NULL, v, strlen(v));
		else
			n = sugov_ext_down_rate_limit_us_store(&s->ext->kobj,
							  NULL, v, strlen(v));
		assert(n == (ssize_t)strlen(v));
	}
	return NULL;
}

static void *reader(void *arg)
{
	struct sugov_ext *e = arg;
	struct sugov_policy *p = e->sg_policy;
	char buf[40];

	for (unsigned int i = 0; i < 60000; i++) {
		assert(sugov_ext_up_rate_limit_us_show(&e->kobj, NULL, buf) > 0);
		assert(sugov_ext_down_rate_limit_us_show(&e->kobj, NULL, buf) > 0);
		assert(up_rate_limit_us_show(&p->tunables->attr_set, buf) > 0);
		assert(down_rate_limit_us_show(&p->tunables->attr_set, buf) > 0);
		assert(!pthread_mutex_lock(&p->update_lock));
		assert(p->min_rate_limit_ns == min(p->up_rate_delay_ns,
						p->down_rate_delay_ns));
		assert(p->up_rate_delay_ns >= 0 && p->down_rate_delay_ns >= 0);
		assert(!pthread_mutex_unlock(&p->update_lock));
	}
	return NULL;
}

/* Only one base writer: models serialization by gov_attr_set.update_lock. */
static void *global_writer(void *arg)
{
	struct gov_attr_set *set = arg;

	for (unsigned int i = 0; i < 30000; i++) {
		const char *v = (i & 1) ? "0" : "4294967295";

		assert(up_rate_limit_us_store(set, v, strlen(v)) ==
		       (ssize_t)strlen(v));
		assert(down_rate_limit_us_store(set, v, strlen(v)) ==
		       (ssize_t)strlen(v));
	}
	return NULL;
}

static void lifecycle_tests(void)
{
	for (int stage = 0; stage <= 4; stage++) {
		struct sugov_tunables t;
		struct sugov_policy p;
		int ret;

		init_tunables(&t);
		init_policy(&p, &t);
		fault_stage = stage;
		file_stage = 0;
		inject_store = stage == 4 || stage == 0;
		release_store = false;
		ret = sugov_ext_register(&p, &cp);
		assert(ret == (stage ? -ENOMEM : 0));
		if (!stage) {
			assert(p.ext && files_live == 2);
			assert(sugov_ext_up_rate_limit_us_store(&p.ext->kobj, NULL, "77", 2) == 2);
			sugov_ext_unregister(&p);
		} else {
			assert(!p.ext && !p.ext_up_set && !p.ext_down_set);
			check(&p, 1000, 2000);
			assert(up_rate_limit_us_store(&t.attr_set, "123", 3) == 3);
			check(&p, 123, 2000);
		}
		assert(!allocations && !files_live && !objects_added);
		assert(!pthread_mutex_destroy(&p.update_lock));
	}
	assert(reset_after_drain == 2);
}

struct notifications {
	struct sugov_policy *p;
	unsigned int ack;
};

static void *limit_notifier(void *data)
{
	struct notifications *n = data;

	for (unsigned int i = 1; i <= 30000; i++) {
		WRITE_ONCE(n->p->limits_changed, true);
		while (__atomic_load_n(&n->ack, __ATOMIC_ACQUIRE) != i)
			sched_yield();
	}
	return NULL;
}

static void concurrent_notifications(void)
{
	struct sugov_tunables t;
	struct sugov_policy p;
	struct notifications n = { .p = &p };
	pthread_t thread;

	init_tunables(&t);
	init_policy(&p, &t);
	p.next_freq = 1000000;
	p.last_freq_update_time = 1;
	assert(!pthread_create(&thread, NULL, limit_notifier, &n));
	for (unsigned int i = 1; i <= 30000; i++) {
		while (!sugov_should_update_freq(&p, i + 1))
			sched_yield();
		assert(p.need_freq_update);
		assert(sugov_update_next_freq(&p, i + 1, 1000000));
		assert(!p.need_freq_update);
		__atomic_store_n(&n.ack, i, __ATOMIC_RELEASE);
	}
	assert(!pthread_join(thread, NULL));
	assert(!p.limits_changed);
	assert(!pthread_mutex_destroy(&p.update_lock));
}

static void forced_commit_tests(void)
{
	struct sugov_tunables t;
	struct sugov_policy p;

	init_tunables(&t);
	init_policy(&p, &t);
	p.next_freq = 1500000;
	p.last_freq_update_time = 100;
	for (unsigned int i = 0; i < 6; i++) {
		unsigned int next = (i & 1) ? 1500000 : 1000000;

		p.limits_changed = true;
		assert(sugov_should_update_freq(&p, 101 + i));
		assert(p.need_freq_update && !p.limits_changed);
		assert(sugov_update_next_freq(&p, 101 + i, next));
		assert(!p.need_freq_update && p.last_freq_update_time == 101 + i);
		assert(!sugov_update_next_freq(&p, 101 + i, next));
		assert(!sugov_should_update_freq(&p, 101 + i));
	}
	p.limits_changed = true;
	assert(sugov_should_update_freq(&p, 108));
	assert(sugov_update_next_freq(&p, 108, p.next_freq));
	assert(!p.need_freq_update && p.last_freq_update_time == 108);
	p.limits_changed = true;
	assert(sugov_should_update_freq(&p, 109));
	assert(!sugov_update_next_freq(&p, 109, 0));
	assert(!p.need_freq_update && p.last_freq_update_time == 108);
	assert(!sugov_should_update_freq(&p, 110));
	p.limits_changed = true;
	assert(sugov_should_update_freq(&p, 110));
	/* A second notification after consumption must survive the commit. */
	p.limits_changed = true;
	assert(sugov_update_next_freq(&p, 110, 900000));
	assert(p.limits_changed && !p.need_freq_update);
	assert(sugov_should_update_freq(&p, 111));
	assert(sugov_update_next_freq(&p, 111, 900000));
	assert(!sugov_should_update_freq(&p, 111));
	assert(!pthread_mutex_destroy(&p.update_lock));
}

static void bounded_opp_tests(void)
{
	struct cpufreq_frequency_table table[] = {
		{ 1500000 }, { CPUFREQ_ENTRY_INVALID }, { 500000 },
		{ 1450000 }, { 1000000 }, { 0 }, { CPUFREQ_TABLE_END }
	};
	struct cpufreq_frequency_table vendor[] = {
		{ 1500000 }, { 1450000 }, { 1000000 }, { 500000 }, { CPUFREQ_TABLE_END }
	};
	struct cpufreq_frequency_table ascending[] = {
		{ 500000 }, { 1000000 }, { 1450000 }, { 1500000 }, { CPUFREQ_TABLE_END }
	};
	struct cpufreq_frequency_table mismatch[] = {
		{ 1500000 }, { 1000000 }, { 500000 }, { CPUFREQ_TABLE_END }
	};
	struct sugov_policy p = { .policy = &cp };
	unsigned int bounds[] = { 0, 499999, 500000, 500001, 999999, 1000000,
		1000001, 1449999, 1450000, 1450001, 1475000, 1499999, 1500000, 1500001 };

	cp.freq_table = table;
	vendor_table = vendor;
	for (unsigned int a = 0; a < sizeof(bounds) / sizeof(*bounds); a++)
	for (unsigned int b = 0; b < sizeof(bounds) / sizeof(*bounds); b++)
	for (unsigned int c = 0; c < sizeof(bounds) / sizeof(*bounds); c++) {
		unsigned int best_above = UINT_MAX, best_below = 0, target, result;
		struct cpufreq_frequency_table *pos;

		cp.min = bounds[a]; cp.max = bounds[b];
		target = clamp_val(bounds[c], cp.min, cp.max);
		cpufreq_for_each_valid_entry(pos, table) {
			unsigned int f = pos->frequency;
			if (!f || f < cp.min || f > cp.max)
				continue;
			if (f >= target) best_above = min(best_above, f);
			else best_below = max(best_below, f);
		}
		result = sugov_resolve_freq(&p, bounds[c]);
		assert(result == (best_above == UINT_MAX ? best_below : best_above));
		if (result) {
			assert(result >= cp.min && result <= cp.max);
			assert(mt_cpufreq_find_close_freq(0, result) == result);
		}
	}
	cp.min = 500000; cp.max = 1475000;
	/* A driver contradicting the final exact OPP must not be submitted. */
	resolver_result = 1500000;
	assert(!sugov_resolve_freq(&p, 1700000));
	resolver_result = 0;
	cp.freq_table = NULL;
#ifdef CONFIG_MTK_TINYSYS_SSPM_SUPPORT
	assert(!sugov_resolve_freq(&p, 1475000));
#else
	assert(sugov_resolve_freq(&p, 1475000) == 1475000);
#endif
	cp.freq_table = table;
	/* Execute the real core target_index branch and its sorted L lookup. */
	cp.freq_table_sorted = CPUFREQ_TABLE_SORTED_DESCENDING;
	cp.freq_table = vendor;
	test_driver.target_index = true;
	assert(sugov_resolve_freq(&p, 1700000) == 1450000);
	assert(cp.cached_target_freq == 1450000 && cp.cached_resolved_idx == 1);
	cp.freq_table = ascending;
	cp.freq_table_sorted = CPUFREQ_TABLE_SORTED_ASCENDING;
	assert(sugov_resolve_freq(&p, 1700000) == 1450000);
	assert(cp.cached_target_freq == 1450000 && cp.cached_resolved_idx == 2);
	test_driver.target_index = false;
	vendor_table = mismatch;
#ifdef CONFIG_MTK_TINYSYS_SSPM_SUPPORT
	assert(!sugov_resolve_freq(&p, 1700000));
#else
	assert(sugov_resolve_freq(&p, 1700000) == 1450000);
#endif
}

int main(void)
{
	struct sugov_tunables t;
	struct sugov_policy p0, p6;
	struct sugov_ext e0 = { .sg_policy = &p0 };
	struct sugov_ext e6 = { .sg_policy = &p6 };
	const char *bad[] = { "-1", "-2", "4294967296", "18446744073709551616",
			      "", "1x", " 1", "1\n2" };
	char buf[40];
	u64 last;
	pthread_t a, b, c;
	struct stress su = { &e0, true }, sd = { &e0, false };

	assert(UINT_MAX == UINT32_MAX);
	init_tunables(&t);
	init_policy(&p0, &t);
	init_policy(&p6, &t);
	check(&p0, 1000, 2000);
	check(&p6, 1000, 2000);
#ifdef CONFIG_MTK_FPSGO_V3
	/* Extension/base writes must recompute, not erase live native ns votes. */
	fpsgo_up_rate_ns = 111000;
	fpsgo_down_rate_ns = 222000;
	assert(sugov_ext_up_rate_limit_us_store(&e0.kobj, NULL, "5000", 4) == 4);
	assert(sugov_ext_down_rate_limit_us_store(&e0.kobj, NULL, "6000", 4) == 4);
	check(&p0, 111, 222);
	assert(up_rate_limit_us_store(&t.attr_set, "3000", 4) == 4);
	check(&p0, 111, 222);
	check(&p6, 111, 222);
	fpsgo_up_rate_ns = fpsgo_down_rate_ns = -1;
	sugov_update_rate_limit_us(&p0);
	sugov_update_rate_limit_us(&p6);
	check(&p0, 5000, 6000);
	check(&p6, 3000, 2000);
	/* Restore the original suite's starting state, retaining every assertion. */
	p0.ext_up_set = p0.ext_down_set = false;
	assert(up_rate_limit_us_store(&t.attr_set, "1000", 4) == 4);
	check(&p0, 1000, 2000);
	check(&p6, 1000, 2000);
	puts("PASS FPSGO live-vote extension/base writes and withdrawal restoration");
#endif
	assert(sugov_ext_up_rate_limit_us_store(&e0.kobj, NULL, "0", 1) == 1);
	assert(sugov_ext_down_rate_limit_us_store(&e6.kobj, NULL, "5000", 4) == 4);
	check(&p0, 0, 2000);
	check(&p6, 1000, 5000);
	assert(up_rate_limit_us_store(&t.attr_set, "2500", 4) == 4);
	assert(down_rate_limit_us_store(&t.attr_set, "7000", 4) == 4);
	check(&p0, 0, 7000);
	check(&p6, 2500, 5000);
	p0.next_freq = 1000;
	p0.last_freq_update_time = 100;
	assert(sugov_should_update_freq(&p0, 100));
	assert(sugov_update_next_freq(&p0, 100, 2000));
	assert(!sugov_update_next_freq(&p0, 100, 1000));
	assert(up_rate_limit_us_show(&t.attr_set, buf) == 5);
	assert(!strcmp(buf, "2500\n"));
	assert(down_rate_limit_us_show(&t.attr_set, buf) == 5);
	assert(!strcmp(buf, "7000\n"));
	assert(sugov_ext_up_rate_limit_us_show(&e0.kobj, NULL, buf) == 2);
	assert(!strcmp(buf, "0\n"));
	assert(sugov_ext_down_rate_limit_us_show(&e6.kobj, NULL, buf) == 5);
	assert(!strcmp(buf, "5000\n"));
	for (unsigned int i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
		assert(sugov_ext_up_rate_limit_us_store(&e0.kobj, NULL,
					bad[i], strlen(bad[i])) == -EINVAL);
		assert(sugov_ext_down_rate_limit_us_store(&e6.kobj, NULL,
					bad[i], strlen(bad[i])) == -EINVAL);
		assert(up_rate_limit_us_store(&t.attr_set,
					bad[i], strlen(bad[i])) == -EINVAL);
		assert(down_rate_limit_us_store(&t.attr_set,
					bad[i], strlen(bad[i])) == -EINVAL);
	}
	check(&p0, 0, 7000);
	check(&p6, 2500, 5000);
	assert(sugov_ext_up_rate_limit_us_store(&e0.kobj, NULL,
					      "4294967295\n", 11) == 11);
	assert(sugov_ext_down_rate_limit_us_store(&e0.kobj, NULL,
						"4294967295", 10) == 10);
	check(&p0, UINT_MAX, UINT_MAX);
	assert(p0.up_rate_delay_ns == INT64_C(4294967295000));
	/* Numeric restoration is an explicit override, not a follow-global reset. */
	assert(sugov_ext_up_rate_limit_us_store(&e0.kobj, NULL, "1000", 4) == 4);
	assert(sugov_ext_down_rate_limit_us_store(&e0.kobj, NULL, "2000", 4) == 4);
	sugov_update_rate_limit_us(&p0);
	check(&p0, 1000, 2000);
	assert(up_rate_limit_us_store(&t.attr_set, "12345", 5) == 5);
	assert(down_rate_limit_us_store(&t.attr_set, "12345", 5) == 5);
	check(&p0, 1000, 2000);
	check(&p6, 12345, 5000);
	assert(up_rate_limit_us_store(&t.attr_set, "2500", 4) == 4);
	assert(down_rate_limit_us_store(&t.attr_set, "7000", 4) == 4);
	p0.next_freq = 1000;
	p0.last_freq_update_time = 100;
	p0.cached_raw_freq = 999;
	p0.prev_cached_raw_freq = 555;
	assert(!sugov_update_next_freq(&p0, 100 + 999999, 2000));
	assert(p0.cached_raw_freq == 555 && p0.next_freq == 1000);
	assert(sugov_update_next_freq(&p0, 100 + 1000000, 2000));
	last = p0.last_freq_update_time;
	assert(!sugov_update_next_freq(&p0, last + 1999999, 1000));
	assert(sugov_update_next_freq(&p0, last + 2000000, 1000));
	assert(!sugov_update_next_freq(&p0, p0.last_freq_update_time + 3000000, 1000));
	p0.last_freq_update_time = 100;
	assert(!sugov_should_update_freq(&p0, 100 + 999999));
	assert(sugov_should_update_freq(&p0, 100 + 1000000));
	p0.limits_changed = true;
	assert(sugov_should_update_freq(&p0, 101));
	assert(p0.need_freq_update && !p0.limits_changed);
	p0.work_in_progress = true;
	assert(sugov_should_update_freq(&p0, 101));
	cp.can_update = false;
	assert(!sugov_should_update_freq(&p0, 100000000));
	cp.can_update = true;

	assert(!pthread_create(&a, NULL, writer, &su));
	assert(!pthread_create(&b, NULL, writer, &sd));
	assert(!pthread_create(&c, NULL, reader, &e0));
	assert(!pthread_join(a, NULL));
	assert(!pthread_join(b, NULL));
	assert(!pthread_join(c, NULL));
	check(&p6, 2500, 5000);
	assert(!pthread_create(&a, NULL, global_writer, &t.attr_set));
	assert(!pthread_create(&b, NULL, reader, &e6));
	assert(!pthread_create(&c, NULL, reader, &e0));
	assert(!pthread_join(a, NULL));
	assert(!pthread_join(b, NULL));
	assert(!pthread_join(c, NULL));
	check(&p0, 0, 0);
	check(&p6, 0, 5000);
	assert(!pthread_mutex_destroy(&p0.update_lock));
	assert(!pthread_mutex_destroy(&p6.update_lock));
	lifecycle_tests();
	forced_commit_tests();
	concurrent_notifications();
	bounded_opp_tests();
	puts("PASS: extracted production rate/sysfs helpers, policy/direction isolation,");
	puts("base precedence, bounds, restoration, direction/cache gates, pthread stress");
	puts("PASS: registration failure stages, concurrent callback drain/reset, forced one-shot commits, bounded OPP intervals");
	return 0;
}
