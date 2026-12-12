// SPDX-License-Identifier: GPL-2.0
/* Glue for the separately supplied, pinned MediaTek Rock estimator bitcode. */
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include "xgf.h"

extern int xgf_ko_init(void);

/* Compile allocation flags and cache selection against this kernel's headers. */
void *fpsgo_estimator_zalloc(unsigned long size)
{
	return kzalloc(size, GFP_KERNEL);
}

int __init fpsgo_estimator_init(void)
{
	int ret;

	/* These are the private layouts used by the pinned estimator input. */
	BUILD_BUG_ON(sizeof(struct xgf_render) != 1840);
	BUILD_BUG_ON(offsetof(struct xgf_render, bufID) != 24);
	BUILD_BUG_ON(offsetof(struct xgf_render, deps_list) != 104);
	BUILD_BUG_ON(offsetof(struct xgf_render, deque) != 128);
	BUILD_BUG_ON(offsetof(struct xgf_render, queue) != 160);
	BUILD_BUG_ON(offsetof(struct xgf_render, u_runtime) != 208);
	BUILD_BUG_ON(offsetof(struct xgf_render, hwui_flag) != 1836);
	BUILD_BUG_ON(sizeof(struct xgf_dep) != 40);
	BUILD_BUG_ON(sizeof(struct xgf_render_sector) != 80);
	BUILD_BUG_ON(sizeof(struct xgf_sub_sect) != 32);
	BUILD_BUG_ON(sizeof(struct xgf_trace_event) != 24);
	BUILD_BUG_ON(sizeof(struct fstb_trace_event) != 32);
	BUILD_BUG_ON(sizeof(struct xgf_ema2_predictor) != 680);
	ret = xgf_ko_init();
	if (ret)
		return ret;
	WRITE_ONCE(xgf_est_runtime_fp, xgf_est_runtime);
	WRITE_ONCE(fpsgo_xgf2ko_calculate_target_fps_fp,
		   fpsgo_xgf2ko_calculate_target_fps);
	WRITE_ONCE(fpsgo_xgf2ko_do_recycle_fp, fpsgo_xgf2ko_do_recycle);
	WRITE_ONCE(xgff_est_runtime_fp, xgff_est_runtime);
	WRITE_ONCE(xgff_update_start_prev_index_fp, xgff_update_start_prev_index);
	WRITE_ONCE(xgf_ema2_predict_fp, xgf_ema2_predict);
	WRITE_ONCE(xgf_ema2_init_fp, xgf_ema2_init);
	notify_xgf_ko_ready();
	return 0;
}
