// SPDX-License-Identifier: GPL-2.0
/* Bounded userspace boot-event recorder for the legacy MediaTek ABI. */
#include <linux/init.h>
#include <linux/ktime.h>
#include <linux/math64.h>
#include <linux/mutex.h>
#include <linux/proc_fs.h>
#include <linux/sched.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/uidgid.h>

#define BOOTPROF_EVENTS 128
#define BOOTPROF_TEXT 256

struct bootprof_event {
	u64 timestamp;
	pid_t pid;
	char comm[TASK_COMM_LEN];
	char text[BOOTPROF_TEXT];
};

static DEFINE_MUTEX(bootprof_lock);
static struct bootprof_event bootprof_events[BOOTPROF_EVENTS];
static unsigned int bootprof_next;
static unsigned int bootprof_count;
static bool bootprof_enabled = true;

static ssize_t bootprof_write(struct file *file, const char __user *buffer,
			     size_t count, loff_t *offset)
{
	struct bootprof_event *event;
	char text[BOOTPROF_TEXT];
	size_t length = min_t(size_t, count, sizeof(text) - 1);

	if (!count)
		return 0;
	if (copy_from_user(text, buffer, length))
		return -EFAULT;
	text[length] = '\0';

	mutex_lock(&bootprof_lock);
	if (count == 1 && (text[0] == '0' || text[0] == '1')) {
		bootprof_enabled = text[0] == '1';
	} else if (bootprof_enabled) {
		event = &bootprof_events[bootprof_next];
		event->timestamp = ktime_get_boottime_ns();
		event->pid = task_pid_nr(current);
		get_task_comm(event->comm, current);
		strlcpy(event->text, text, sizeof(event->text));
		bootprof_next = (bootprof_next + 1) % BOOTPROF_EVENTS;
		if (bootprof_count < BOOTPROF_EVENTS)
			bootprof_count++;
	}
	mutex_unlock(&bootprof_lock);
	return count;
}

static int bootprof_show(struct seq_file *seq, void *unused)
{
	unsigned int first, i;

	mutex_lock(&bootprof_lock);
	seq_printf(seq, "%u BOOT PROF (unit:msec, most recent %u events)\n",
		   bootprof_enabled, BOOTPROF_EVENTS);
	first = (bootprof_next + BOOTPROF_EVENTS - bootprof_count) %
		BOOTPROF_EVENTS;
	for (i = 0; i < bootprof_count; i++) {
		const struct bootprof_event *event =
			&bootprof_events[(first + i) % BOOTPROF_EVENTS];
		u32 remainder;
		u64 milliseconds = div_u64_rem(event->timestamp, NSEC_PER_MSEC,
					      &remainder);

		seq_printf(seq, "%10llu.%06u :%5d-%-16s: %s\n", milliseconds,
			   remainder, event->pid, event->comm, event->text);
	}
	mutex_unlock(&bootprof_lock);
	return 0;
}

static int bootprof_open(struct inode *inode, struct file *file)
{
	return single_open(file, bootprof_show, NULL);
}

static const struct file_operations bootprof_fops = {
	.open = bootprof_open,
	.read = seq_read,
	.write = bootprof_write,
	.llseek = seq_lseek,
	.release = single_release,
};

static int __init bootprof_init(void)
{
	struct proc_dir_entry *entry;

	entry = proc_create("bootprof", 0664, NULL, &bootprof_fops);
	if (!entry)
		return -ENOMEM;
	proc_set_user(entry, GLOBAL_ROOT_UID, KGIDT_INIT(1000));
	return 0;
}
device_initcall(bootprof_init);
