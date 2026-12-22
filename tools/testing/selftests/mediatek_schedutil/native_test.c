// SPDX-License-Identifier: GPL-2.0
#include "host_shim.h"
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
	puts("PASS: extracted production rate/sysfs helpers, policy/direction isolation,");
	puts("base precedence, bounds, restoration, direction/cache gates, pthread stress");
	return 0;
}
