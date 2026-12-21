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

	for (i = 0; i < CORE_MAX; i++)
		seq_printf(m, "%d %d ", core_freq_to_set[i].min,
			   core_freq_to_set[i].max);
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
	if (!freq_req_added[policy])
		goto invalid;

	ret = freq_qos_update_request(&freq_max_request[policy], eff_max);
	if (ret < 0) {
		pr_info("max update fail policy=%d max=%d ret=%d\n",
			policy, eff_max, ret);
		goto out_err;
	}
	ret = freq_qos_update_request(&freq_min_request[policy], min);
	if (ret < 0) {
		pr_info("min update fail policy=%d min=%d ret=%d\n",
			policy, min, ret);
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

	pr_info("initialized, policies=%d\n", policy_num);
	return 0;
}

late_initcall_sync(powerhal_cpu_ctrl_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MediaTek powerhal CPU control");
