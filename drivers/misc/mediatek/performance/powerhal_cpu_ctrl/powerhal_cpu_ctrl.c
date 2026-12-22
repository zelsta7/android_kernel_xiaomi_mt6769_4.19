// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 *
 * Minimal /proc/powerhal_cpu_ctrl/perfserv_freq implementation for 4.19.
 */

#define pr_fmt(fmt) "[powerhal_cpu_ctrl] " fmt

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/sort.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/cpufreq.h>
#include <linux/cpumask.h>
#include <linux/pm_qos.h>
#include <linux/mutex.h>
#include <linux/mm.h>

#include "mtk_perfmgr_internal.h"

#define CLUSTER_MAX	10
#define CORE_MAX	8

struct cpu_freq_limit {
	int min;
	int max;
};

static int policy_num;
static int opp_count[CLUSTER_MAX];
static unsigned int *opp_table[CLUSTER_MAX];
static int cpu_mapping_policy[CORE_MAX];
static struct cpu_freq_limit core_freq_to_set[CORE_MAX];
static struct cpu_freq_limit policy_freq_to_set[CLUSTER_MAX];
static struct freq_qos_request freq_min_request[CLUSTER_MAX];
static struct freq_qos_request freq_max_request[CLUSTER_MAX];
static DEFINE_MUTEX(phcc_lock);

static int phcc_cmp_uint_desc(const void *a, const void *b)
{
	unsigned int va = *(const unsigned int *)a;
	unsigned int vb = *(const unsigned int *)b;

	if (va < vb)
		return 1;
	if (va > vb)
		return -1;
	return 0;
}

static int phcc_parse_freqs(const char __user *ubuf, size_t cnt,
		int *vals, int max_vals)
{
	char *buf, *tmp, *tok;
	int n = 0;

	if (!cnt || cnt >= PAGE_SIZE)
		return -EINVAL;
	buf = perfmgr_copy_from_user_for_proc(ubuf, cnt);
	if (!buf)
		return -EINVAL;
	if (memchr(buf, '\0', cnt)) {
		n = -EINVAL;
		goto out;
	}
	tmp = strim(buf);
	while ((tok = strsep(&tmp, " \t\r\n")) != NULL) {
		if (!*tok)
			continue;
		if (n == max_vals || kstrtoint(tok, 10, &vals[n])) {
			n = -EINVAL;
			break;
		}
		n++;
	}
out:
	free_page((unsigned long)buf);
	return n;
}

/* Update only our requests, never the aggregate constraints of other clients. */
static int phcc_set_policy(int p, const struct cpu_freq_limit *from,
		const struct cpu_freq_limit *to)
{
	struct freq_qos_request *first = &freq_max_request[p];
	struct freq_qos_request *second = &freq_min_request[p];
	int first_val = to->max, second_val = to->min;
	int old_first = from->max;
	int ret, rollback;

	/* Avoid a transient inverted interval when lowering both limits. */
	if (to->max < from->min) {
		first = &freq_min_request[p];
		second = &freq_max_request[p];
		first_val = to->min;
		second_val = to->max;
		old_first = from->min;
	}
	ret = freq_qos_update_request(first, first_val);
	if (ret < 0)
		return ret;
	ret = freq_qos_update_request(second, second_val);
	if (ret < 0) {
		rollback = freq_qos_update_request(first, old_first);
		if (rollback < 0)
			pr_err("policy %d rollback failed: %d\n", p, rollback);
		return ret;
	}
	return 0;
}

/* Caller holds phcc_lock; publish readback only after the whole write succeeds. */
static int phcc_apply_limits(int first, int count,
		const struct cpu_freq_limit *limits)
{
	int i, p, ret, rollback;

	for (i = 0; i < count; i++) {
		p = first + i;
		ret = phcc_set_policy(p, &policy_freq_to_set[p], &limits[i]);
		if (ret < 0) {
			pr_err("policy %d update failed: %d\n", p, ret);
			while (--i >= 0) {
				p = first + i;
				rollback = phcc_set_policy(p, &limits[i],
						&policy_freq_to_set[p]);
				if (rollback < 0)
					pr_err("policy %d rollback failed: %d\n",
						p, rollback);
			}
			return ret;
		}
	}
	for (i = 0; i < count; i++)
		policy_freq_to_set[first + i] = limits[i];
	for (i = 0; i < CORE_MAX; i++) {
		p = cpu_mapping_policy[i];
		if (p >= first && p < first + count)
			core_freq_to_set[i] = policy_freq_to_set[p];
	}
	return 0;
}

static int perfmgr_perfserv_freq_proc_show(struct seq_file *m, void *v)
{
	int i;

	mutex_lock(&phcc_lock);
	for (i = 0; i < CORE_MAX; i++)
		seq_printf(m, "%d %d ", core_freq_to_set[i].min,
			   core_freq_to_set[i].max);
	mutex_unlock(&phcc_lock);
	seq_puts(m, "\n");
	return 0;
}

static ssize_t perfmgr_perfserv_freq_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	struct cpu_freq_limit limit;
	int vals[3];
	int cpu, min, max, policy, ret;
	int eff_max;

	ret = phcc_parse_freqs(ubuf, cnt, vals, ARRAY_SIZE(vals));
	if (ret != ARRAY_SIZE(vals))
		return -EINVAL;

	cpu = vals[0];
	min = vals[1];
	max = vals[2];

	if (cpu < 0 || cpu >= CORE_MAX || cpu >= nr_cpu_ids ||
	    min < 0 || max < 0)
		return -EINVAL;
	policy = cpu_mapping_policy[cpu];
	if (policy < 0 || policy >= policy_num)
		return -EINVAL;
	if (max != 0 && max < min)
		return -EINVAL;
	eff_max = (max != 0) ? max : opp_table[policy][0];
	if (min > opp_table[policy][0] || min > eff_max)
		return -EINVAL;

	limit.min = min;
	limit.max = eff_max;
	mutex_lock(&phcc_lock);
	ret = phcc_apply_limits(policy, 1, &limit);
	mutex_unlock(&phcc_lock);
	if (ret < 0)
		return ret;
	return cnt;
}

PROC_FOPS_RW(perfserv_freq);

static int perfmgr_perfserv_freq_pair_proc_show(struct seq_file *m, void *v)
{
	int i;

	mutex_lock(&phcc_lock);
	for (i = 0; i < policy_num; i++)
		seq_printf(m, "%d %d ", policy_freq_to_set[i].min,
			   policy_freq_to_set[i].max);
	mutex_unlock(&phcc_lock);
	seq_puts(m, "\n");
	return 0;
}

static ssize_t perfmgr_perfserv_freq_pair_proc_write(struct file *file,
		const char __user *ubuf, size_t cnt, loff_t *pos)
{
	int vals[CLUSTER_MAX * 2];
	struct cpu_freq_limit limits[CLUSTER_MAX];
	int n, pairs, i, ret;
	int cluster_max, min, max, eff_max;

	n = phcc_parse_freqs(ubuf, cnt, vals, ARRAY_SIZE(vals));
	if (n < 2 || (n & 1))
		return -EINVAL;

	pairs = n / 2;
	if (pairs != policy_num || pairs <= 0)
		return -EINVAL;

	for (i = 0; i < pairs; i++) {
		min = vals[2 * i];
		max = vals[2 * i + 1];
		cluster_max = opp_table[i][0];
		if (min < 0)
			min = 0;
		if (min > cluster_max)
			min = cluster_max;
		if (max <= 0 || max > cluster_max)
			eff_max = cluster_max;
		else
			eff_max = max;
		if (min > eff_max)
			return -EINVAL;
		limits[i].min = min;
		limits[i].max = eff_max;
	}

	mutex_lock(&phcc_lock);
	ret = phcc_apply_limits(0, pairs, limits);
	mutex_unlock(&phcc_lock);
	if (ret < 0)
		return ret;
	return cnt;
}

static int perfmgr_perfserv_freq_pair_proc_open(struct inode *inode,
		struct file *file)
{
	return single_open(file, perfmgr_perfserv_freq_pair_proc_show,
			   PDE_DATA(inode));
}

static const struct file_operations perfmgr_perfserv_freq_pair_proc_fops = {
	.owner = THIS_MODULE,
	.open = perfmgr_perfserv_freq_pair_proc_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
	.write = perfmgr_perfserv_freq_pair_proc_write,
};

static void __init phcc_cleanup_policies(void)
{
	int p;

	for (p = 0; p < CLUSTER_MAX; p++) {
		if (freq_qos_request_active(&freq_max_request[p]))
			freq_qos_remove_request(&freq_max_request[p]);
		if (freq_qos_request_active(&freq_min_request[p]))
			freq_qos_remove_request(&freq_min_request[p]);
		kfree(opp_table[p]);
		opp_table[p] = NULL;
		opp_count[p] = 0;
	}
	for (p = 0; p < CORE_MAX; p++)
		cpu_mapping_policy[p] = -1;
	memset(core_freq_to_set, 0, sizeof(core_freq_to_set));
	memset(policy_freq_to_set, 0, sizeof(policy_freq_to_set));
	policy_num = 0;
}

static int __init phcc_init_policies(void)
{
	struct cpufreq_policy *policies[CLUSTER_MAX];
	struct cpufreq_policy *policy;
	struct cpufreq_frequency_table *pos;
	unsigned int *table;
	int cpu, p, count, idx, j, ret = 0, nr_policies = 0;

	for_each_possible_cpu(cpu) {
		policy = cpufreq_cpu_get(cpu);
		if (!policy)
			continue;
		for (p = 0; p < nr_policies; p++) {
			if (policies[p] == policy)
				break;
		}
		if (p < nr_policies) {
			cpufreq_cpu_put(policy);
			continue;
		}
		if (nr_policies == CLUSTER_MAX) {
			cpufreq_cpu_put(policy);
			ret = -E2BIG;
			goto out;
		}
		/* Keep discovery and QoS installation on the same policy object. */
		policies[nr_policies++] = policy;

		count = 0;
		if (policy->freq_table) {
			cpufreq_for_each_valid_entry(pos, policy->freq_table) {
				count++;
			}
		}
		if (count <= 0) {
			ret = -EINVAL;
			goto out;
		}

		table = kcalloc(count, sizeof(*table), GFP_KERNEL);
		if (!table) {
			ret = -ENOMEM;
			goto out;
		}
		idx = 0;
		cpufreq_for_each_valid_entry(pos, policy->freq_table)
			table[idx++] = pos->frequency;
		sort(table, count, sizeof(*table), phcc_cmp_uint_desc, NULL);

		opp_table[p] = table;
		opp_count[p] = count;
		ret = freq_qos_add_request(&policy->constraints,
				&freq_min_request[p], FREQ_QOS_MIN, 0);
		if (ret < 0)
			goto out;
		ret = freq_qos_add_request(&policy->constraints,
				&freq_max_request[p], FREQ_QOS_MAX, table[0]);
		if (ret < 0)
			goto out;
		for_each_cpu(j, policy->related_cpus) {
			if (j < CORE_MAX)
				cpu_mapping_policy[j] = p;
		}
	}
	if (!nr_policies) {
		ret = -ENODEV;
		goto out;
	}

	policy_num = nr_policies;
	for (p = 0; p < policy_num; p++) {
		policy_freq_to_set[p].min = 0;
		policy_freq_to_set[p].max = opp_table[p][0];
	}
	for (j = 0; j < CORE_MAX; j++) {
		p = cpu_mapping_policy[j];
		core_freq_to_set[j].min = 0;
		if (p >= 0 && p < policy_num)
			core_freq_to_set[j].max = opp_table[p][0];
		else
			core_freq_to_set[j].max = 0;
	}

out:
	if (ret < 0)
		phcc_cleanup_policies();
	for (p = 0; p < nr_policies; p++)
		cpufreq_cpu_put(policies[p]);
	return ret < 0 ? ret : 0;
}

static int __init phcc_create_perfmgr_entries(struct proc_dir_entry **legacy,
					      struct proc_dir_entry **cpu_ctrl)
{
	*legacy = proc_create("perfserv_freq", 0644, perfmgr_legacy_root,
			      &perfmgr_perfserv_freq_pair_proc_fops);
	if (!*legacy) {
		pr_info("create /proc/perfmgr/legacy/perfserv_freq failed\n");
		return -ENOMEM;
	}

	*cpu_ctrl = proc_create("perfserv_freq", 0644, perfmgr_cpu_ctrl_root,
				&perfmgr_perfserv_freq_pair_proc_fops);
	if (!*cpu_ctrl) {
		pr_info("create /proc/perfmgr/boost_ctrl/cpu_ctrl/perfserv_freq failed\n");
		return -ENOMEM;
	}
	return 0;
}

static int __init powerhal_cpu_ctrl_init(void)
{
	struct proc_dir_entry *dir;
	struct proc_dir_entry *legacy = NULL, *cpu_ctrl = NULL;
	int i, ret;

	for (i = 0; i < CORE_MAX; i++)
		cpu_mapping_policy[i] = -1;
	/* Never publish these required aliases at the proc root by accident. */
	if (!perfmgr_legacy_root || !perfmgr_cpu_ctrl_root)
		return -ENOMEM;

	ret = phcc_init_policies();
	if (ret) {
		pr_err("policy init failed: %d\n", ret);
		return ret;
	}

	dir = proc_mkdir("powerhal_cpu_ctrl", NULL);
	if (!dir) {
		ret = -ENOMEM;
		goto err_policies;
	}

	if (!proc_create("perfserv_freq", 0644, dir,
			 &perfmgr_perfserv_freq_proc_fops)) {
		ret = -ENOMEM;
		goto err_proc;
	}

	ret = phcc_create_perfmgr_entries(&legacy, &cpu_ctrl);
	if (ret)
		goto err_proc;

	pr_info("initialized, policies=%d\n", policy_num);
	return 0;

err_proc:
	/* proc_remove drains active callbacks; retain QoS/tables until all finish. */
	proc_remove(cpu_ctrl);
	proc_remove(legacy);
	proc_remove(dir);
err_policies:
	phcc_cleanup_policies();
	return ret;
}

late_initcall_sync(powerhal_cpu_ctrl_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MediaTek powerhal CPU control");
