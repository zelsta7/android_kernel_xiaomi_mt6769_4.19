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

	pr_debug("__init %s\n", __func__);


	bstctrl_root = proc_mkdir("boost_ctrl", parent);
	if (!bstctrl_root)
		return -ENOMEM;

	perfmgr_cpu_ctrl_root = proc_mkdir("cpu_ctrl", bstctrl_root);

    /* init topology info first */
	topo_ctrl_init(bstctrl_root);

	dram_ctrl_init(bstctrl_root);

	return 0;
}
