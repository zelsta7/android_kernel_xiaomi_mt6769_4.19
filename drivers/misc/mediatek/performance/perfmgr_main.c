// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/proc_fs.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/platform_device.h>

#include "boost_ctrl.h"
#include "mtk_perfmgr_internal.h"
#include "topo_ctrl.h"
#ifdef CONFIG_MTK_FPSGO_V3
#include "io_ctrl.h"
#endif

#define API_READY 0

struct proc_dir_entry *perfmgr_legacy_root;
struct proc_dir_entry *perfmgr_tchbst_user_root;

static int perfmgr_probe(struct platform_device *dev)
{
	return 0;
}

struct platform_device perfmgr_device = {
	.name   = "perfmgr",
	.id        = -1,
};

static int perfmgr_suspend(struct device *dev)
{
#ifdef CONFIG_MTK_PERFMGR_TOUCH_BOOST
	ktch_suspend();
#endif
	return 0;
}

static int perfmgr_resume(struct device *dev)
{
	return 0;
}
static int perfmgr_remove(struct platform_device *dev)
{
		/*TODO: workaround for k414
		 * topo_ctrl_exit();
		 */
#if API_READY
		cpu_ctrl_exit();
#endif
	return 0;
}
static struct platform_driver perfmgr_driver = {
	.probe      = perfmgr_probe,
	.remove     = perfmgr_remove,
	.driver     = {
		.name = "perfmgr",
		.pm = &(const struct dev_pm_ops){
			.suspend = perfmgr_suspend,
			.resume = perfmgr_resume,
		},
	},
};

/*--------------------INIT------------------------*/

static int __init init_perfmgr(void)
{
	struct proc_dir_entry *perfmgr_root = NULL;
	struct proc_dir_entry *tchbst_root;
	int ret = 0;

	ret = platform_device_register(&perfmgr_device);
	if (ret)
		return ret;
	ret = platform_driver_register(&perfmgr_driver);
	if (ret)
		return ret;

	perfmgr_root = proc_mkdir("perfmgr", NULL);
	if (!perfmgr_root)
		return -ENOMEM;
	perfmgr_legacy_root = proc_mkdir("legacy", perfmgr_root);
	tchbst_root = proc_mkdir("tchbst", perfmgr_root);
	if (tchbst_root)
		perfmgr_tchbst_user_root = proc_mkdir("user", tchbst_root);
	pr_debug("MTK_TOUCH_BOOST function init_perfmgr_touch\n");

	init_boostctrl(perfmgr_root);

#ifdef CONFIG_MTK_FPSGO_V3
	ret = init_perfctl(perfmgr_root);
	if (ret)
		return ret;
#endif

	return 0;
}
device_initcall(init_perfmgr);
