// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#define pr_fmt(fmt) "[topo_ctrl]"fmt

#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/topology.h>
#include <sched/sched.h>

#include "topo_ctrl.h"
#include "boost_ctrl.h"
#include "mtk_perfmgr_internal.h"

/* data type */
struct topo_plat_cluster_info {
	unsigned int core_num;
	unsigned int cpu_id;	/* cpu id of the dvfs policy owner */
	struct cpumask cpus;
};

/* global variable */
int topo_cluster_num;

static int *calc_cpu_cap, *calc_cpu_num;
static int  s_clstr_core, b_clstr_core;

static struct topo_plat_cluster_info *topo_cluster_info;
static struct proc_dir_entry *topo_proc_dir;

int topo_ctrl_get_nr_clusters(void)
{
	return topo_cluster_num;
}
EXPORT_SYMBOL(topo_ctrl_get_nr_clusters);

/***************************************/
static int topo_platform_init(void)
{
	int i, cpu, clus_id;

	/* get cluster num */
	topo_cluster_num = arch_nr_clusters();
	if (topo_cluster_num <= 0)
		return -ENODEV;

	topo_cluster_info =	kcalloc(topo_cluster_num,
		sizeof(struct topo_plat_cluster_info), GFP_KERNEL);
	if (!topo_cluster_info) {
		topo_cluster_num = 0;
		return -ENOMEM;
	}

	/* Preserve real CPU membership rather than assuming contiguous IDs. */
	for_each_possible_cpu(cpu) {
		clus_id = arch_cpu_cluster_id(cpu);
		if (clus_id < 0 || clus_id >= topo_cluster_num)
			return -EINVAL;
		topo_cluster_info[clus_id].core_num++;
		cpumask_set_cpu(cpu, &topo_cluster_info[clus_id].cpus);
	}

	for (i = 0; i < topo_cluster_num; i++) {
		if (!topo_cluster_info[i].core_num)
			return -EINVAL;
		topo_cluster_info[i].cpu_id =
			cpumask_first(&topo_cluster_info[i].cpus);
	}
	return 0;
}

static void calc_min_cpucap(void)
{

	int i, min = INT_MAX, max = 0;

	for (i = 0; i < topo_cluster_num ; i++) {
		calc_cpu_num[i] = topo_cluster_info[i].core_num;
		calc_cpu_cap[i] =
			(int)capacity_orig_of(topo_cluster_info[i].cpu_id);

		if (calc_cpu_cap[i] < min) {
			s_clstr_core = i;
			min = calc_cpu_cap[i];
		}
		if (calc_cpu_cap[i] > max) {
			b_clstr_core = i;
			max = calc_cpu_cap[i];
		}
	}
}

int get_min_clstr_cap(void)
{
	/*get smallest cluster num*/
	return s_clstr_core;
}

int get_max_clstr_cap(void)
{
	/*get biggest cluster num*/
	return b_clstr_core;
}

static int perfmgr_glb_info_proc_show(struct seq_file *m, void *v)
{
	int i;

	seq_printf(m, "perfmgr_clusters : %d\n", topo_cluster_num);

	for (i = 0 ; i < topo_cluster_num ; i++) {
		seq_printf(m, "calc_cpu_cap[%d]:%d\n", i, calc_cpu_cap[i]);
		seq_printf(m, "calc_cpu_num[%d]:%d\n", i, calc_cpu_num[i]);
	}
	seq_printf(m, "s_clstr_core : %d\n", s_clstr_core);
	seq_printf(m, "b_clstr_core : %d\n", b_clstr_core);
	return 0;
}

static int perfmgr_topo_ctrl_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%d\n", topo_cluster_num);
	return 0;
}

static int perfmgr_is_big_little_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%d\n", (topo_cluster_num) > 1 ? 1 : 0);
	return 0;
}

static int perfmgr_nr_clusters_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%d\n", topo_cluster_num);
	return 0;
}

static int perfmgr_cpus_per_cluster_proc_show(struct seq_file *m, void *v)
{
	int i;

	for (i = 0; i < topo_cluster_num; i++)
		seq_printf(m, "cluster%d: %0lx\n", i,
			*cpumask_bits(&topo_cluster_info[i].cpus));

	return 0;
}

PROC_FOPS_RO(topo_ctrl);
PROC_FOPS_RO(glb_info);
PROC_FOPS_RO(is_big_little);
PROC_FOPS_RO(nr_clusters);
PROC_FOPS_RO(cpus_per_cluster);

/************************************************/
int topo_ctrl_init(struct proc_dir_entry *parent)
{
	int ret;
	size_t i;

	struct pentry {
		const char *name;
		const struct file_operations *fops;
	};

	const struct pentry entries[] = {
		PROC_ENTRY(topo_ctrl),
		PROC_ENTRY(glb_info),
		PROC_ENTRY(is_big_little),
		PROC_ENTRY(nr_clusters),
		PROC_ENTRY(cpus_per_cluster),
	};

	if (!parent)
		return -EINVAL;
	ret = topo_platform_init();
	if (ret)
		goto err;
	calc_cpu_cap = kcalloc(topo_cluster_num, sizeof(int), GFP_KERNEL);
	calc_cpu_num = kcalloc(topo_cluster_num, sizeof(int), GFP_KERNEL);
	if (!calc_cpu_cap || !calc_cpu_num) {
		ret = -ENOMEM;
		goto err;
	}
	calc_min_cpucap();

	/* Readers must never observe uninitialized arrays. */
	topo_proc_dir = proc_mkdir("topo_ctrl", parent);
	if (!topo_proc_dir) {
		ret = -ENOMEM;
		goto err;
	}

	/* create procfs */
	for (i = 0; i < ARRAY_SIZE(entries); i++) {
		if (!proc_create(entries[i].name, 0644,
					topo_proc_dir, entries[i].fops)) {
			pr_debug("%s(), create /topo_ctrl%s failed\n",
					__func__, entries[i].name);
			ret = -ENOMEM;
			goto err;
		}
	}

	return 0;
err:
	topo_ctrl_exit();
	return ret;
}

void topo_ctrl_exit(void)
{
	/* proc_remove drains in-flight readers before their arrays are freed. */
	proc_remove(topo_proc_dir);
	topo_proc_dir = NULL;
	kfree(topo_cluster_info);
	kfree(calc_cpu_cap);
	kfree(calc_cpu_num);
	topo_cluster_info = NULL;
	calc_cpu_cap = NULL;
	calc_cpu_num = NULL;
	topo_cluster_num = 0;
	s_clstr_core = 0;
	b_clstr_core = 0;
}

