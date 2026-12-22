/* SPDX-License-Identifier: GPL-2.0 */
/* Fault injection into extracted registration; models API lifetime, not kernfs. */
#ifndef SUGOV_LIFECYCLE_SHIM_H
#define SUGOV_LIFECYCLE_SHIM_H

#define GFP_KERNEL 0
#define kzalloc(size, flags) test_kzalloc(size)
#define kfree(ptr) test_kfree(ptr)
#define __ATTR(n, mode, s, w) { .attr = { .name = #n }, .show = s, .store = w }
#define sysfs_attr_init(attr) ((void)(attr))

static int fault_stage, allocations, file_stage, files_live, objects_added;
static int reset_after_drain;
static bool inject_store;
static struct kobj_attribute *first_attr;
static struct kobject *published_kobj;
static pthread_t active_store;
static pthread_mutex_t drain_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t drain_cond = PTHREAD_COND_INITIALIZER;
static bool store_waiting, release_store;

static void sugov_ext_release(struct kobject *kobj);
static struct kobj_type sugov_ext_ktype = { .release = sugov_ext_release };

static void *test_kzalloc(size_t size)
{
	void *p;

	if (fault_stage == 1)
		return NULL;
	p = calloc(1, size);
	assert(p);
	allocations++;
	return p;
}

static void test_kfree(void *p)
{
	assert(allocations > 0);
	allocations--;
	free(p);
}

static void kobject_init(struct kobject *kobj, struct kobj_type *type)
{
	kobj->type = type;
}

static int kobject_add(struct kobject *kobj, struct kobject *parent, const char *name)
{
	(void)kobj; (void)parent; (void)name;
	if (fault_stage == 2)
		return -ENOMEM;
	objects_added++;
	return 0;
}

static void kobject_del(struct kobject *kobj)
{
	(void)kobj;
	assert(objects_added == 1 && !files_live);
	objects_added--;
}

static void kobject_put(struct kobject *kobj)
{
	assert(!objects_added && !files_live);
	kobj->type->release(kobj);
}

static void *pending_store(void *unused)
{
	struct sugov_ext *ext = container_of(published_kobj, struct sugov_ext, kobj);

	(void)unused;
	assert(!pthread_mutex_lock(&drain_lock));
	store_waiting = true;
	assert(!pthread_cond_broadcast(&drain_cond));
	while (!release_store)
		assert(!pthread_cond_wait(&drain_cond, &drain_lock));
	assert(!pthread_mutex_unlock(&drain_lock));
	/* A prematurely reset/unpublished policy would lose this active write. */
	assert(ext->sg_policy);
	assert(first_attr->store(published_kobj, first_attr, "4294967295", 10) == 10);
	return NULL;
}

static int sysfs_create_file(struct kobject *kobj, struct attribute *attr)
{
	file_stage++;
	if (file_stage == 2 && inject_store) {
		published_kobj = kobj;
		assert(!pthread_create(&active_store, NULL, pending_store, NULL));
		assert(!pthread_mutex_lock(&drain_lock));
		while (!store_waiting)
			assert(!pthread_cond_wait(&drain_cond, &drain_lock));
		assert(!pthread_mutex_unlock(&drain_lock));
	}
	if (fault_stage == file_stage + 2)
		return -ENOMEM;
	if (file_stage == 1)
		first_attr = container_of(attr, struct kobj_attribute, attr);
	files_live++;
	return 0;
}

static void sysfs_remove_file(struct kobject *kobj, struct attribute *attr)
{
	struct sugov_ext *ext = container_of(kobj, struct sugov_ext, kobj);

	(void)attr;
	assert(ext->sg_policy && allocations == 1 && files_live);
	if (store_waiting) {
		assert(!pthread_mutex_lock(&drain_lock));
		release_store = true;
		assert(!pthread_cond_broadcast(&drain_cond));
		assert(!pthread_mutex_unlock(&drain_lock));
		assert(!pthread_join(active_store, NULL));
		assert(ext->sg_policy->ext_up_set);
		assert(ext->sg_policy->up_rate_delay_ns == INT64_C(4294967295000));
		reset_after_drain++;
		store_waiting = false;
	}
	files_live--;
}

#endif
