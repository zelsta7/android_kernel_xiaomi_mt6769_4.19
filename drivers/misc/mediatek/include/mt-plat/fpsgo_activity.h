/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _FPSGO_ACTIVITY_H
#define _FPSGO_ACTIVITY_H

#include <linux/types.h>

#ifdef CONFIG_MTK_FPSGO_V3
/* Atomic-context-safe snapshot; both callers and provider are built in. */
int fpsgo_fstb_is_active_at(s64 now_us, s64 lookback_us);
/* Sleep until the next enabled FSTB render update; may return an errno. */
int fpsgo_fstb_wait_active(void);
#endif

#endif
