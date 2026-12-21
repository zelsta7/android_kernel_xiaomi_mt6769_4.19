// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2022 MediaTek Inc.
 *
 * 4.19 MT6768 adaptation: power on/off flow mirrors the in-tree r56p0
 * MT6768 platform driver (gpufreq v1: mt_gpufreq_* low-level calls), while
 * keeping the r49 runtime PM (sleep-mode) callbacks.
 */

#include <linux/ioport.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/device.h>
#include <linux/delay.h>
#include <linux/spinlock.h>
#include <linux/pm_runtime.h>
#include <linux/io.h>
#include <device/mali_kbase_device.h>
#include <mali_kbase.h>
#include <mali_kbase_defs.h>
#include <mali_kbase_config.h>
#include "mali_kbase_config_platform.h"
#include <platform/mtk_platform_utils.h>
#include <platform/mtk_platform_common.h>
#include <ged_dvfs.h>
#include <mtk_gpufreq.h>
#include <mtk_gpu_utility.h>
#if IS_ENABLED(CONFIG_MTK_AEE_IPANIC)
#include <mboot_params.h>
#endif /* CONFIG_MTK_AEE_IPANIC */

/* KBASE_PLATFORM_DEBUG_ENABLE, 1 for debug log enable, 0 for disable */
#define KBASE_PLATFORM_DEBUG_ENABLE  (0)

#include <platform/mtk_platform_common/mtk_platform_debug.h>

/* KBASE_PLATFORM_SUSPEND_DELAY, the ms for autosuspend timeout */
#define KBASE_PLATFORM_SUSPEND_DELAY (100) /* ms */

#define MALI_TAG						"[GPU/MALI]"
#define mali_pr_info(fmt, args...)		pr_info(MALI_TAG"[INFO]"fmt, ##args)
#define mali_pr_debug(fmt, args...)		pr_debug(MALI_TAG"[DEBUG]"fmt, ##args)

DEFINE_MUTEX(g_mfg_lock);

static void *g_MFG_base;
static int g_curFreqID;

enum gpu_dvfs_status_step {
	GPU_DVFS_STATUS_STEP_1 = 0x1,
	GPU_DVFS_STATUS_STEP_2 = 0x2,
	GPU_DVFS_STATUS_STEP_3 = 0x3,
	GPU_DVFS_STATUS_STEP_4 = 0x4,
	GPU_DVFS_STATUS_STEP_5 = 0x5,
	GPU_DVFS_STATUS_STEP_6 = 0x6,
	GPU_DVFS_STATUS_STEP_7 = 0x7,
	GPU_DVFS_STATUS_STEP_8 = 0x8,
	GPU_DVFS_STATUS_STEP_9 = 0x9,
	GPU_DVFS_STATUS_STEP_A = 0xA,
	GPU_DVFS_STATUS_STEP_B = 0xB,
	GPU_DVFS_STATUS_STEP_C = 0xC,
	GPU_DVFS_STATUS_STEP_D = 0xD,
	GPU_DVFS_STATUS_STEP_E = 0xE,
	GPU_DVFS_STATUS_STEP_F = 0xF,
};

static inline void gpu_dvfs_status_footprint(enum gpu_dvfs_status_step step)
{
#if IS_ENABLED(CONFIG_MTK_AEE_IPANIC)
	aee_rr_rec_gpu_dvfs_status(step |
				(aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif
}

static inline void gpu_dvfs_status_reset_footprint(void)
{
#if IS_ENABLED(CONFIG_MTK_AEE_IPANIC)
	aee_rr_rec_gpu_dvfs_status(0);
#endif
}

/**
 * For GPU idle check
 */
static void __mtk_check_MFG_idle(void)
{
	u32 val;
	int i = 0;
	int timeout = 1000;

	if (!g_MFG_base)
		return;

	/* MFG_QCHANNEL_CON (0x130000b4) bit [1:0] = 0x1 */
	writel(0x00000001, g_MFG_base + 0xb4);
	mali_pr_debug("@%s: 0x130000b4 val = 0x%x\n", __func__, readl(g_MFG_base + 0xb4));

	/* set register MFG_DEBUG_SEL (0x13000170) bit [7:0] = 0x03 */
	writel(0x00000003, g_MFG_base + 0x170);
	mali_pr_debug("@%s: 0x13000170 val = 0x%x\n", __func__, readl(g_MFG_base + 0x170));

	/* polling register MFG_DEBUG_TOP (0x13000178) bit 2 = 0x1 */
	/* => 1 for GPU (BUS) idle, 0 for GPU (BUS) non-idle */
	do {
		val = readl(g_MFG_base + 0x178);
		mali_pr_debug("@%s: 0x13000178 val = 0x%x\n", __func__, val);
		/* wait for about 1s then timeout, GPU can power off directly */
		if (i > 100)
			udelay(1000); /* 1ms */
		if (i == timeout)
			mali_pr_info("@%s: timeout waiting for 0x13000178 val = 0x%x\n",
				     __func__, val);
		i++;
	} while ((val & 0x4) != 0x4 && (i <= timeout));
}

static void __mtk_enable_MFG_internal_CG(void)
{
	u32 val;

	if (!g_MFG_base)
		return;

	/* MFG_GLOBAL_CON: 0x1300_00b0 bit [8] = 0x0, bit [10] = 0x0 */
	mali_pr_debug("@%s: 0x1300_00b0 = 0x%x\n", __func__, readl(g_MFG_base + 0xb0));
	val = readl(g_MFG_base + 0xb0);
	val &= ~(1UL << 8);
	val &= ~(1UL << 10);
	writel(val, g_MFG_base + 0xb0);
	mali_pr_debug("@%s: 0x1300_00b0 = 0x%x\n", __func__, readl(g_MFG_base + 0xb0));

	/* MFG_ASYNC_CON: 0x1300_0020 bit [25:22] = 0xF */
	mali_pr_debug("@%s: 0x1300_0020 = 0x%x\n", __func__, readl(g_MFG_base + 0x20));
	writel(readl(g_MFG_base + 0x20) | (0xF << 22), g_MFG_base + 0x20);
	mali_pr_debug("@%s: 0x1300_0020 = 0x%x\n", __func__, readl(g_MFG_base + 0x20));

	/* MFG_ASYNC_CON_1: 0x1300_0024 bit [0] = 0x1 */
	mali_pr_debug("@%s: 0x1300_0024 = 0x%x\n", __func__, readl(g_MFG_base + 0x24));
	writel(readl(g_MFG_base + 0x24) | (1UL), g_MFG_base + 0x24);
	mali_pr_debug("@%s: 0x1300_0024 = 0x%x\n", __func__, readl(g_MFG_base + 0x24));
}

static int pm_callback_power_on_nolock(struct kbase_device *kbdev)
{
	if (mtk_common_pm_is_mfg_active())
		return 0;

	mali_pr_debug("@%s: power on ...\n", __func__);

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_1);

	/* Turn on VGPU / VSRAM_GPU Buck */
	mt_gpufreq_voltage_enable_set(1);

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_2);

	/* Turn on GPU MTCMOS */
	mt_gpufreq_enable_MTCMOS();

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_3);

	/* enable Clock Gating */
	mt_gpufreq_enable_CG();

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_4);

	__mtk_enable_MFG_internal_CG();

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_5);

	/* Write 1 into 0x13000130 bit 0 to enable timestamp register (TIMESTAMP). */
	/* TIMESTAMP will be used by clGetEventProfilingInfo. */
	if (g_MFG_base)
		writel(0x00000003, g_MFG_base + 0x130);

	/* Resume frequency before power off */
	mtk_common_pm_mfg_active();
	mtk_common_gpufreq_commit(g_curFreqID);

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_6);

#if IS_ENABLED(CONFIG_MALI_MIDGARD_DVFS) && IS_ENABLED(CONFIG_MALI_MTK_DVFS_POLICY)
	ged_dvfs_gpu_clock_switch_notify(true);
#endif /* CONFIG_MALI_MIDGARD_DVFS && CONFIG_MALI_MTK_DVFS_POLICY */

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_7);

	return 1;
}

static void pm_callback_power_off_nolock(struct kbase_device *kbdev)
{
	if (!mtk_common_pm_is_mfg_active())
		return;

	mali_pr_debug("@%s: power off ...\n", __func__);

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_8);

#if IS_ENABLED(CONFIG_MALI_MIDGARD_DVFS) && IS_ENABLED(CONFIG_MALI_MTK_DVFS_POLICY)
	ged_dvfs_gpu_clock_switch_notify(false);
#endif /* CONFIG_MALI_MIDGARD_DVFS && CONFIG_MALI_MTK_DVFS_POLICY */

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_9);

	/* set a flag to disable GPU DVFS */
	mtk_common_pm_mfg_idle();

	/* suspend frequency */
	g_curFreqID = mtk_common_ged_dvfs_get_last_commit_idx();

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_A);

	__mtk_check_MFG_idle();

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_B);

	/* disable Clock Gating */
	mt_gpufreq_disable_CG();

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_C);

	/* Turn off GPU MTCMOS */
	mt_gpufreq_disable_MTCMOS();

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_D);

	/* Turn off VGPU / VSRAM_GPU Buck */
	mt_gpufreq_voltage_enable_set(0);

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_E);
}

static int pm_callback_power_on(struct kbase_device *kbdev)
{
	int ret = 0;

	mutex_lock(&g_mfg_lock);
	ret = pm_callback_power_on_nolock(kbdev);
	mutex_unlock(&g_mfg_lock);

	return ret;
}

static void pm_callback_power_off(struct kbase_device *kbdev)
{
	mutex_lock(&g_mfg_lock);
	pm_callback_power_off_nolock(kbdev);
	mutex_unlock(&g_mfg_lock);
}

static void pm_callback_power_suspend(struct kbase_device *kbdev)
{
	/* do-nothing */
}

static void pm_callback_power_resume(struct kbase_device *kbdev)
{
	/* do-nothing */
}

static void pm_callback_runtime_gpu_active(struct kbase_device *kbdev)
{
	unsigned long flags;
	int error;

	dev_dbg(kbdev->dev, "%s\n", __func__);

	lockdep_assert_held(&kbdev->pm.lock);

	spin_lock_irqsave(&kbdev->hwaccess_lock, flags);
	WARN_ON(!kbdev->pm.backend.gpu_powered);
	WARN_ON(!kbdev->pm.active_count);
#if MALI_USE_CSF
	WARN_ON(kbdev->pm.runtime_active);
#endif
	spin_unlock_irqrestore(&kbdev->hwaccess_lock, flags);

	if (pm_runtime_status_suspended(kbdev->dev)) {
		error = pm_runtime_get_sync(kbdev->dev);
		KBASE_PLATFORM_LOGD("pm_runtime_get_sync returned %d", error);
	} else {
		/* Call the async version here, otherwise there could be
		 * a deadlock if the runtime suspend operation is ongoing.
		 */
		error = pm_runtime_get(kbdev->dev);
		KBASE_PLATFORM_LOGD("pm_runtime_get returned %d", error);
	}
#if MALI_USE_CSF
	kbdev->pm.runtime_active = true;
#endif
#if IS_ENABLED(CONFIG_MALI_MIDGARD_DVFS) && IS_ENABLED(CONFIG_MALI_MTK_DVFS_POLICY)
	ged_dvfs_gpu_clock_switch_notify(true);
#endif
}

static void pm_callback_runtime_gpu_idle(struct kbase_device *kbdev)
{
	unsigned long flags;

	dev_dbg(kbdev->dev, "%s", __func__);

	lockdep_assert_held(&kbdev->pm.lock);

#if IS_ENABLED(CONFIG_MALI_MIDGARD_DVFS) && IS_ENABLED(CONFIG_MALI_MTK_DVFS_POLICY)
	ged_dvfs_gpu_clock_switch_notify(false);
#endif

	spin_lock_irqsave(&kbdev->hwaccess_lock, flags);
	WARN_ON(!kbdev->pm.backend.gpu_powered);
	WARN_ON(kbdev->pm.backend.l2_state != KBASE_L2_OFF);
	WARN_ON(kbdev->pm.active_count);
#if MALI_USE_CSF
	WARN_ON(!kbdev->pm.runtime_active);
#endif
	spin_unlock_irqrestore(&kbdev->hwaccess_lock, flags);

	pm_runtime_mark_last_busy(kbdev->dev);
	pm_runtime_put_autosuspend(kbdev->dev);
#if MALI_USE_CSF
	kbdev->pm.runtime_active = false;
#endif
}

#ifndef CONFIG_OF
static struct kbase_io_resources io_resources = {
	.job_irq_number = 68,
	.mmu_irq_number = 69,
	.gpu_irq_number = 70,
	.io_memory_region = {
	.start = 0xFC010000,
	.end = 0xFC010000 + (4096 * 4) - 1
	}
};
#endif /* CONFIG_OF */

static struct kbase_platform_config versatile_platform_config = {
#ifndef CONFIG_OF
	.io_resources = &io_resources
#endif
};

struct kbase_platform_config *kbase_get_platform_config(void)
{
	return &versatile_platform_config;
}

/**
 * MTK internal io map function
 */
static void *_mtk_of_ioremap(const char *node_name, int idx)
{
	struct device_node *node;

	node = of_find_compatible_node(NULL, NULL, node_name);

	if (node)
		return of_iomap(node, idx);

	mali_pr_info("@%s: cannot find [%s] of_node\n", __func__, node_name);

	return NULL;
}

int kbase_platform_early_init(void)
{
	/* Nothing needed at this stage */
	return 0;
}

static int kbase_device_runtime_init(struct kbase_device *kbdev)
{
	int ret = 0;

	dev_dbg(kbdev->dev, "%s\n", __func__);

	pm_runtime_set_autosuspend_delay(kbdev->dev, KBASE_PLATFORM_SUSPEND_DELAY);
	pm_runtime_use_autosuspend(kbdev->dev);

	pm_runtime_set_active(kbdev->dev);
	pm_runtime_enable(kbdev->dev);

	if (!pm_runtime_enabled(kbdev->dev)) {
		KBASE_PLATFORM_LOGE("pm_runtime not enabled");
		ret = -EINVAL;
	} else if (atomic_read(&kbdev->dev->power.usage_count)) {
		KBASE_PLATFORM_LOGE("%s: Device runtime usage count unexpectedly non zero %d",
			__func__, atomic_read(&kbdev->dev->power.usage_count));
		ret = -EINVAL;
	}

	return ret;
}

static void kbase_device_runtime_disable(struct kbase_device *kbdev)
{
	dev_dbg(kbdev->dev, "%s\n", __func__);

	if (atomic_read(&kbdev->dev->power.usage_count))
		KBASE_PLATFORM_LOGE("%s: Device runtime usage count unexpectedly non zero %d",
			__func__, atomic_read(&kbdev->dev->power.usage_count));

	pm_runtime_disable(kbdev->dev);
}

static int pm_callback_runtime_on(struct kbase_device *kbdev)
{
	dev_dbg(kbdev->dev, "%s\n", __func__);
	return 0;
}

static void pm_callback_runtime_off(struct kbase_device *kbdev)
{
	dev_dbg(kbdev->dev, "%s\n", __func__);
}

static void pm_callback_resume(struct kbase_device *kbdev)
{
	KBASE_PLATFORM_LOGI("%s", __func__);
	mutex_lock(&g_mfg_lock);
	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_F);
	mutex_unlock(&g_mfg_lock);
}

static void pm_callback_suspend(struct kbase_device *kbdev)
{
	KBASE_PLATFORM_LOGI("%s", __func__);
	mutex_lock(&g_mfg_lock);
	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_E);
	mutex_unlock(&g_mfg_lock);
}

struct kbase_pm_callback_conf pm_callbacks = {
	.power_on_callback = pm_callback_power_on,
	.power_off_callback = pm_callback_power_off,
	.power_suspend_callback = pm_callback_power_suspend,
	.power_resume_callback = pm_callback_power_resume,
	.power_runtime_init_callback = NULL,
	.power_runtime_term_callback = NULL,
	.power_runtime_on_callback = NULL,
	.power_runtime_off_callback = NULL,
	.power_runtime_idle_callback = NULL,
	.power_runtime_gpu_idle_callback = NULL,
	.power_runtime_gpu_active_callback = NULL,
};

int mtk_platform_pm_init(struct kbase_device *kbdev)
{
	struct device_node *np;
	u32 sleep_mode_enable = 0;

	if (IS_ERR_OR_NULL(kbdev))
		return -1;

	np = kbdev->dev->of_node;

	/* Map MFG config registers before any power on/off callback runs. */
	if (!g_MFG_base) {
		g_MFG_base = _mtk_of_ioremap("mediatek,mfgcfg", 0);
		if (g_MFG_base == NULL) {
			dev_info(kbdev->dev, "@%s: fail to remap MFGCFG register\n",
				 __func__);
			return -1;
		}
	}

	if (!of_property_read_u32(np, "sleep-mode-enable", &sleep_mode_enable)) {
		dev_info(kbdev->dev, "Sleep mode %s",
			 (sleep_mode_enable) ? "enabled" : "disabled");

		if (sleep_mode_enable == 1) {
			pm_callbacks.power_runtime_init_callback = kbase_device_runtime_init;
			pm_callbacks.power_runtime_term_callback = kbase_device_runtime_disable;
			pm_callbacks.power_runtime_on_callback = pm_callback_runtime_on;
			pm_callbacks.power_runtime_off_callback = pm_callback_runtime_off;
			pm_callbacks.power_runtime_gpu_idle_callback = pm_callback_runtime_gpu_idle;
			pm_callbacks.power_runtime_gpu_active_callback = pm_callback_runtime_gpu_active;
		}
	} else {
		dev_info(kbdev->dev, "Sleep mode: No dts property setting, default disabled");
	}

	gpu_dvfs_status_reset_footprint();

	dev_info(kbdev->dev, "GPU PM Callback - Initialize Done");

	return 0;
}

void mtk_platform_pm_term(struct kbase_device *kbdev)
{
	if (IS_ERR_OR_NULL(kbdev))
		return;
}
