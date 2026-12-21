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

#include "mtk_perfmgr_internal.h"

#define CLUSTER_MAX		10
#define TOUCH_TIMEOUT_MS	100
#define BOOST_DURATION_MIN	10
#define BOOST_DURATION_MAX	2000
#define TOUCH_UP		0
#define TOUCH_DOWN		1

static DEFINE_MUTEX(boost_lock);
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
static unsigned int boost_duration = TOUCH_TIMEOUT_MS;
static bool boost_active;
static ktime_t boost_deadline;
static unsigned int boost_gen;

static int tb_copy_int(const char __user *ubuf, size_t cnt, int *value)
{
	char buf[32];
	char *p;

	if (!cnt || cnt >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, cnt))
		return -EFAULT;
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
		boost_gen++;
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
	bool active = false;

	mutex_lock(&boost_lock);
	if (!READ_ONCE(enable))
		goto out;

	for (i = 0; i < policy_num; i++) {
		unsigned int freq = 0;

		if (i < 3 && boost_opp_cluster[i] >= 0 &&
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
		boost_gen++;
		boost_deadline = ktime_add_ms(ktime_get(), boost_duration);
		boost_active = true;
		hrtimer_start(&touch_timer, ms_to_ktime(boost_duration),
			      HRTIMER_MODE_REL);
	} else {
		boost_gen++;
		hrtimer_try_to_cancel(&touch_timer);
		boost_active = false;
	}
out:
	mutex_unlock(&boost_lock);
}

static void touch_input_event(struct input_handle *handle, unsigned int type,
		unsigned int code, int value)
{
	if (type != EV_KEY || code != BTN_TOUCH)
		return;
	if (!READ_ONCE(enable))
		return;
	if ((value == TOUCH_DOWN && READ_ONCE(boost_down)) ||
	    (value == TOUCH_UP && READ_ONCE(boost_up))) {
		if (touch_wq)
			queue_work(touch_wq, &touch_boost_work);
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

static ssize_t perfmgr_enable_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	int value;
	int ret = tb_copy_int(ubuf, cnt, &value);

	if (ret)
		return ret;

	mutex_lock(&boost_lock);
	WRITE_ONCE(enable, value);
	if (!value) {
		boost_gen++;
		hrtimer_try_to_cancel(&touch_timer);
		tb_release_locked();
	}
	mutex_unlock(&boost_lock);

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

	WRITE_ONCE(boost_duration, value);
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
	WRITE_ONCE(boost_up, value);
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
	WRITE_ONCE(boost_down, value);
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
	int value;
	int ret = tb_copy_int(ubuf, cnt, &value);

	if (ret)
		return ret;

	if (value == 1) {
		mutex_lock(&boost_lock);
		boost_gen++;
		hrtimer_try_to_cancel(&touch_timer);
		tb_release_locked();
		force_stop_boost = 0;
		mutex_unlock(&boost_lock);
	} else {
		WRITE_ONCE(force_stop_boost, value);
	}

	return cnt;
}

static int tb_show_opp(int cluster, struct seq_file *m)
{
	if (cluster >= policy_num)
		seq_puts(m, "-1\n");
	else
		seq_printf(m, "%d\n", boost_opp_cluster[cluster]);
	return 0;
}

static ssize_t tb_write_opp(int cluster, const char __user *ubuf, size_t cnt)
{
	int value;
	int ret = tb_copy_int(ubuf, cnt, &value);

	if (ret)
		return ret;
	if (cluster < policy_num && opp_count[cluster] > 0) {
		if (value >= 0 && value < opp_count[cluster])
			boost_opp_cluster[cluster] = value;
		else
			boost_opp_cluster[cluster] = opp_count[cluster] - 1;
	}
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

static int __init tb_init_policies(void)
{
	struct cpufreq_policy *policy;
	struct cpufreq_frequency_table *pos;
	unsigned int *table;
	int cpu, next_cpu, p, count, idx, ret;

	p = 0;
	for_each_possible_cpu(cpu) {
		policy = cpufreq_cpu_get(cpu);
		if (!policy)
			continue;
		if (p >= CLUSTER_MAX) {
			cpufreq_cpu_put(policy);
			break;
		}

		count = 0;
		if (policy->freq_table) {
			cpufreq_for_each_valid_entry(pos, policy->freq_table) {
				count++;
			}
		}
		if (count <= 0) {
			cpufreq_cpu_put(policy);
			continue;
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
		boost_opp_cluster[p] = -1;
		p++;

		next_cpu = cpumask_last(policy->related_cpus);
		cpufreq_cpu_put(policy);
		cpu = next_cpu;
	}
	policy_num = p;

	if (policy_num > 0) {
		freq_min_request = kcalloc(policy_num,
				sizeof(*freq_min_request), GFP_KERNEL);
		if (!freq_min_request)
			return -ENOMEM;
	}

	p = 0;
	for_each_possible_cpu(cpu) {
		policy = cpufreq_cpu_get(cpu);
		if (!policy)
			continue;
		if (p >= policy_num) {
			cpufreq_cpu_put(policy);
			break;
		}
		count = 0;
		if (policy->freq_table) {
			cpufreq_for_each_valid_entry(pos, policy->freq_table) {
				count++;
			}
		}
		if (count <= 0) {
			cpufreq_cpu_put(policy);
			continue;
		}
		ret = freq_qos_add_request(&policy->constraints,
				&freq_min_request[p], FREQ_QOS_MIN, 0);
		if (ret < 0)
			pr_info("freq_qos_add_request fail, policy=%d ret=%d\n",
				p, ret);
		else
			freq_req_added[p] = true;
		p++;

		next_cpu = cpumask_last(policy->related_cpus);
		cpufreq_cpu_put(policy);
		cpu = next_cpu;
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

	dir = proc_mkdir("touch_boost", NULL);
	if (!dir)
		return -ENOMEM;

	for (i = 0; i < ARRAY_SIZE(entries); i++) {
		if (!proc_create(entries[i].name, 0644, dir, entries[i].fops))
			pr_info("create /proc/touch_boost/%s failed\n",
				entries[i].name);
	}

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
	if (ret)
		pr_info("policy init failed: %d\n", ret);

	ret = input_register_handler(&touch_input_handler);
	if (ret)
		pr_info("input_register_handler failed: %d\n", ret);

	pr_info("initialized, policies=%d\n", policy_num);
	return 0;
}

late_initcall_sync(touch_boost_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MediaTek touch boost driver");
