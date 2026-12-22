// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 *
 * Touch boost support for 4.19 using cpufreq frequency QoS requests.
 */

#define pr_fmt(fmt) "[touch_boost] " fmt

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/slab.h>
#include <linux/sort.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/cpufreq.h>
#include <linux/cpumask.h>
#include <linux/pm_qos.h>
#include <linux/input.h>
#include <linux/hrtimer.h>
#include <linux/workqueue.h>
#include <linux/ktime.h>
#include <linux/timekeeping.h>
#include <linux/math64.h>

#include "mtk_perfmgr_internal.h"

#ifdef CONFIG_MTK_FPSGO_V3
#include <mt-plat/fpsgo_activity.h>
#endif

#define CLUSTER_MAX		10
#define TOUCH_TIMEOUT_MS	100
#define TOUCH_DEFAULT_OPP	2
#define TOUCH_OPP_MAX		15
#define BOOST_DURATION_MIN	10
#define BOOST_DURATION_MAX	2000
#define ACTIVE_TIME_DEFAULT_US	100000
#define ACTIVE_TIME_MAX_US	1000000
#define TOUCH_UP		0
#define TOUCH_DOWN		1

static DEFINE_MUTEX(boost_lock);
/* Nest inside boost_lock; input callbacks must not take the mutex. */
static DEFINE_SPINLOCK(touch_event_lock);
static bool touch_pending;
static struct workqueue_struct *touch_wq;
static struct hrtimer touch_timer;
static struct work_struct touch_boost_work;
static struct work_struct touch_timeout_work;

static int policy_num;
static int opp_count[CLUSTER_MAX];
static unsigned int *opp_table[CLUSTER_MAX];
static struct freq_qos_request *freq_min_request;
static bool freq_req_added[CLUSTER_MAX];
static int boost_opp_cluster[CLUSTER_MAX];

static int enable = 1;
static int boost_up;
static int boost_down = 1;
static int force_stop_boost;
static int touch_boost_opp = TOUCH_DEFAULT_OPP;
/* FSTB render-activity lookback in us; compatibility-only without FPSGO. */
static int active_time = ACTIVE_TIME_DEFAULT_US;
#ifdef CONFIG_MTK_FPSGO_V3
/* MT6769 native usrtch contract; milliseconds, separate from active_time us. */
static int time_to_last_touch = 600000;
static DEFINE_SPINLOCK(fstb_touch_lock);
static ktime_t last_touch_time;
#endif
static unsigned int boost_duration = TOUCH_TIMEOUT_MS;
static bool boost_active;
static ktime_t boost_deadline;

static int tb_copy_int(const char __user *ubuf, size_t cnt, int *value)
{
	char buf[32];
	char *p;

	if (!cnt || cnt >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, cnt))
		return -EFAULT;
	if (memchr(buf, '\0', cnt))
		return -EINVAL;
	buf[cnt] = '\0';
	p = strim(buf);
	if (!*p)
		return -EINVAL;
	return kstrtoint(p, 10, value);
}

static int tb_cmp_uint_desc(const void *a, const void *b)
{
	unsigned int va = *(const unsigned int *)a;
	unsigned int vb = *(const unsigned int *)b;

	if (va < vb)
		return 1;
	if (va > vb)
		return -1;
	return 0;
}

static int tb_clamp_opp(int opp, int cluster)
{
	int count;

	if (cluster < 0 || cluster >= policy_num)
		return -1;
	count = opp_count[cluster];
	if (count <= 0)
		return -1;
	if (opp < 0)
		opp = 0;
	if (opp >= count)
		opp = count - 1;
	return opp;
}

static char *tb_next_token(char **cursor)
{
	char *tok;

	while ((tok = strsep(cursor, " \t\r\n")) != NULL) {
		if (*tok)
			return tok;
	}
	return NULL;
}

static void tb_release_locked(void)
{
	int i;

	for (i = 0; i < policy_num; i++) {
		if (freq_req_added[i])
			freq_qos_update_request(&freq_min_request[i], 0);
	}
	boost_active = false;
}

static void touch_timeout_work_fn(struct work_struct *work)
{
	mutex_lock(&boost_lock);
	if (boost_active && !ktime_before(ktime_get(), boost_deadline)) {
		tb_release_locked();
	}
	mutex_unlock(&boost_lock);
}

static enum hrtimer_restart touch_timeout(struct hrtimer *timer)
{
	if (touch_wq)
		queue_work(touch_wq, &touch_timeout_work);
	return HRTIMER_NORESTART;
}

static void touch_boost_work_fn(struct work_struct *work)
{
	int i;
	unsigned long flags;
	bool pending, active = false;

	mutex_lock(&boost_lock);
	spin_lock_irqsave(&touch_event_lock, flags);
	pending = touch_pending;
	touch_pending = false;
	spin_unlock_irqrestore(&touch_event_lock, flags);
	if (!pending || !READ_ONCE(enable))
		goto out;

	for (i = 0; i < policy_num; i++) {
		unsigned int freq = 0;

		if (boost_opp_cluster[i] >= 0 &&
		    boost_opp_cluster[i] < opp_count[i])
			freq = opp_table[i][boost_opp_cluster[i]];

		if (!freq_req_added[i])
			continue;
		if (freq_qos_update_request(&freq_min_request[i], freq) < 0)
			pr_info("freq_qos_update_request fail, policy=%d freq=%u\n",
				i, freq);
		if (freq)
			active = true;
	}

	if (active) {
		/* Use one duration snapshot for both expiry tests and the timer. */
		boost_deadline = ktime_add_ms(ktime_get(),
					      READ_ONCE(boost_duration));
		boost_active = true;
		hrtimer_start(&touch_timer, boost_deadline, HRTIMER_MODE_ABS);
	} else {
		hrtimer_try_to_cancel(&touch_timer);
		boost_active = false;
	}
out:
	mutex_unlock(&boost_lock);
}

#ifdef CONFIG_MTK_FPSGO_V3
static bool tb_fstb_suppresses_touch(void)
{
	unsigned long flags;
	ktime_t now, delta;
	bool suppress;

	/* No FSTB mutex/callback or QoS operation in the input callback. */
	spin_lock_irqsave(&fstb_touch_lock, flags);
	now = ktime_get();
	delta = ktime_sub(now, last_touch_time);
	last_touch_time = now;
	suppress = fpsgo_fstb_is_active_at(ktime_to_us(now),
					 READ_ONCE(active_time)) &&
		ktime_to_ms(delta) < READ_ONCE(time_to_last_touch);
	spin_unlock_irqrestore(&fstb_touch_lock, flags);
	return suppress;
}
#endif

static void touch_input_event(struct input_handle *handle, unsigned int type,
		unsigned int code, int value)
{
	unsigned long flags;

	if (type != EV_KEY || code != BTN_TOUCH)
		return;
	if (!READ_ONCE(enable))
		return;
#ifdef CONFIG_MTK_FPSGO_V3
	/* Both down and up update native last-touch time, even if up boost is off. */
	if ((value == TOUCH_DOWN || value == TOUCH_UP) &&
	    tb_fstb_suppresses_touch())
		return;
#endif
	if ((value == TOUCH_DOWN && READ_ONCE(boost_down)) ||
	    (value == TOUCH_UP && READ_ONCE(boost_up))) {
		spin_lock_irqsave(&touch_event_lock, flags);
		if (READ_ONCE(enable) && touch_wq) {
			touch_pending = true;
			queue_work(touch_wq, &touch_boost_work);
		}
		spin_unlock_irqrestore(&touch_event_lock, flags);
	}
}

static bool touch_input_match(struct input_handler *handler,
		struct input_dev *dev)
{
	return test_bit(EV_KEY, dev->evbit) &&
	       test_bit(BTN_TOUCH, dev->keybit);
}

static int touch_input_connect(struct input_handler *handler,
		struct input_dev *dev, const struct input_device_id *id)
{
	struct input_handle *handle;
	int error;

	handle = kzalloc(sizeof(*handle), GFP_KERNEL);
	if (!handle)
		return -ENOMEM;

	handle->dev = dev;
	handle->handler = handler;
	handle->name = "touch_boost";

	error = input_register_handle(handle);
	if (error)
		goto err_free;

	error = input_open_device(handle);
	if (error)
		goto err_unregister;

	return 0;

err_unregister:
	input_unregister_handle(handle);
err_free:
	kfree(handle);
	return error;
}

static void touch_input_disconnect(struct input_handle *handle)
{
	input_close_device(handle);
	input_unregister_handle(handle);
	kfree(handle);
}

static const struct input_device_id touch_ids[] = {
	{ .driver_info = 1 },
	{ },
};

static struct input_handler touch_input_handler = {
	.event = touch_input_event,
	.match = touch_input_match,
	.connect = touch_input_connect,
	.disconnect = touch_input_disconnect,
	.name = "touch_boost",
	.id_table = touch_ids,
};

static int perfmgr_enable_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%d\n", READ_ONCE(enable));
	return 0;
}

/* Caller holds boost_lock, including while committing a complete usrtch batch. */
static void tb_set_enable_locked(int value)
{
	unsigned long flags;

	spin_lock_irqsave(&touch_event_lock, flags);
	WRITE_ONCE(enable, value);
	if (!value)
		touch_pending = false;
	spin_unlock_irqrestore(&touch_event_lock, flags);
	if (!value) {
		hrtimer_try_to_cancel(&touch_timer);
		tb_release_locked();
	}
}

static void tb_set_enable(int value)
{
	mutex_lock(&boost_lock);
	tb_set_enable_locked(value);
	mutex_unlock(&boost_lock);
}

static ssize_t perfmgr_enable_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	int value;
	int ret = tb_copy_int(ubuf, cnt, &value);

	if (ret)
		return ret;
	tb_set_enable(value);
	return cnt;
}

static int perfmgr_boost_duration_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%u\n", READ_ONCE(boost_duration));
	return 0;
}

static ssize_t perfmgr_boost_duration_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	int value;
	int ret = tb_copy_int(ubuf, cnt, &value);

	if (ret)
		return ret;
	if (value < BOOST_DURATION_MIN || value > BOOST_DURATION_MAX)
		return -EINVAL;

	mutex_lock(&boost_lock);
	WRITE_ONCE(boost_duration, value);
	mutex_unlock(&boost_lock);
	return cnt;
}

static int perfmgr_boost_up_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%d\n", READ_ONCE(boost_up));
	return 0;
}

static ssize_t perfmgr_boost_up_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	int value;
	int ret = tb_copy_int(ubuf, cnt, &value);

	if (ret)
		return ret;
	mutex_lock(&boost_lock);
	WRITE_ONCE(boost_up, value);
	mutex_unlock(&boost_lock);
	return cnt;
}

static int perfmgr_boost_down_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%d\n", READ_ONCE(boost_down));
	return 0;
}

static ssize_t perfmgr_boost_down_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	int value;
	int ret = tb_copy_int(ubuf, cnt, &value);

	if (ret)
		return ret;
	mutex_lock(&boost_lock);
	WRITE_ONCE(boost_down, value);
	mutex_unlock(&boost_lock);
	return cnt;
}

static int perfmgr_force_stop_boost_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%d\n", READ_ONCE(force_stop_boost));
	return 0;
}

static ssize_t perfmgr_force_stop_boost_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	unsigned long flags;
	int value;
	int ret = tb_copy_int(ubuf, cnt, &value);

	if (ret)
		return ret;

	mutex_lock(&boost_lock);
	if (value == 1) {
		/* One-shot stop: discard old input, but allow subsequent touches. */
		spin_lock_irqsave(&touch_event_lock, flags);
		touch_pending = false;
		spin_unlock_irqrestore(&touch_event_lock, flags);
		hrtimer_try_to_cancel(&touch_timer);
		tb_release_locked();
		WRITE_ONCE(force_stop_boost, 0);
	} else {
		WRITE_ONCE(force_stop_boost, value);
	}
	mutex_unlock(&boost_lock);

	return cnt;
}

static int tb_show_opp(int cluster, struct seq_file *m)
{
	mutex_lock(&boost_lock);
	if (cluster >= policy_num)
		seq_puts(m, "-1\n");
	else
		seq_printf(m, "%d\n", boost_opp_cluster[cluster]);
	mutex_unlock(&boost_lock);
	return 0;
}

static ssize_t tb_write_opp(int cluster, const char __user *ubuf, size_t cnt)
{
	int value;
	int ret = tb_copy_int(ubuf, cnt, &value);

	if (ret)
		return ret;
	mutex_lock(&boost_lock);
	if (cluster < policy_num && opp_count[cluster] > 0) {
		if (value >= 0 && value < opp_count[cluster])
			boost_opp_cluster[cluster] = value;
		else
			boost_opp_cluster[cluster] = opp_count[cluster] - 1;
	}
	mutex_unlock(&boost_lock);
	return cnt;
}

static int perfmgr_boost_opp_cluster_0_proc_show(struct seq_file *m, void *v)
{
	return tb_show_opp(0, m);
}

static ssize_t perfmgr_boost_opp_cluster_0_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	return tb_write_opp(0, ubuf, cnt);
}

static int perfmgr_boost_opp_cluster_1_proc_show(struct seq_file *m, void *v)
{
	return tb_show_opp(1, m);
}

static ssize_t perfmgr_boost_opp_cluster_1_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	return tb_write_opp(1, ubuf, cnt);
}

static int perfmgr_boost_opp_cluster_2_proc_show(struct seq_file *m, void *v)
{
	return tb_show_opp(2, m);
}

static ssize_t perfmgr_boost_opp_cluster_2_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	return tb_write_opp(2, ubuf, cnt);
}

PROC_FOPS_RW(enable);
PROC_FOPS_RW(boost_duration);
PROC_FOPS_RW(boost_opp_cluster_0);
PROC_FOPS_RW(boost_opp_cluster_1);
PROC_FOPS_RW(boost_opp_cluster_2);
PROC_FOPS_RW(force_stop_boost);
PROC_FOPS_RW(boost_up);
PROC_FOPS_RW(boost_down);

static int tb_parse_duration(long long value, unsigned int *result)
{
	long long ms;

	if (value < 0)
		return -EINVAL;
	ms = div_s64(value, NSEC_PER_MSEC);
	if (ms < BOOST_DURATION_MIN)
		ms = BOOST_DURATION_MIN;
	if (ms > BOOST_DURATION_MAX)
		ms = BOOST_DURATION_MAX;
	*result = (unsigned int)ms;
	return 0;
}

static int perfmgr_usrtch_proc_show(struct seq_file *m, void *v)
{
	int i;

	mutex_lock(&boost_lock);
	seq_puts(m, "-----------------------------------------------------\n");
	seq_printf(m, "enable:\t%d\n", READ_ONCE(enable));
	seq_printf(m, "touch_opp:\t%d\n", touch_boost_opp);
	for (i = 0; i < policy_num; i++)
		seq_printf(m, "cluster_opp[%d]:\t%d\n", i,
			   boost_opp_cluster[i]);
	seq_printf(m, "duration(ns):\t%llu\n",
		   (unsigned long long)READ_ONCE(boost_duration) * NSEC_PER_MSEC);
	seq_printf(m, "active_time(us):\t%d\n", READ_ONCE(active_time));
#ifdef CONFIG_MTK_FPSGO_V3
	seq_printf(m, "time_to_last_touch(ms):\t%d\n",
		   READ_ONCE(time_to_last_touch));
#endif
	seq_puts(m, "-----------------------------------------------------\n");
	mutex_unlock(&boost_lock);
	return 0;
}

static ssize_t perfmgr_usrtch_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	struct {
		int enable;
		int touch_opp;
		int cluster_opp[CLUSTER_MAX];
		unsigned int duration;
		int active_time;
#ifdef CONFIG_MTK_FPSGO_V3
		int time_to_last_touch;
#endif
		bool disable;
	} next;
	char *buf, *cursor, *tok, *p;
	int val, id, opp, i;
	long long duration;
	int ret = 0;

	buf = perfmgr_copy_from_user_for_proc(ubuf, cnt);
	if (!buf)
		return -EINVAL;
	if (memchr(buf, '\0', cnt)) {
		free_page((unsigned long)buf);
		return -EINVAL;
	}

	for (p = buf; *p; p++) {
		if (*p == '^')
			*p = ' ';
	}
	if (!*strim(buf)) {
		free_page((unsigned long)buf);
		return -EINVAL;
	}
	/* Validate a private snapshot; neither failed writes nor workers see a prefix. */
	mutex_lock(&boost_lock);
	next.enable = READ_ONCE(enable);
	next.touch_opp = touch_boost_opp;
	memcpy(next.cluster_opp, boost_opp_cluster, sizeof(next.cluster_opp));
	next.duration = READ_ONCE(boost_duration);
	next.active_time = READ_ONCE(active_time);
#ifdef CONFIG_MTK_FPSGO_V3
	next.time_to_last_touch = READ_ONCE(time_to_last_touch);
#endif
	next.disable = false;
	cursor = buf;
	while ((tok = tb_next_token(&cursor)) != NULL) {
		if (!strcmp(tok, "enable")) {
			char *arg = tb_next_token(&cursor);

			if (!arg || kstrtoint(arg, 10, &val)) {
				ret = -EINVAL;
				break;
			}
			next.enable = val ? 1 : 0;
			if (!next.enable)
				next.disable = true;
		} else if (!strcmp(tok, "touch_opp")) {
			char *arg = tb_next_token(&cursor);

			if (!arg || kstrtoint(arg, 10, &val)) {
				ret = -EINVAL;
				break;
			}
			if (val >= 0 && val <= TOUCH_OPP_MAX) {
				next.touch_opp = val;
				for (i = 0; i < policy_num; i++)
					next.cluster_opp[i] =
						tb_clamp_opp(val, i);
			} else {
				ret = -EINVAL;
				break;
			}
		} else if (!strcmp(tok, "cluster_opp")) {
			char *arg1 = tb_next_token(&cursor);
			char *arg2 = arg1 ? tb_next_token(&cursor) : NULL;

			if (!arg1 || !arg2 ||
			    kstrtoint(arg1, 10, &id) ||
			    kstrtoint(arg2, 10, &opp)) {
				ret = -EINVAL;
				break;
			}
			if (id >= 0 && id < policy_num &&
			    opp >= -2 && opp <= TOUCH_OPP_MAX) {
				if (opp == -2)
					next.cluster_opp[id] = -1;
				else if (opp == -1)
					next.cluster_opp[id] =
						tb_clamp_opp(next.touch_opp, id);
				else
					next.cluster_opp[id] =
						tb_clamp_opp(opp, id);
			} else {
				ret = -EINVAL;
				break;
			}
		} else if (!strcmp(tok, "duration")) {
			char *arg = tb_next_token(&cursor);

			if (!arg || kstrtoll(arg, 10, &duration)) {
				ret = -EINVAL;
				break;
			}
			ret = tb_parse_duration(duration, &next.duration);
			if (ret)
				break;
		} else if (!strcmp(tok, "active_time")) {
			char *arg = tb_next_token(&cursor);

			if (!arg || kstrtoint(arg, 10, &val)) {
				ret = -EINVAL;
				break;
			}
			if (val < 0)
				val = 0;
			if (val > ACTIVE_TIME_MAX_US)
				val = ACTIVE_TIME_MAX_US;
			next.active_time = val;
#ifdef CONFIG_MTK_FPSGO_V3
		} else if (!strcmp(tok, "time_to_last_touch")) {
			char *arg = tb_next_token(&cursor);

			if (!arg || kstrtoint(arg, 10, &val) || val < 0) {
				ret = -EINVAL;
				break;
			}
			next.time_to_last_touch = val;
#endif
		} else {
			ret = -EINVAL;
			break;
		}
	}

	if (!ret) {
		/* A valid disable/re-enable batch must still discard old pending input. */
		if (next.disable && next.enable)
			tb_set_enable_locked(0);
		touch_boost_opp = next.touch_opp;
		memcpy(boost_opp_cluster, next.cluster_opp,
		       sizeof(boost_opp_cluster));
		WRITE_ONCE(boost_duration, next.duration);
		WRITE_ONCE(active_time, next.active_time);
#ifdef CONFIG_MTK_FPSGO_V3
		WRITE_ONCE(time_to_last_touch, next.time_to_last_touch);
#endif
		tb_set_enable_locked(next.enable);
	}
	mutex_unlock(&boost_lock);
	free_page((unsigned long)buf);
	if (ret)
		return ret;
	return cnt;
}

PROC_FOPS_RW(usrtch);

static void __init tb_free_policies(void)
{
	int i;

	for (i = 0; i < CLUSTER_MAX; i++) {
		if (freq_req_added[i]) {
			freq_qos_remove_request(&freq_min_request[i]);
			freq_req_added[i] = false;
		}
		kfree(opp_table[i]);
		opp_table[i] = NULL;
		opp_count[i] = 0;
	}
	kfree(freq_min_request);
	freq_min_request = NULL;
	policy_num = 0;
}

static int __init tb_init_policies(void)
{
	struct cpufreq_policy *policy;
	struct cpufreq_frequency_table *pos;
	unsigned int *table;
	cpumask_t visited;
	int cpu, p, count, idx, ret;

	/* Bind each OPP table and request to the same referenced policy. */
	freq_min_request = kcalloc(CLUSTER_MAX, sizeof(*freq_min_request),
				   GFP_KERNEL);
	if (!freq_min_request)
		return -ENOMEM;
	cpumask_clear(&visited);
	p = 0;
	for_each_possible_cpu(cpu) {
		if (cpumask_test_cpu(cpu, &visited))
			continue;
		policy = cpufreq_cpu_get(cpu);
		if (!policy)
			continue;
		cpumask_or(&visited, &visited, policy->related_cpus);
		if (p >= CLUSTER_MAX) {
			cpufreq_cpu_put(policy);
			return -E2BIG;
		}

		count = 0;
		if (policy->freq_table) {
			cpufreq_for_each_valid_entry(pos, policy->freq_table) {
				count++;
			}
		}
		if (count <= 0) {
			cpufreq_cpu_put(policy);
			return -EINVAL;
		}

		table = kcalloc(count, sizeof(*table), GFP_KERNEL);
		if (!table) {
			cpufreq_cpu_put(policy);
			return -ENOMEM;
		}
		idx = 0;
		cpufreq_for_each_valid_entry(pos, policy->freq_table)
			table[idx++] = pos->frequency;
		sort(table, count, sizeof(*table), tb_cmp_uint_desc, NULL);

		opp_table[p] = table;
		opp_count[p] = count;
		boost_opp_cluster[p] =
			(count > TOUCH_DEFAULT_OPP) ?
			TOUCH_DEFAULT_OPP : (count - 1);
		ret = freq_qos_add_request(&policy->constraints,
				&freq_min_request[p], FREQ_QOS_MIN, 0);
		cpufreq_cpu_put(policy);
		if (ret < 0) {
			pr_info("freq_qos_add_request fail, policy=%d ret=%d\n",
				p, ret);
			return ret;
		}
		/* Both 0 (unchanged constraint) and 1 are successful adds. */
		freq_req_added[p] = true;
		p++;
	}
	policy_num = p;

	return policy_num ? 0 : -ENODEV;
}

static int __init tb_init_usrtch(void)
{
	if (!perfmgr_tchbst_user_root) {
		pr_info("create /proc/perfmgr/tchbst/user failed\n");
		return -ENOMEM;
	}

	if (!proc_create("usrtch", 0664, perfmgr_tchbst_user_root,
			 &perfmgr_usrtch_proc_fops)) {
		pr_info("create /proc/perfmgr/tchbst/user/usrtch failed\n");
		return -ENOMEM;
	}

	return 0;
}

static int __init touch_boost_init(void)
{
	struct proc_dir_entry *dir;
	int i;
	static const struct {
		const char *name;
		const struct file_operations *fops;
	} entries[] = {
		PROC_ENTRY(enable),
		PROC_ENTRY(boost_duration),
		PROC_ENTRY(boost_opp_cluster_0),
		PROC_ENTRY(boost_opp_cluster_1),
		PROC_ENTRY(boost_opp_cluster_2),
		PROC_ENTRY(force_stop_boost),
		PROC_ENTRY(boost_up),
		PROC_ENTRY(boost_down),
	};
	int ret;

	touch_wq = alloc_ordered_workqueue("touch_boost", WQ_MEM_RECLAIM);
	if (!touch_wq)
		return -ENOMEM;

	INIT_WORK(&touch_boost_work, touch_boost_work_fn);
	INIT_WORK(&touch_timeout_work, touch_timeout_work_fn);
	hrtimer_init(&touch_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	touch_timer.function = touch_timeout;

	for (i = 0; i < CLUSTER_MAX; i++)
		boost_opp_cluster[i] = -1;

	ret = tb_init_policies();
	if (ret) {
		pr_info("policy init failed: %d\n", ret);
		goto err_policies;
	}

	/* Publish writable controls only after locks, timer and QoS are ready. */
	dir = proc_mkdir("touch_boost", NULL);
	if (!dir) {
		ret = -ENOMEM;
		goto err_policies;
	}
	for (i = 0; i < ARRAY_SIZE(entries); i++) {
		if (!proc_create(entries[i].name, 0644, dir, entries[i].fops)) {
			pr_info("create /proc/touch_boost/%s failed\n",
				entries[i].name);
			ret = -ENOMEM;
			goto err_proc;
		}
	}

	ret = tb_init_usrtch();
	if (ret) {
		pr_info("usrtch init failed: %d\n", ret);
		goto err_proc;
	}

#ifdef CONFIG_MTK_FPSGO_V3
	last_touch_time = ktime_get();
#endif
	ret = input_register_handler(&touch_input_handler);
	if (ret) {
		pr_info("input_register_handler failed: %d\n", ret);
		remove_proc_entry("usrtch", perfmgr_tchbst_user_root);
		goto err_proc;
	}

	pr_info("initialized, policies=%d\n", policy_num);
	return 0;

err_proc:
	remove_proc_subtree("touch_boost", NULL);
err_policies:
	tb_set_enable(0);
	hrtimer_cancel(&touch_timer);
	cancel_work_sync(&touch_boost_work);
	cancel_work_sync(&touch_timeout_work);
	destroy_workqueue(touch_wq);
	touch_wq = NULL;
	tb_free_policies();
	return ret;
}

late_initcall_sync(touch_boost_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MediaTek touch boost driver");
