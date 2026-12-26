// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/pm_opp.h>
#include <linux/pid.h>
#include <linux/proc_fs.h>
#include <linux/rcupdate.h>
#include <linux/sched.h>
#include <linux/sched/signal.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/soc/mediatek/mtk_dvfsrc.h>
#if !defined(CONFIG_MACH_MT6771)
#include <linux/soc/mediatek/mtk-pm-qos.h>
#endif

#ifdef MTK_K14_DRM_BOOST
#if defined(MTK_QOS_SUPPORT)
#include <linux/pm_qos.h>
#include <helio-dvfsrc-opp.h>

#if defined(CONFIG_MACH_MT6771)
#define MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE PM_QOS_DDR_OPP_DEFAULT_VALUE
#define MTK_PM_QOS_DDR_OPP PM_QOS_DDR_OPP
#endif

#endif

#if defined(CONFIG_MTK_DRAMC)
#include "mtk_dramc.h"
#endif

#if defined(VCORE_DVFS_OPP_SUPPORT)
#include <mtk_vcorefs_governor.h>
#include <mtk_vcorefs_manager.h>
#endif

#include "mtk_perfmgr_internal.h"
#include "boost_ctrl.h"

#ifdef CONFIG_MEDIATEK_DRAMC
#include <dramc.h>
#endif

static int ddr_type;
static struct proc_dir_entry *dram_fallback_dir;
static bool dram_fallback_owned;
#ifdef MTK_QOS_SUPPORT
/* QoS Method */
static int ddr_now;
static int ddr_lp5_now;
static int ddr_lp5_hfr_now;
static struct mtk_pm_qos_request emi_request;
static struct mtk_pm_qos_request emi_request_lp5;
static struct mtk_pm_qos_request emi_request_lp5_hfr;
static int emi_opp;
static int dfps;
static int hfr_fps;
#endif

#ifdef VCORE_DVFS_OPP_SUPPORT
static int vcore_now;
#endif
#endif

#define DRAM_CLIENT_MAX	16

struct dram_ddr_client {
	struct pid *pid;
	int val;
};

static bool dram_client_alive(struct pid *pid)
{
	bool alive;

	rcu_read_lock();
	alive = pid_task(pid, PIDTYPE_PID) != NULL;
	rcu_read_unlock();
	return alive;
}

static void dram_clear_client(struct dram_ddr_client *client)
{
	if (client->pid)
		put_pid(client->pid);
	memset(client, 0, sizeof(*client));
}

/* Caller serializes access to the client table. */
static void dram_prune_clients(struct dram_ddr_client *clients)
{
	int i;

	for (i = 0; i < DRAM_CLIENT_MAX; i++) {
		if (clients[i].pid && !dram_client_alive(clients[i].pid))
			dram_clear_client(&clients[i]);
	}
}

/* Caller serializes access to the client table. */
static int dram_get_client_locked(struct dram_ddr_client *clients)
{
	struct pid *pid = task_tgid(current);
	int i, free_idx = -1;

	for (i = 0; i < DRAM_CLIENT_MAX; i++) {
		if (clients[i].pid == pid)
			return i;
		if (!clients[i].pid)
			free_idx = i;
	}
	if (free_idx < 0)
		return -EBUSY;

	clients[free_idx].pid = get_pid(pid);
	clients[free_idx].val = -1;
	return free_idx;
}

/* Caller serializes access to the client table. */
static void dram_clear_clients(struct dram_ddr_client *clients)
{
	int i;

	for (i = 0; i < DRAM_CLIENT_MAX; i++)
		dram_clear_client(&clients[i]);
}

struct mtk_dram_ctrl {
	struct device *dev;
	struct proc_dir_entry *proc_dir;
	int num_perf;
	int *perfs;
	int curr_opp;
	int qos_ctrl;
	struct mtk_pm_qos_request ddr_request;
	struct dram_ddr_client clients[DRAM_CLIENT_MAX];
};

/* Register/unregister may invoke probe/remove synchronously: use two locks. */
static DEFINE_MUTEX(dram_ctrl_lifecycle_lock);
static DEFINE_MUTEX(dram_ctrl_lock);
/* DTS fops stay callable during rundown, so they never take dram_ctrl_lock. */
static DEFINE_MUTEX(dram_clients_lock);
static struct proc_dir_entry *dram_proc_parent;
static struct mtk_dram_ctrl *dram_owner;
static bool dram_driver_registered;

void dram_ctl_update_dfrc_fps(int fps)
{
#ifdef MTK_K14_DRM_BOOST
#ifdef MTK_QOS_SUPPORT
	mutex_lock(&dram_ctrl_lock);
	if (!dram_fallback_owned)
		goto out;

	if (fps == dfps || fps <= 0)
		goto out;

	dfps = fps;

#ifdef CONFIG_MEDIATEK_DRAMC
	if (ddr_lp5_now == -1 && ddr_lp5_hfr_now == -1)
		goto out;

	if (mtk_dramc_get_ddr_type() != TYPE_LPDDR5)
		goto out;

	if (ddr_lp5_now != -1 && dfps <= hfr_fps)
		mtk_pm_qos_update_request(&emi_request_lp5, ddr_lp5_now);
	else if (ddr_lp5_hfr_now != -1 && dfps > hfr_fps)
		mtk_pm_qos_update_request(&emi_request_lp5_hfr, ddr_lp5_hfr_now);
	else if (ddr_lp5_now != -1)
		mtk_pm_qos_update_request(&emi_request_lp5, -1);
	else
		mtk_pm_qos_update_request(&emi_request_lp5_hfr, -1);
#endif

out:
	mutex_unlock(&dram_ctrl_lock);
#endif

#endif
}

/* Caller holds dram_clients_lock; apply the strongest active writer's request. */
static void dram_apply_dts_locked(struct mtk_dram_ctrl *dram_ctrl, int raw_val)
{
	int i, best_val = -1;
	int best_state = MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE;

	for (i = 0; i < DRAM_CLIENT_MAX; i++) {
		int val = dram_ctrl->clients[i].val;
		int state;

		if (!dram_ctrl->clients[i].pid ||
		    val < 0 || val >= dram_ctrl->num_perf)
			continue;
		state = dram_ctrl->perfs[val];
		if (best_val < 0 || state < best_state) {
			best_state = state;
			best_val = val;
		}
	}

	if (dram_ctrl->qos_ctrl) {
		mtk_pm_qos_update_request(&dram_ctrl->ddr_request,
			best_val >= 0 ? best_state :
			MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE);
	} else {
		dev_pm_genpd_set_performance_state(dram_ctrl->dev,
			best_val >= 0 ? best_state : 0);
	}

	WRITE_ONCE(dram_ctrl->curr_opp, best_val >= 0 ? best_val : raw_val);
}

static ssize_t ddr_ctrl_proc_write(struct file *filp, const char *ubuf,
		size_t cnt, loff_t *data)
{
	struct mtk_dram_ctrl *dram_ctrl = PDE_DATA(file_inode(filp));

	char buf[64];
	int val;
	int idx;
	int ret;

	if (cnt >= sizeof(buf)) {
		pr_debug("ddr_write cnt >= sizeof\n");
		return -EINVAL;
	}
	if (copy_from_user(buf, ubuf, cnt)) {
		pr_debug("ddr_write copy_from_user\n");
		return -EFAULT;
	}
	buf[cnt] = 0;
	ret = kstrtoint(buf, 10, &val);
	if (ret < 0) {
		pr_debug("ddr_write ret < 0\n");
		return ret;
	}

	mutex_lock(&dram_clients_lock);
	dram_prune_clients(dram_ctrl->clients);
	idx = dram_get_client_locked(dram_ctrl->clients);
	if (idx < 0) {
		mutex_unlock(&dram_clients_lock);
		return idx;
	}
	dram_ctrl->clients[idx].val = val;
	dram_apply_dts_locked(dram_ctrl, val);
	mutex_unlock(&dram_clients_lock);

	return cnt;
}

static int ddr_ctrl_proc_show(struct seq_file *m, void *v)
{
	struct mtk_dram_ctrl *dram_ctrl = m->private;
	int val;

	mutex_lock(&dram_clients_lock);
	dram_prune_clients(dram_ctrl->clients);
	dram_apply_dts_locked(dram_ctrl, READ_ONCE(dram_ctrl->curr_opp));
	val = READ_ONCE(dram_ctrl->curr_opp);
	mutex_unlock(&dram_clients_lock);

	seq_printf(m, "%d\n", val);

	return 0;
}

static int ddr_ctrl_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, ddr_ctrl_proc_show, PDE_DATA(inode));
}

static const struct file_operations ddr_ctrl_proc_fops = {
	.owner		= THIS_MODULE,
	.open		= ddr_ctrl_proc_open,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.release	= single_release,
	.write		= ddr_ctrl_proc_write,
};

static int mtk_dram_ctrl_probe(struct platform_device *pdev)
{
	struct mtk_dram_ctrl *dram_ctrl;
	struct device *dev = &pdev->dev;
	struct device_node *node = pdev->dev.of_node;
	int i;
	int ret;

	mutex_lock(&dram_ctrl_lock);
	if (!dram_proc_parent) {
		ret = -ENODEV;
		goto unlock;
	}
	/* The legacy ABI has one dram_ctrl directory, not one per device. */
	if (dram_owner
#ifdef MTK_K14_DRM_BOOST
		|| dram_fallback_owned
#endif
	) {
		ret = -EBUSY;
		goto unlock;
	}

	dram_ctrl = devm_kzalloc(dev, sizeof(*dram_ctrl), GFP_KERNEL);
	if (!dram_ctrl) {
		ret = -ENOMEM;
		goto unlock;
	}

	dram_ctrl->num_perf = of_count_phandle_with_args(node,
		   "required-opps", NULL);

	if (dram_ctrl->num_perf > 0) {
		dram_ctrl->perfs = devm_kzalloc(&pdev->dev,
			 dram_ctrl->num_perf * sizeof(int),
			GFP_KERNEL);

		if (!dram_ctrl->perfs) {
			ret = -ENOMEM;
			goto unlock;
		}

		for (i = 0; i < dram_ctrl->num_perf; i++) {
			dram_ctrl->perfs[i] =
				dvfsrc_get_required_opp_performance_state(node, i);
		}
	} else
		dram_ctrl->num_perf = 0;

	if (of_device_is_compatible(node, "mediatek,dram-qosctrl")) {
		mtk_pm_qos_add_request(&dram_ctrl->ddr_request,
			MTK_PM_QOS_DDR_OPP,
			MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE);
		dram_ctrl->qos_ctrl = 1;
	}

	dram_ctrl->curr_opp = dram_ctrl->num_perf;
	dram_ctrl->dev = dev;
	dram_owner = dram_ctrl;

	dram_ctrl->proc_dir = proc_mkdir("dram_ctrl", dram_proc_parent);
	if (!dram_ctrl->proc_dir) {
		pr_debug("drams_dir not create success\n");
		ret = -ENOMEM;
		goto remove_proc;
	}

	if (!proc_create_data("ddr", 0644, dram_ctrl->proc_dir,
			&ddr_ctrl_proc_fops, dram_ctrl)) {
		ret = -ENOMEM;
		goto remove_proc;
	}

	platform_set_drvdata(pdev, dram_ctrl);
	mutex_unlock(&dram_ctrl_lock);
	return 0;

remove_proc:
	/*
	 * DTS callbacks use device state, not dram_ctrl_lock. Keep the owner
	 * serialized until rundown completes so fallback cannot miss a probe
	 * that is still unwinding.
	 */
	proc_remove(dram_ctrl->proc_dir);
	mutex_lock(&dram_clients_lock);
	dram_clear_clients(dram_ctrl->clients);
	mutex_unlock(&dram_clients_lock);
	if (dram_ctrl->qos_ctrl)
		mtk_pm_qos_remove_request(&dram_ctrl->ddr_request);
	dram_owner = NULL;
unlock:
	mutex_unlock(&dram_ctrl_lock);
	return ret;
}

static int mtk_dram_ctrl_remove(struct platform_device *pdev)
{
	struct mtk_dram_ctrl *dram_ctrl = platform_get_drvdata(pdev);

	if (!dram_ctrl)
		return 0;

	mutex_lock(&dram_ctrl_lock);
	/* Drain open/read/write/release before QoS or devm state can disappear. */
	proc_remove(dram_ctrl->proc_dir);
	mutex_lock(&dram_clients_lock);
	dram_clear_clients(dram_ctrl->clients);
	mutex_unlock(&dram_clients_lock);
	if (dram_ctrl->qos_ctrl)
		mtk_pm_qos_remove_request(&dram_ctrl->ddr_request);
	else
		dev_pm_genpd_set_performance_state(dram_ctrl->dev, 0);

	dram_owner = NULL;
	platform_set_drvdata(pdev, NULL);
	mutex_unlock(&dram_ctrl_lock);
	return 0;
}


static const struct of_device_id mtk_dram_ctrl_of_match[] = {
	{
		.compatible = "mediatek,dram-ctrl",
	}, {
		.compatible = "mediatek,dram-qosctrl",
	}, {
		/* sentinel */
	},
};

static struct platform_driver mtk_dram_ctrl_driver = {
	.probe	= mtk_dram_ctrl_probe,
	.remove	= mtk_dram_ctrl_remove,
	.driver = {
		.name = "mtk-dram_ctrl",
		.of_match_table = of_match_ptr(mtk_dram_ctrl_of_match),
	},
};

#ifdef MTK_K14_DRM_BOOST
#ifdef MTK_QOS_SUPPORT
static ssize_t perfmgr_ddr_lp5_hfr_proc_write(struct file *filp,
		const char *ubuf, size_t cnt, loff_t *data)
{
	char buf[64];
	int val;
	int ret;

	if (cnt >= sizeof(buf)) {
		pr_debug("ddr_write cnt >= sizeof\n");
		return -EINVAL;
	}
	if (copy_from_user(buf, ubuf, cnt)) {
		pr_debug("ddr_write copy_from_user\n");
		return -EFAULT;
	}
	buf[cnt] = 0;
	ret = kstrtoint(buf, 10, &val);
	if (ret < 0) {
		pr_debug("ddr_write ret < 0\n");
		return ret;
	}
	if (val < -1 || val > emi_opp) {
		pr_debug("UNREQ\n");
		return -1;
	}

	mutex_lock(&dram_ctrl_lock);
	ddr_lp5_hfr_now = val;

#ifdef CONFIG_MEDIATEK_DRAMC
	if (mtk_dramc_get_ddr_type() == TYPE_LPDDR5
		&& dfps > hfr_fps)
		mtk_pm_qos_update_request(&emi_request_lp5_hfr, val);
#endif
	mutex_unlock(&dram_ctrl_lock);

	return cnt;
}

static int perfmgr_ddr_lp5_hfr_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%d\n", READ_ONCE(ddr_lp5_hfr_now));
	return 0;
}
PROC_FOPS_RW(ddr_lp5_hfr);

static ssize_t perfmgr_ddr_lp5_proc_write(struct file *filp, const char *ubuf,
		size_t cnt, loff_t *data)
{
	char buf[64];
	int val;
	int ret;

	if (cnt >= sizeof(buf)) {
		pr_debug("ddr_write cnt >= sizeof\n");
		return -EINVAL;
	}
	if (copy_from_user(buf, ubuf, cnt)) {
		pr_debug("ddr_write copy_from_user\n");
		return -EFAULT;
	}
	buf[cnt] = 0;
	ret = kstrtoint(buf, 10, &val);
	if (ret < 0) {
		pr_debug("ddr_write ret < 0\n");
		return ret;
	}
	if (val < -1 || val > emi_opp) {
		pr_debug("UNREQ\n");
		return -1;
	}

	mutex_lock(&dram_ctrl_lock);
	ddr_lp5_now = val;

#ifdef CONFIG_MEDIATEK_DRAMC
	if (mtk_dramc_get_ddr_type() == TYPE_LPDDR5
		&& dfps <= hfr_fps)
		mtk_pm_qos_update_request(&emi_request_lp5, val);
#endif
	mutex_unlock(&dram_ctrl_lock);

	return cnt;
}

static int perfmgr_ddr_lp5_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%d\n", READ_ONCE(ddr_lp5_now));
	return 0;
}
PROC_FOPS_RW(ddr_lp5);

static struct dram_ddr_client fallback_ddr_clients[DRAM_CLIENT_MAX];

/* Caller holds dram_ctrl_lock; return the strongest active writer's OPP. */
static int dram_fallback_aggregate_locked(void)
{
	int i, best = -1;

	for (i = 0; i < DRAM_CLIENT_MAX; i++) {
		int val = fallback_ddr_clients[i].val;

		if (!fallback_ddr_clients[i].pid || val < 0)
			continue;
		if (best < 0 || val < best)
			best = val;
	}
	return best;
}

static ssize_t perfmgr_ddr_proc_write(struct file *filp, const char *ubuf,
		size_t cnt, loff_t *data)
{
	char buf[64];
	int val;
	int idx;
	int agg;
	int ret;

	if (cnt >= sizeof(buf)) {
		pr_debug("ddr_write cnt >= sizeof\n");
		return -EINVAL;
	}
	if (copy_from_user(buf, ubuf, cnt)) {
		pr_debug("ddr_write copy_from_user\n");
		return -EFAULT;
	}
	buf[cnt] = 0;
	ret = kstrtoint(buf, 10, &val);
	if (ret < 0) {
		pr_debug("ddr_write ret < 0\n");
		return ret;
	}
	if (val < -1 || val > emi_opp) {
		pr_debug("UNREQ\n");
		return -1;
	}

	mutex_lock(&dram_ctrl_lock);
	dram_prune_clients(fallback_ddr_clients);
	idx = dram_get_client_locked(fallback_ddr_clients);
	if (idx < 0) {
		mutex_unlock(&dram_ctrl_lock);
		return idx;
	}
	fallback_ddr_clients[idx].val = val;
	agg = dram_fallback_aggregate_locked();
	mtk_pm_qos_update_request(&emi_request, agg >= 0 ? agg : -1);
	ddr_now = agg >= 0 ? agg : val;
	mutex_unlock(&dram_ctrl_lock);

	return cnt;
}

static int perfmgr_ddr_proc_show(struct seq_file *m, void *v)
{
	int agg;

	mutex_lock(&dram_ctrl_lock);
	dram_prune_clients(fallback_ddr_clients);
	agg = dram_fallback_aggregate_locked();
	mtk_pm_qos_update_request(&emi_request, agg);
	ddr_now = agg;
	mutex_unlock(&dram_ctrl_lock);

	seq_printf(m, "%d\n", agg);
	return 0;
}
PROC_FOPS_RW(ddr);
#endif

#ifdef MTK_K14_DRM_BOOST
#ifdef VCORE_DVFS_OPP_SUPPORT
static ssize_t perfmgr_vcore_proc_write(struct file *filp, const char *ubuf,
		size_t cnt, loff_t *data)
{
	char buf[64];
	int val;
	int ret;

	if (cnt >= sizeof(buf)) {
		pr_debug("vcore_write cnt >= sizeof\n");
		return -EINVAL;
	}
	if (copy_from_user(buf, ubuf, cnt)) {
		pr_debug("vcore_write copy_from_user\n");
		return -EFAULT;
	}
	buf[cnt] = 0;
	ret = kstrtoint(buf, 10, &val);
	if (ret < 0) {
		pr_debug("vcore_write ret < 0\n");
		return ret;
	}
	if (val < -1 || val > 4) {
		pr_debug("UNREQ\n");
		return -1;
	}

	ret = vcorefs_request_dvfs_opp(KIR_PERF, val);

	if (ret == 0)
		vcore_now = val;

	return cnt;
}

static int perfmgr_vcore_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%d\n", vcore_now);
	return 0;
}
PROC_FOPS_RW(vcore);
#endif
#endif

static int perfmgr_dram_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "DDR_TYPE: %d\n", ddr_type);
	return 0;
}
PROC_FOPS_RO(dram);

static void dram_ctrl_exit_with_no_dts_support(void)
{
	/* The owner stays reserved until all proc callbacks have drained. */
	proc_remove(dram_fallback_dir);
	dram_fallback_dir = NULL;

	mutex_lock(&dram_ctrl_lock);
	if (dram_fallback_owned) {
#ifdef MTK_QOS_SUPPORT
		dram_clear_clients(fallback_ddr_clients);
		/* Serialize against the non-proc DFRC callback as well. */
		mtk_pm_qos_remove_request(&emi_request_lp5_hfr);
		mtk_pm_qos_remove_request(&emi_request_lp5);
		mtk_pm_qos_remove_request(&emi_request);
#endif
#ifdef VCORE_DVFS_OPP_SUPPORT
		if (vcore_now != -1)
			vcorefs_request_dvfs_opp(KIR_PERF, -1);
#endif
		dram_fallback_owned = false;
	}
	mutex_unlock(&dram_ctrl_lock);
}

static int dram_ctrl_init_with_no_dts_support(struct proc_dir_entry *parent)
{
	int ret = 0;
	size_t i;
#ifdef MTK_QOS_SUPPORT
	char owner[20] = "dram_ctrl_lp5";
	char owner_hfr[20] = "dram_ctrl_lp5_hfr";
#endif

	struct pentry {
		const char *name;
		const struct file_operations *fops;
	};

	const struct pentry entries[] = {
		PROC_ENTRY(dram),
#ifdef MTK_QOS_SUPPORT
		PROC_ENTRY(ddr),
		PROC_ENTRY(ddr_lp5),
		PROC_ENTRY(ddr_lp5_hfr),
#endif
#ifdef VCORE_DVFS_OPP_SUPPORT
		PROC_ENTRY(vcore),
#endif
	};

	pr_debug("init dram driver start\n");
	mutex_lock(&dram_ctrl_lock);
	if (!parent) {
		ret = -EINVAL;
		goto unlock;
	}
	/* A probe may have completed since platform_driver_register returned. */
	if (dram_owner)
		goto unlock;
	if (dram_fallback_owned) {
		ret = -EBUSY;
		goto unlock;
	}

#ifdef MTK_QOS_SUPPORT
	/* Own and initialize every request before publishing any proc file. */
	hfr_fps = 66;
	dfps = 0;
	ddr_now = -1;
	ddr_lp5_now = -1;
	ddr_lp5_hfr_now = -1;
	dram_clear_clients(fallback_ddr_clients);
	mtk_pm_qos_add_request(&emi_request, MTK_PM_QOS_DDR_OPP,
			MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE);
	mtk_pm_qos_add_request(&emi_request_lp5, MTK_PM_QOS_DDR_OPP,
			MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE);
	strncpy(emi_request_lp5.owner, owner,
		sizeof(emi_request_lp5.owner) - 1);
	mtk_pm_qos_add_request(&emi_request_lp5_hfr, MTK_PM_QOS_DDR_OPP,
			MTK_PM_QOS_DDR_OPP_DEFAULT_VALUE);
	strncpy(emi_request_lp5_hfr.owner, owner_hfr,
		sizeof(emi_request_lp5_hfr.owner) - 1);
	emi_opp = DDR_OPP_NUM - 1;
#endif

#ifdef VCORE_DVFS_OPP_SUPPORT
	vcore_now = -1;
#endif

#ifdef CONFIG_MEDIATEK_DRAMC
	ddr_type = mtk_dramc_get_ddr_type();
#else
	ddr_type = -1;
#endif
	dram_fallback_owned = true;
	dram_fallback_dir = proc_mkdir("dram_ctrl", parent);
	if (!dram_fallback_dir) {
		ret = -ENOMEM;
		goto remove_proc;
	}

	for (i = 0; i < ARRAY_SIZE(entries); i++) {
		if (!proc_create(entries[i].name, 0644,
				dram_fallback_dir, entries[i].fops)) {
			pr_debug("%s(), create /dram_ctrl/%s failed\n",
				__func__, entries[i].name);
			ret = -ENOMEM;
			goto remove_proc;
		}
	}
	pr_debug("init dram driver done\n");
unlock:
	mutex_unlock(&dram_ctrl_lock);
	return ret;

remove_proc:
	mutex_unlock(&dram_ctrl_lock);
	dram_ctrl_exit_with_no_dts_support();
	return ret;
}
#endif

int dram_ctrl_init(struct proc_dir_entry *parent)
{
	int ret = 0;

	if (!parent)
		return -EINVAL;

	mutex_lock(&dram_ctrl_lifecycle_lock);
	if (dram_driver_registered) {
		ret = -EBUSY;
		goto unlock;
	}
	mutex_lock(&dram_ctrl_lock);
	dram_proc_parent = parent;
	mutex_unlock(&dram_ctrl_lock);
	ret = platform_driver_register(&mtk_dram_ctrl_driver);
	if (ret)
		goto clear_parent;
	dram_driver_registered = true;

#ifdef MTK_K14_DRM_BOOST
	ret = dram_ctrl_init_with_no_dts_support(parent);
	if (ret) {
		platform_driver_unregister(&mtk_dram_ctrl_driver);
		dram_driver_registered = false;
		goto clear_parent;
	}
#endif

	goto unlock;

clear_parent:
	/* No registered callbacks can retain the caller's failed proc parent. */
	mutex_lock(&dram_ctrl_lock);
	dram_proc_parent = NULL;
	mutex_unlock(&dram_ctrl_lock);
unlock:
	mutex_unlock(&dram_ctrl_lifecycle_lock);
	return ret;
}

void dram_ctrl_exit(void)
{
	mutex_lock(&dram_ctrl_lifecycle_lock);
	if (dram_driver_registered) {
		platform_driver_unregister(&mtk_dram_ctrl_driver);
		dram_driver_registered = false;
	}
#ifdef MTK_K14_DRM_BOOST
	dram_ctrl_exit_with_no_dts_support();
#endif
	mutex_lock(&dram_ctrl_lock);
	dram_proc_parent = NULL;
	mutex_unlock(&dram_ctrl_lock);
	mutex_unlock(&dram_ctrl_lifecycle_lock);
}


