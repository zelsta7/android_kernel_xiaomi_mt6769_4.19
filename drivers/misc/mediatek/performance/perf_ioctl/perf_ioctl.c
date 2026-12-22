// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Frame transport adapted for the Selene FPSGO development port.
 */
#include <linux/compat.h>
#include <linux/ktime.h>
#include <mt-plat/fpsgo_activity.h>
#include "perf_ioctl.h"

void (*fpsgo_notify_qudeq_fp)(int qudeq, unsigned int startend,
		int pid, unsigned long long identifier);
void (*fpsgo_notify_connect_fp)(int pid, int connectedAPI,
		unsigned long long identifier);
void (*fpsgo_notify_bqid_fp)(int pid, unsigned long long bufID,
		int queue_SF, unsigned long long identifier, int create);
void (*fpsgo_notify_vsync_fp)(void);
void (*fpsgo_notify_swap_buffer_fp)(int pid);
void (*fpsgo_get_fps_fp)(int *pid, int *fps);

/* Optional AI callbacks remain private; no unported AI ioctl is exposed. */
void (*fpsgo_notify_nn_job_begin_fp)(unsigned int tid, unsigned long long mid);
void (*fpsgo_notify_nn_job_end_fp)(int pid, int tid, unsigned long long mid,
		int num_step, __s32 *boost, __s32 *device, __u64 *exec_time);
int (*fpsgo_get_nn_priority_fp)(unsigned int pid, unsigned long long mid);
void (*fpsgo_get_nn_ttime_fp)(unsigned int pid, unsigned long long mid,
		int num_step, __u64 *ttime);

static long device_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct _FPSGO_PACKAGE msg;
	void __user *user = (void __user *)arg;
	int pid = -1, fps = -1;

	BUILD_BUG_ON(sizeof(msg) != 40);
	BUILD_BUG_ON(offsetof(struct _FPSGO_PACKAGE, identifier) != 32);
	if (copy_from_user(&msg, user, sizeof(msg)))
		return -EFAULT;

	switch (cmd) {
	case FPSGO_QUEUE:
	case FPSGO_DEQUEUE:
		if (msg.start > 1 || !msg.tid || msg.tid > PID_MAX_LIMIT)
			return -EINVAL;
		if (!fpsgo_notify_qudeq_fp)
			return -EAGAIN;
		fpsgo_notify_qudeq_fp(cmd == FPSGO_QUEUE, msg.start,
				     msg.tid, msg.identifier);
		return 0;
	case FPSGO_QUEUE_CONNECT:
		if (!fpsgo_notify_connect_fp)
			return -EAGAIN;
		fpsgo_notify_connect_fp(msg.tid, msg.connectedAPI, msg.identifier);
		return 0;
	case FPSGO_BQID:
		if (msg.start > 1 || msg.queue_SF < 0 || msg.queue_SF > 1)
			return -EINVAL;
		if (!fpsgo_notify_bqid_fp)
			return -EAGAIN;
		fpsgo_notify_bqid_fp(msg.tid, msg.bufID, msg.queue_SF,
				     msg.identifier, msg.start);
		return 0;
	case FPSGO_VSYNC:
		if (!fpsgo_notify_vsync_fp)
			return -EAGAIN;
		fpsgo_notify_vsync_fp();
		return 0;
	case FPSGO_SWAP_BUFFER:
		if (!fpsgo_notify_swap_buffer_fp)
			return -EAGAIN;
		fpsgo_notify_swap_buffer_fp(msg.tid);
		return 0;
	case FPSGO_GET_FPS:
		if (!fpsgo_get_fps_fp)
			return -EAGAIN;
		fpsgo_get_fps_fp(&pid, &fps);
		msg.tid = pid;
		msg.value1 = fps;
		return copy_to_user(user, &msg, sizeof(msg)) ? -EFAULT : 0;
	case FPSGO_GET_FSTB_ACTIVE:
		/* Native libperfctl: lookback in us at +8, activity result at +0. */
		if (msg.frame_time > S64_MAX)
			return -EINVAL;
		msg.tid = fpsgo_fstb_is_active_at(ktime_to_us(ktime_get()),
						msg.frame_time);
		return copy_to_user(user, &msg, sizeof(msg)) ? -EFAULT : 0;
	case FPSGO_WAIT_FSTB_ACTIVE:
		/* Native producer ignores payload output and waits for a render edge. */
		return fpsgo_fstb_wait_active();
	case FPSGO_TOUCH:
	case FPSGO_GET_CMD:
	case FPSGO_GBE_GET_CMD:
		return -EOPNOTSUPP;
	default:
		return -ENOTTY;
	}
}

#ifdef CONFIG_COMPAT
static long device_compat_ioctl(struct file *file, unsigned int cmd,
				unsigned long arg)
{
	return device_ioctl(file, cmd, (unsigned long)compat_ptr(arg));
}
#endif

static const struct file_operations fpsgo_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = device_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = device_compat_ioctl,
#endif
};

int init_perfctl(struct proc_dir_entry *parent)
{
	if (!parent)
		return -EINVAL;
	return proc_create("perf_ioctl", 0664, parent, &fpsgo_fops) ? 0 : -ENOMEM;
}
