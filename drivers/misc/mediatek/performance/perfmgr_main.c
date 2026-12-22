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

static void perfmgr_device_release(struct device *dev)
{
	/* perfmgr_device has static storage; only device-core state is released. */
}

struct platform_device perfmgr_device = {
	.name   = "perfmgr",
	.id        = -1,
	.dev = {
		.release = perfmgr_device_release,
	},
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
	if (ret) {
		/* register initializes the reference even when device_add fails. */
		platform_device_put(&perfmgr_device);
		return ret;
	}
	ret = platform_driver_register(&perfmgr_driver);
	if (ret)
		goto err_device;

	perfmgr_root = proc_mkdir("perfmgr", NULL);
	if (!perfmgr_root) {
		ret = -ENOMEM;
		goto err_driver;
	}
	perfmgr_legacy_root = proc_mkdir("legacy", perfmgr_root);
	if (!perfmgr_legacy_root)
		goto err_proc;
	tchbst_root = proc_mkdir("tchbst", perfmgr_root);
	if (!tchbst_root)
		goto err_proc;
	perfmgr_tchbst_user_root = proc_mkdir("user", tchbst_root);
	if (!perfmgr_tchbst_user_root)
		goto err_proc;
	pr_debug("MTK_TOUCH_BOOST function init_perfmgr_touch\n");

#ifdef CONFIG_MTK_FPSGO_V3
	/* Proc-only transport has no async state; root rollback owns its lifetime. */
	/* Publish before boostctrl so its failure cannot leak topology/DDR state. */
	ret = init_perfctl(perfmgr_root);
	if (ret)
		goto err_proc;
#endif
	ret = init_boostctrl(perfmgr_root);
	if (ret)
		goto err_proc;

	return 0;

err_proc:
	/* No late-init client has published children under these roots yet. */
	proc_remove(perfmgr_root);
	perfmgr_legacy_root = NULL;
	perfmgr_tchbst_user_root = NULL;
	if (!ret)
		ret = -ENOMEM;
err_driver:
	platform_driver_unregister(&perfmgr_driver);
err_device:
	platform_device_unregister(&perfmgr_device);
	return ret;
}
device_initcall(init_perfmgr);
