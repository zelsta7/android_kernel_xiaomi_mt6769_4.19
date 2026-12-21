#ifndef __KSU_H_MANAGER_IDENTITY
#define __KSU_H_MANAGER_IDENTITY

// #include "allowlist.h"

#define KSU_INVALID_APPID -1
#define KSU_PER_USER_RANGE 100000

/*
 * Multiple managers (ReSukiSU / KazeSU / ...) may be installed at the same
 * time.  Every verified manager APK gets its own slot, so all of them are
 * crowned, get the driver fd and get seccomp disabled.
 */
#define KSU_MAX_MANAGERS 8

struct ksu_manager_slot {
	uid_t uid;
	int type; /* enum ksu_manager_type, -1 when unknown */
};

extern struct ksu_manager_slot ksu_managers[KSU_MAX_MANAGERS];
extern int ksu_manager_count;

static inline bool ksu_is_manager_appid_valid()
{
	return ksu_manager_count > 0;
}

static inline bool is_uid_manager(uid_t uid)
{
	int i;

	uid = uid % KSU_PER_USER_RANGE;
	for (i = 0; i < ksu_manager_count; i++) {
		if (ksu_managers[i].uid == uid)
			return true;
	}
	return false;
}

static inline bool is_manager()
{
	return unlikely(is_uid_manager(current_uid().val));
}

static inline uid_t ksu_get_manager_appid()
{
	return ksu_manager_count > 0 ? ksu_managers[0].uid : (uid_t)KSU_INVALID_APPID;
}

static inline bool ksu_add_manager(uid_t appid, int type)
{
	int i;

	appid = appid % KSU_PER_USER_RANGE;
	for (i = 0; i < ksu_manager_count; i++) {
		if (ksu_managers[i].uid == appid) {
			if (type >= 0)
				ksu_managers[i].type = type;
			return false;
		}
	}
	if (ksu_manager_count >= KSU_MAX_MANAGERS)
		return false;
	ksu_managers[ksu_manager_count].uid = appid;
	ksu_managers[ksu_manager_count].type = type;
	ksu_manager_count++;
	return true;
}

/* Returns the manager type for the given uid, or -1 if it is not a manager. */
static inline int ksu_manager_type_for_uid(uid_t uid)
{
	int i;

	uid = uid % KSU_PER_USER_RANGE;
	for (i = 0; i < ksu_manager_count; i++) {
		if (ksu_managers[i].uid == uid)
			return ksu_managers[i].type;
	}
	return -1;
}

static inline void ksu_clear_managers()
{
	ksu_manager_count = 0;
}

/* Legacy single-manager setter: replaces the whole list. */
static inline void ksu_set_manager_appid(uid_t appid)
{
	ksu_clear_managers();
	if (appid != (uid_t)KSU_INVALID_APPID)
		ksu_add_manager(appid, -1);
}

static inline void ksu_invalidate_manager_uid()
{
	ksu_clear_managers();
}

/*
 * A scan builds its result in a pending list and publishes it only when it
 * found at least one manager, so a transient failure (for example /data/app
 * not being ready yet) can never wipe a manager that is already crowned.
 */
extern struct ksu_manager_slot ksu_pending_managers[KSU_MAX_MANAGERS];
extern int ksu_pending_count;

static inline void ksu_pending_reset(void)
{
	ksu_pending_count = 0;
}

static inline bool ksu_pending_add(uid_t appid, int type)
{
	int i;

	appid = appid % KSU_PER_USER_RANGE;
	for (i = 0; i < ksu_pending_count; i++) {
		if (ksu_pending_managers[i].uid == appid) {
			if (type >= 0)
				ksu_pending_managers[i].type = type;
			return false;
		}
	}
	if (ksu_pending_count >= KSU_MAX_MANAGERS)
		return false;
	ksu_pending_managers[ksu_pending_count].uid = appid;
	ksu_pending_managers[ksu_pending_count].type = type;
	ksu_pending_count++;
	return true;
}

static inline void ksu_commit_pending(void)
{
	int i;

	if (ksu_pending_count <= 0)
		return;
	for (i = 0; i < ksu_pending_count; i++)
		ksu_managers[i] = ksu_pending_managers[i];
	ksu_manager_count = ksu_pending_count;
}

#endif
