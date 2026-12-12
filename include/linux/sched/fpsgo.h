/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_SCHED_FPSGO_H
#define _LINUX_SCHED_FPSGO_H

#include <linux/types.h>

struct task_struct;

int sched_fpsgo_set_task_min(struct task_struct *task, unsigned int value);
int sched_fpsgo_set_group_min(const char *name, unsigned int value);
int sched_fpsgo_set_group_idle(const char *name, bool enable);
int sched_fpsgo_set_rate_limit(bool up, int nsec);
int sched_fpsgo_set_sync_hint(int enable);

#endif
