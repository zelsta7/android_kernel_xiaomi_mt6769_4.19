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
static struct freq_qos_request *freq_min_request;
static struct freq_qos_request *freq_max_request;
static bool freq_req_added[CLUSTER_MAX];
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
	char *buf, *s, *tok, *tmp;
	int vals[3];
	int n = 0;
	int cpu, min, max, policy, i, ret;
	int eff_max;

	buf = perfmgr_copy_from_user_for_proc(ubuf, cnt);
	if (!buf)
		return -EINVAL;

	s = strim(buf);
	tmp = s;
	while ((tok = strsep(&tmp, " \t\r\n")) != NULL) {
		if (!*tok)
			continue;
		if (n >= 3 || kstrtoint(tok, 10, &vals[n]))
			goto invalid;
		if (vals[n] < 0)
			goto invalid;
		n++;
	}
	if (n != 3)
		goto invalid;

	cpu = vals[0];
	min = vals[1];
	max = vals[2];

	if (cpu < 0 || cpu >= CORE_MAX || cpu >= nr_cpu_ids)
		goto invalid;
	policy = cpu_mapping_policy[cpu];
	if (policy < 0 || policy >= policy_num)
		goto invalid;
	if (max != 0 && max < min)
		goto invalid;
	eff_max = (max != 0) ? max : opp_table[policy][0];
	if (min > opp_table[policy][0] || min > eff_max)
		goto invalid;

	mutex_lock(&phcc_lock);
	if (!freq_req_added[policy]) {
		mutex_unlock(&phcc_lock);
		goto invalid;
	}

	ret = freq_qos_update_request(&freq_max_request[policy], eff_max);
	if (ret < 0) {
		pr_info("max update fail policy=%d max=%d ret=%d\n",
			policy, eff_max, ret);
		mutex_unlock(&phcc_lock);
		goto out_err;
	}
	ret = freq_qos_update_request(&freq_min_request[policy], min);
	if (ret < 0) {
		pr_info("min update fail policy=%d min=%d ret=%d\n",
			policy, min, ret);
		mutex_unlock(&phcc_lock);
		goto out_err;
	}

	policy_freq_to_set[policy].min = min;
	policy_freq_to_set[policy].max = eff_max;
	for (i = 0; i < CORE_MAX; i++) {
		if (cpu_mapping_policy[i] == policy) {
			core_freq_to_set[i].min = min;
			core_freq_to_set[i].max = eff_max;
		}
	}
	mutex_unlock(&phcc_lock);

	free_page((unsigned long)buf);
	return cnt;

out_err:
	free_page((unsigned long)buf);
	return ret;
invalid:
	free_page((unsigned long)buf);
	return -EINVAL;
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
	char *buf, *s, *tok, *tmp;
	int vals[CLUSTER_MAX * 2];
	int mins[CLUSTER_MAX], maxs[CLUSTER_MAX];
	int n = 0;
	int pairs, i, j, ret = 0;
	int cluster_max, min, max, eff_max;

	buf = perfmgr_copy_from_user_for_proc(ubuf, cnt);
	if (!buf)
		return -EINVAL;

	s = strim(buf);
	tmp = s;
	while ((tok = strsep(&tmp, " \t\r\n")) != NULL) {
		if (!*tok)
			continue;
		if (n >= CLUSTER_MAX * 2 ||
		    kstrtoint(tok, 10, &vals[n]))
			goto invalid;
		n++;
	}
	if (n < 2 || (n & 1))
		goto invalid;

	pairs = n / 2;
	if (pairs != policy_num || pairs <= 0)
		goto invalid;

	mutex_lock(&phcc_lock);
	for (i = 0; i < pairs; i++) {
		min = vals[2 * i];
		max = vals[2 * i + 1];
		if (!freq_req_added[i] || opp_count[i] <= 0) {
			ret = -EINVAL;
			goto unlock_err;
		}

		cluster_max = opp_table[i][0];
		if (min < 0)
			min = 0;
		if (min > cluster_max)
			min = cluster_max;
		if (max <= 0 || max > cluster_max)
			eff_max = cluster_max;
		else
			eff_max = max;
		if (min > eff_max) {
			ret = -EINVAL;
			goto unlock_err;
		}
		mins[i] = min;
		maxs[i] = eff_max;
	}

	for (i = 0; i < pairs; i++) {
		ret = freq_qos_update_request(&freq_max_request[i], maxs[i]);
		if (ret < 0) {
			pr_info("pair max update fail policy=%d max=%d ret=%d\n",
				i, maxs[i], ret);
			goto unlock_err;
		}
		ret = freq_qos_update_request(&freq_min_request[i], mins[i]);
		if (ret < 0) {
			pr_info("pair min update fail policy=%d min=%d ret=%d\n",
				i, mins[i], ret);
			goto unlock_err;
		}

		policy_freq_to_set[i].min = mins[i];
		policy_freq_to_set[i].max = maxs[i];
		for (j = 0; j < CORE_MAX; j++) {
			if (cpu_mapping_policy[j] == i) {
				core_freq_to_set[j].min = mins[i];
				core_freq_to_set[j].max = maxs[i];
			}
		}
	}
	mutex_unlock(&phcc_lock);
	free_page((unsigned long)buf);
	return cnt;

unlock_err:
	mutex_unlock(&phcc_lock);
	if (ret >= 0)
		ret = -EINVAL;
	free_page((unsigned long)buf);
	return ret;
invalid:
	free_page((unsigned long)buf);
	return -EINVAL;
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

static int __init phcc_init_policies(void)
{
	struct cpufreq_policy *policy;
	struct cpufreq_frequency_table *pos;
	unsigned int *table;
	int cpu, next_cpu, p, count, idx, j, ret;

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
		sort(table, count, sizeof(*table), phcc_cmp_uint_desc, NULL);

		opp_table[p] = table;
		opp_count[p] = count;
		for_each_cpu(j, policy->related_cpus) {
			if (j < CORE_MAX)
				cpu_mapping_policy[j] = p;
		}
		p++;

		next_cpu = cpumask_last(policy->related_cpus);
		cpufreq_cpu_put(policy);
		cpu = next_cpu;
	}
	policy_num = p;

	if (policy_num > 0) {
		freq_min_request = kcalloc(policy_num,
				sizeof(*freq_min_request), GFP_KERNEL);
		freq_max_request = kcalloc(policy_num,
				sizeof(*freq_max_request), GFP_KERNEL);
		if (!freq_min_request || !freq_max_request)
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
		if (!ret)
			ret = freq_qos_add_request(&policy->constraints,
					&freq_max_request[p], FREQ_QOS_MAX,
					opp_table[p][0]);
		if (ret < 0) {
			pr_info("freq_qos_add_request fail, policy=%d ret=%d\n",
				p, ret);
			freq_qos_remove_request(&freq_min_request[p]);
		} else {
			freq_req_added[p] = true;
		}
		p++;

		next_cpu = cpumask_last(policy->related_cpus);
		cpufreq_cpu_put(policy);
		cpu = next_cpu;
	}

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

	return 0;
}

static void __init phcc_create_perfmgr_entries(void)
{
	if (!perfmgr_legacy_root) {
		pr_info("create /proc/perfmgr/legacy failed\n");
	} else if (!proc_create("perfserv_freq", 0644, perfmgr_legacy_root,
			&perfmgr_perfserv_freq_pair_proc_fops)) {
		pr_info("create /proc/perfmgr/legacy/perfserv_freq failed\n");
	}

	if (!perfmgr_cpu_ctrl_root) {
		pr_info("create /proc/perfmgr/boost_ctrl/cpu_ctrl failed\n");
	} else if (!proc_create("perfserv_freq", 0644,
			perfmgr_cpu_ctrl_root,
			&perfmgr_perfserv_freq_pair_proc_fops)) {
		pr_info("create /proc/perfmgr/boost_ctrl/cpu_ctrl/perfserv_freq failed\n");
	}
}

static int __init powerhal_cpu_ctrl_init(void)
{
	struct proc_dir_entry *dir;
	int i, ret;

	for (i = 0; i < CORE_MAX; i++)
		cpu_mapping_policy[i] = -1;

	dir = proc_mkdir("powerhal_cpu_ctrl", NULL);
	if (!dir)
		return -ENOMEM;

	if (!proc_create("perfserv_freq", 0644, dir,
			 &perfmgr_perfserv_freq_proc_fops))
		pr_info("create /proc/powerhal_cpu_ctrl/perfserv_freq failed\n");

	ret = phcc_init_policies();
	if (ret)
		pr_info("policy init failed: %d\n", ret);

	phcc_create_perfmgr_entries();

	pr_info("initialized, policies=%d\n", policy_num);
	return 0;
}

late_initcall_sync(powerhal_cpu_ctrl_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MediaTek powerhal CPU control");
