#ifndef __KSU_H_MANAGER_IDENTITY
#define __KSU_H_MANAGER_IDENTITY

// #include "allowlist.h"

#define KSU_INVALID_APPID -1
#define KSU_PER_USER_RANGE 100000

/*
 * Signature indices reported through KSU_IOCTL_GET_MANAGERS. They match the
 * BakaSU ABI: 0 BakaSU, 1 official KernelSU, 2 KernelSU-Next, 255 dynamic.
 * Local extension: 3 KazeSU.
 * 254 and 253 are reserved for debug and legacy toolkit managers.
 */
#define KSU_SIGNATURE_INDEX_BAKASU 0
#define KSU_SIGNATURE_INDEX_OFFICIAL 1
#define KSU_SIGNATURE_INDEX_KSUN 2
#define KSU_SIGNATURE_INDEX_KAZESU 3
#define KSU_SIGNATURE_INDEX_KSU_TOOLKIT 253
#define KSU_SIGNATURE_INDEX_KSU_DEBUG 254
#define KSU_SIGNATURE_INDEX_DYNAMIC_MANAGER 255

/*
 * Multiple managers (official KernelSU / KernelSU-Next / BakaSU / KazeSU) may be
 * installed at the same time. Every verified manager APK gets its own slot,
 * so all of them are crowned, get the driver fd and get seccomp disabled.
 */
#define KSU_MAX_MANAGERS 8

struct ksu_manager_slot {
	uid_t uid;
	int type; /* enum ksu_manager_type, -1 when unknown */
	u8 signature_index;
};

extern struct ksu_manager_slot ksu_managers[KSU_MAX_MANAGERS];
extern int ksu_manager_count;
extern int ksu_last_manager_appid;

static inline bool ksu_is_manager_appid_valid(void)
{
	return READ_ONCE(ksu_manager_count) > 0;
}

static inline bool ksu_has_manager(void)
{
	return READ_ONCE(ksu_manager_count) > 0;
}

static inline bool is_uid_manager(uid_t uid)
{
	int i;
	int count = READ_ONCE(ksu_manager_count);

	uid = uid % KSU_PER_USER_RANGE;
	for (i = 0; i < count && i < KSU_MAX_MANAGERS; i++) {
		if (READ_ONCE(ksu_managers[i].uid) == uid)
			return true;
	}
	return false;
}

static inline bool is_manager(void)
{
	return unlikely(is_uid_manager(current_uid().val));
}

static inline uid_t ksu_get_manager_appid(void)
{
	return (uid_t)READ_ONCE(ksu_last_manager_appid);
}

/* Returns the manager type for the given uid, or -1 if it is not a manager. */
static inline int ksu_manager_type_for_uid(uid_t uid)
{
	int i;
	int count = READ_ONCE(ksu_manager_count);

	uid = uid % KSU_PER_USER_RANGE;
	for (i = 0; i < count && i < KSU_MAX_MANAGERS; i++) {
		if (READ_ONCE(ksu_managers[i].uid) == uid)
			return READ_ONCE(ksu_managers[i].type);
	}
	return -1;
}

/* Returns the signature index for the given uid, or -1 if not a manager. */
static inline int ksu_manager_signature_index_for_uid(uid_t uid)
{
	int i;
	int count = READ_ONCE(ksu_manager_count);

	uid = uid % KSU_PER_USER_RANGE;
	for (i = 0; i < count && i < KSU_MAX_MANAGERS; i++) {
		if (READ_ONCE(ksu_managers[i].uid) == uid)
			return READ_ONCE(ksu_managers[i].signature_index);
	}
	return -1;
}

bool ksu_add_manager(uid_t appid, int type);
bool ksu_add_manager_with_signature(uid_t appid, int type, u8 signature_index);
void ksu_unregister_manager(uid_t appid);
void ksu_unregister_manager_by_signature_index(u8 signature_index);
void ksu_unregister_all_manager(void);
void ksu_clear_managers(void);
void ksu_set_manager_appid(uid_t appid);
int ksu_get_manager_signature_index_by_appid(uid_t appid);

struct ksu_get_managers_cmd;
int ksu_handle_get_managers_cmd(struct ksu_get_managers_cmd __user *arg,
				struct ksu_get_managers_cmd *cmd);

/* Builds the next manager list during a scan; committed as one change. */
void ksu_pending_reset(void);
bool ksu_pending_add(uid_t appid, int type, u8 signature_index);
void ksu_commit_pending(void);

#endif
