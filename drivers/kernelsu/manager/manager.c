#include <linux/mutex.h>
#include <linux/sched.h>
#include <linux/uaccess.h>

#include "include/ksu.h"
#include "manager/manager_identity.h"
#include "policy/uid_policy.h"
#include "include/uapi/supercall.h"

struct ksu_manager_slot ksu_managers[KSU_MAX_MANAGERS];
int ksu_manager_count;
int ksu_last_manager_appid = KSU_INVALID_APPID;

/* Only touched by the throne tracker scan under throne_tracker_mutex. */
static struct ksu_manager_slot ksu_pending_managers[KSU_MAX_MANAGERS];
static int ksu_pending_count;

static void ksu_manager_store_slot(int index, uid_t uid, int type, u8 signature_index)
{
	WRITE_ONCE(ksu_managers[index].uid, uid);
	WRITE_ONCE(ksu_managers[index].type, type);
	WRITE_ONCE(ksu_managers[index].signature_index, signature_index);
}

bool ksu_add_manager_with_signature(uid_t appid, int type, u8 signature_index)
{
	uid_t uid = appid % KSU_PER_USER_RANGE;
	int i, count;
	bool added = false;

	if (appid == (uid_t)KSU_INVALID_APPID)
		return false;

	mutex_lock(&ksu_uid_policy_mutex);

	count = READ_ONCE(ksu_manager_count);
	for (i = 0; i < count && i < KSU_MAX_MANAGERS; i++) {
		if (READ_ONCE(ksu_managers[i].uid) == uid)
			goto out;
	}

	if (count >= KSU_MAX_MANAGERS)
		goto out;

	ksu_manager_store_slot(count, uid, type, signature_index);
	smp_wmb();
	WRITE_ONCE(ksu_manager_count, count + 1);

	if (READ_ONCE(ksu_last_manager_appid) == KSU_INVALID_APPID)
		WRITE_ONCE(ksu_last_manager_appid, (int)uid);

	ksu_uid_policy_changed();
	added = true;
out:
	mutex_unlock(&ksu_uid_policy_mutex);

	if (added)
		ksu_uid_policy_notify();
	return added;
}

bool ksu_add_manager(uid_t appid, int type)
{
	return ksu_add_manager_with_signature(appid, type, KSU_SIGNATURE_INDEX_KSU_TOOLKIT);
}

void ksu_unregister_manager(uid_t appid)
{
	uid_t uid = appid % KSU_PER_USER_RANGE;
	int i, idx = -1, count;
	bool changed = false;

	mutex_lock(&ksu_uid_policy_mutex);

	count = READ_ONCE(ksu_manager_count);
	for (i = 0; i < count && i < KSU_MAX_MANAGERS; i++) {
		if (READ_ONCE(ksu_managers[i].uid) == uid) {
			idx = i;
			break;
		}
	}

	if (idx < 0)
		goto out;

	for (i = idx; i < count - 1; i++) {
		ksu_manager_store_slot(i,
			READ_ONCE(ksu_managers[i + 1].uid),
			READ_ONCE(ksu_managers[i + 1].type),
			READ_ONCE(ksu_managers[i + 1].signature_index));
	}
	ksu_manager_store_slot(count - 1, 0, 0, 0);
	smp_wmb();
	WRITE_ONCE(ksu_manager_count, count - 1);

	/* BakaSU picks the first surviving manager as the new last manager. */
	if (READ_ONCE(ksu_last_manager_appid) == (int)uid) {
		WRITE_ONCE(ksu_last_manager_appid,
			count - 1 > 0 ? (int)READ_ONCE(ksu_managers[0].uid) : KSU_INVALID_APPID);
	}

	ksu_uid_policy_changed();
	changed = true;
out:
	mutex_unlock(&ksu_uid_policy_mutex);

	if (changed)
		ksu_uid_policy_notify();
}

void ksu_unregister_manager_by_signature_index(u8 signature_index)
{
	struct ksu_manager_slot survivors[KSU_MAX_MANAGERS];
	int i, count, survivor_count = 0;
	bool changed = false, last_removed = false;
	int last;

	mutex_lock(&ksu_uid_policy_mutex);
	last = READ_ONCE(ksu_last_manager_appid);

	count = READ_ONCE(ksu_manager_count);
	for (i = 0; i < count && i < KSU_MAX_MANAGERS; i++) {
		if (READ_ONCE(ksu_managers[i].signature_index) == signature_index) {
			if ((int)READ_ONCE(ksu_managers[i].uid) == last)
				last_removed = true;
			continue;
		}
		survivors[survivor_count].uid = READ_ONCE(ksu_managers[i].uid);
		survivors[survivor_count].type = READ_ONCE(ksu_managers[i].type);
		survivors[survivor_count].signature_index = READ_ONCE(ksu_managers[i].signature_index);
		survivor_count++;
	}

	if (survivor_count == count)
		goto out;

	for (i = 0; i < survivor_count; i++)
		ksu_manager_store_slot(i, survivors[i].uid, survivors[i].type, survivors[i].signature_index);
	for (; i < count; i++)
		ksu_manager_store_slot(i, 0, 0, 0);
	smp_wmb();
	WRITE_ONCE(ksu_manager_count, survivor_count);

	/* BakaSU picks the last surviving manager when the last one is removed. */
	if (last_removed) {
		WRITE_ONCE(ksu_last_manager_appid,
			survivor_count > 0 ? (int)survivors[survivor_count - 1].uid : KSU_INVALID_APPID);
	}

	ksu_uid_policy_changed();
	changed = true;
out:
	mutex_unlock(&ksu_uid_policy_mutex);

	if (changed)
		ksu_uid_policy_notify();
}

void ksu_unregister_all_manager(void)
{
	int i, count;
	bool changed = false;

	mutex_lock(&ksu_uid_policy_mutex);

	count = READ_ONCE(ksu_manager_count);
	if (count > 0) {
		for (i = 0; i < count && i < KSU_MAX_MANAGERS; i++)
			ksu_manager_store_slot(i, 0, 0, 0);
		smp_wmb();
		WRITE_ONCE(ksu_manager_count, 0);
		changed = true;
	}
	if (READ_ONCE(ksu_last_manager_appid) != KSU_INVALID_APPID) {
		WRITE_ONCE(ksu_last_manager_appid, KSU_INVALID_APPID);
		changed = true;
	}
	if (changed)
		ksu_uid_policy_changed();
	mutex_unlock(&ksu_uid_policy_mutex);

	if (changed)
		ksu_uid_policy_notify();
}

void ksu_clear_managers(void)
{
	ksu_unregister_all_manager();
}

void ksu_set_manager_appid(uid_t appid)
{
	ksu_unregister_manager_by_signature_index(KSU_SIGNATURE_INDEX_KSU_DEBUG);
	ksu_add_manager_with_signature(appid, -1, KSU_SIGNATURE_INDEX_KSU_DEBUG);
}

int ksu_get_manager_signature_index_by_appid(uid_t appid)
{
	uid_t uid = appid % KSU_PER_USER_RANGE;
	int i, count;

	count = READ_ONCE(ksu_manager_count);
	for (i = 0; i < count && i < KSU_MAX_MANAGERS; i++) {
		if (READ_ONCE(ksu_managers[i].uid) == uid)
			return READ_ONCE(ksu_managers[i].signature_index);
	}
	return -ENODATA;
}

int ksu_handle_get_managers_cmd(struct ksu_get_managers_cmd __user *arg,
				struct ksu_get_managers_cmd *cmd)
{
	struct ksu_manager_entry entries[KSU_MAX_MANAGERS];
	struct ksu_manager_entry __user *dst =
		(struct ksu_manager_entry __user *)((char __user *)arg + sizeof(*cmd));
	int i, count, copy_count;
	u16 max_allowed = cmd->count;

	memset(entries, 0, sizeof(entries));

	mutex_lock(&ksu_uid_policy_mutex);
	count = READ_ONCE(ksu_manager_count);
	if (count > KSU_MAX_MANAGERS)
		count = KSU_MAX_MANAGERS;
	for (i = 0; i < count; i++) {
		entries[i].uid = (u32)READ_ONCE(ksu_managers[i].uid);
		entries[i].signature_index = READ_ONCE(ksu_managers[i].signature_index);
	}
	mutex_unlock(&ksu_uid_policy_mutex);

	cmd->total_count = (u16)count;
	copy_count = min_t(int, count, max_allowed);
	cmd->count = (u16)copy_count;
	if (copy_count &&
	    copy_to_user(dst, entries, copy_count * sizeof(*entries)))
		return -EFAULT;

	return 0;
}

void ksu_pending_reset(void)
{
	ksu_pending_count = 0;
}

bool ksu_pending_add(uid_t appid, int type, u8 signature_index)
{
	uid_t uid = appid % KSU_PER_USER_RANGE;
	int i;

	if (appid == (uid_t)KSU_INVALID_APPID)
		return false;
	for (i = 0; i < ksu_pending_count; i++) {
		if (ksu_pending_managers[i].uid == uid)
			return false;
	}
	if (ksu_pending_count >= KSU_MAX_MANAGERS)
		return false;

	ksu_pending_managers[ksu_pending_count].uid = uid;
	ksu_pending_managers[ksu_pending_count].type = type;
	ksu_pending_managers[ksu_pending_count].signature_index = signature_index;
	ksu_pending_count++;
	return true;
}

void ksu_commit_pending(void)
{
	struct ksu_manager_slot next[KSU_MAX_MANAGERS];
	int next_count = ksu_pending_count;
	int i, count, current_last, new_last;
	bool changed = false, last_found = false;

	if (next_count > KSU_MAX_MANAGERS)
		next_count = KSU_MAX_MANAGERS;
	memcpy(next, ksu_pending_managers, next_count * sizeof(next[0]));

	mutex_lock(&ksu_uid_policy_mutex);

	count = READ_ONCE(ksu_manager_count);
	if (count != next_count) {
		changed = true;
	} else {
		for (i = 0; i < count; i++) {
			if (READ_ONCE(ksu_managers[i].uid) != next[i].uid ||
			    READ_ONCE(ksu_managers[i].type) != next[i].type ||
			    READ_ONCE(ksu_managers[i].signature_index) != next[i].signature_index) {
				changed = true;
				break;
			}
		}
	}

	current_last = READ_ONCE(ksu_last_manager_appid);
	for (i = 0; i < next_count; i++) {
		if ((int)next[i].uid == current_last) {
			last_found = true;
			break;
		}
	}
	if (last_found)
		new_last = current_last;
	else if (next_count > 0)
		new_last = (int)next[0].uid;
	else
		new_last = KSU_INVALID_APPID;

	if (new_last != current_last)
		changed = true;

	if (changed) {
		for (i = 0; i < next_count; i++)
			ksu_manager_store_slot(i, next[i].uid, next[i].type, next[i].signature_index);
		for (; i < count && i < KSU_MAX_MANAGERS; i++)
			ksu_manager_store_slot(i, 0, 0, 0);
		smp_wmb();
		WRITE_ONCE(ksu_manager_count, next_count);
		WRITE_ONCE(ksu_last_manager_appid, new_last);
		ksu_uid_policy_changed();
	}

	mutex_unlock(&ksu_uid_policy_mutex);

	if (changed)
		ksu_uid_policy_notify();
}
