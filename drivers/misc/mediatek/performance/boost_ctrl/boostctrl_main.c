// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/proc_fs.h>

#include "boost_ctrl.h"

struct proc_dir_entry *perfmgr_cpu_ctrl_root;

int init_boostctrl(struct proc_dir_entry *parent)
{
	struct proc_dir_entry *bstctrl_root = NULL;
	int ret;

	pr_debug("__init %s\n", __func__);

	/* A NULL parent would silently publish a different userspace ABI. */
	if (!parent)
		return -EINVAL;
	bstctrl_root = proc_mkdir("boost_ctrl", parent);
	if (!bstctrl_root)
		return -ENOMEM;

	perfmgr_cpu_ctrl_root = proc_mkdir("cpu_ctrl", bstctrl_root);
	if (!perfmgr_cpu_ctrl_root) {
		ret = -ENOMEM;
		goto err_proc;
	}

	/* Initialize topology before registering a DDR consumer. */
	ret = topo_ctrl_init(bstctrl_root);
	if (ret)
		goto err_proc;

	ret = dram_ctrl_init(bstctrl_root);
	if (ret)
		goto err_topo;

	return 0;

err_topo:
	topo_ctrl_exit();
err_proc:
	proc_remove(bstctrl_root);
	perfmgr_cpu_ctrl_root = NULL;
	return ret;
}
