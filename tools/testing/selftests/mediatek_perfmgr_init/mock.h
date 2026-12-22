/* SPDX-License-Identifier: GPL-2.0 */
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define __init
#define GFP_KERNEL 0
#define EXPORT_SYMBOL(name)
#define device_initcall(name)
#define pr_debug(...) do { } while (0)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define PROC_FOPS_RO(name) static const struct file_operations name##_fops = { 0 }
#define PROC_ENTRY(name) { #name, &name##_fops }
#define for_each_possible_cpu(cpu) for ((cpu) = 0; (cpu) < 8; (cpu)++)

struct cpumask { unsigned long bits; };
static int clusters = 2;
static int cluster_ids[8] = { 0, 0, 0, 0, 0, 0, 1, 1 };
static int arch_nr_clusters(void) { return clusters; }
static int arch_cpu_cluster_id(int cpu) { return cluster_ids[cpu]; }
static void cpumask_set_cpu(int cpu, struct cpumask *mask)
{
	mask->bits |= 1UL << cpu;
}
static int cpumask_first(const struct cpumask *mask)
{
	assert(mask->bits);
	return __builtin_ctzl(mask->bits);
}
static unsigned long *cpumask_bits(struct cpumask *mask) { return &mask->bits; }
static unsigned long capacity_orig_of(int cpu)
{
	return cluster_ids[cpu] ? 1024 : 512;
}

struct seq_file { int unused; };
static int seq_printf(struct seq_file *m, const char *fmt, ...)
{
	char buf[1024];
	va_list args;
	int result;

	va_start(args, fmt);
	result = vsnprintf(buf, sizeof(buf), fmt, args);
	va_end(args);
	assert(result >= 0 && (size_t)result < sizeof(buf));
	return result;
}
struct file_operations { int unused; };
struct proc_dir_entry {
	bool active;
	struct proc_dir_entry *parent;
	const char *name;
};
static struct proc_dir_entry nodes[64];
static int proc_calls, proc_fail, live_nodes;
static int alloc_calls, alloc_fail, live_allocations;
static void publication_check(const char *name);
static void removal_check(struct proc_dir_entry *entry);

static void *kcalloc(size_t count, size_t size, int flags)
{
	void *ptr;

	if (++alloc_calls == alloc_fail)
		return NULL;
	ptr = calloc(count, size);
	assert(ptr);
	live_allocations++;
	return ptr;
}
static void kfree(void *ptr)
{
	if (ptr) {
		assert(live_allocations > 0);
		live_allocations--;
		free(ptr);
	}
}
static struct proc_dir_entry *proc_mkdir(const char *name,
		struct proc_dir_entry *parent)
{
	size_t i;

	if (++proc_calls == proc_fail)
		return NULL;
	if (parent)
		assert(parent->active);
	else
		assert(!strcmp(name, "perfmgr"));
	for (i = 0; i < ARRAY_SIZE(nodes); i++) {
		if (!nodes[i].active) {
			nodes[i] = (struct proc_dir_entry){ true, parent, name };
			live_nodes++;
			return &nodes[i];
		}
	}
	abort();
}
static struct proc_dir_entry *proc_create(const char *name, int mode,
		struct proc_dir_entry *parent, const struct file_operations *ops)
{
	struct proc_dir_entry *entry;

	assert(parent && parent->active);
	entry = proc_mkdir(name, parent);
	if (entry)
		publication_check(name);
	return entry;
}
static void proc_remove(struct proc_dir_entry *entry)
{
	size_t i;

	if (!entry)
		return;
	assert(entry->active);
	removal_check(entry);
	for (i = 0; i < ARRAY_SIZE(nodes); i++) {
		if (nodes[i].active && nodes[i].parent == entry)
			proc_remove(&nodes[i]);
	}
	entry->active = false;
	live_nodes--;
}

struct device { void (*release)(struct device *); };
struct platform_device { const char *name; int id; struct device dev; };
struct dev_pm_ops {
	int (*suspend)(struct device *);
	int (*resume)(struct device *);
};
struct platform_driver {
	int (*probe)(struct platform_device *);
	int (*remove)(struct platform_device *);
	struct { const char *name; const struct dev_pm_ops *pm; } driver;
};
static bool device_registered, driver_registered;
static int device_error, driver_error, dram_error, dram_calls;
static int device_references, device_releases;
static int platform_device_register(struct platform_device *device)
{
	assert(!device_registered && !device_references);
	device_references++;
	if (device_error)
		return device_error;
	device_registered = true;
	return 0;
}
static int platform_driver_register(struct platform_driver *driver)
{
	assert(device_registered && !driver_registered);
	if (driver_error)
		return driver_error;
	driver_registered = true;
	return 0;
}
static void platform_driver_unregister(struct platform_driver *driver)
{
	assert(device_registered && driver_registered);
	driver_registered = false;
}
static void platform_device_put(struct platform_device *device)
{
	assert(device_references == 1);
	assert(device->dev.release);
	device_references--;
	device_releases++;
	device->dev.release(&device->dev);
}
static void platform_device_unregister(struct platform_device *device)
{
	assert(device_registered && !driver_registered);
	device_registered = false;
	platform_device_put(device);
}
static int dram_ctrl_init(struct proc_dir_entry *parent)
{
	assert(parent && parent->active);
	dram_calls++;
	return dram_error;
}
void topo_ctrl_exit(void);
