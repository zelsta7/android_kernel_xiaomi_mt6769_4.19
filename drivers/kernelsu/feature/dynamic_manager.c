#include "feature/dynamic_manager.h"
#include "manager/manager_identity.h"
#include "manager/throne_tracker.h"
#include "include/uapi/supercall.h"

static DEFINE_MUTEX(dynamic_manager_mutex);
static struct {
	unsigned int size;
	char hash[65];
	bool is_set;
} dynamic_manager = {
	.size = 0x300,
	.hash = "0000000000000000000000000000000000000000000000000000000000000000",
};

bool ksu_is_dynamic_manager_enabled(void)
{
	return READ_ONCE(dynamic_manager.is_set);
}

bool ksu_match_dynamic_manager(unsigned int size, const char *hash, u8 *index)
{
	bool match;

	mutex_lock(&dynamic_manager_mutex);
	match = dynamic_manager.is_set && size == dynamic_manager.size &&
		!strcmp(hash, dynamic_manager.hash);
	if (match && index)
		*index = KSU_SIGNATURE_INDEX_DYNAMIC_MANAGER;
	mutex_unlock(&dynamic_manager_mutex);
	return match;
}

int ksu_handle_dynamic_manager(struct ksu_dynamic_manager_cmd *cmd)
{
	int i, ret = 0;
	bool scan = false;

	if (!cmd)
		return -EINVAL;
	if (cmd->operation == DYNAMIC_MANAGER_OP_SET ||
	    cmd->operation == DYNAMIC_MANAGER_OP_SET_SYNCHRONOUS) {
		if (cmd->size < 0x100 || cmd->size > 0x1000)
			return -EINVAL;
		for (i = 0; i < 64; i++) {
			u8 c = cmd->hash[i];
			if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
				return -EINVAL;
		}
	}

	/* Exclude pending scans so a wipe cannot be undone by a stale commit. */
	mutex_lock(&throne_tracker_mutex);
	mutex_lock(&dynamic_manager_mutex);
	switch (cmd->operation) {
	case DYNAMIC_MANAGER_OP_SET:
	case DYNAMIC_MANAGER_OP_SET_SYNCHRONOUS:
		ksu_unregister_manager_by_signature_index(KSU_SIGNATURE_INDEX_DYNAMIC_MANAGER);
		dynamic_manager.size = cmd->size;
		memcpy(dynamic_manager.hash, cmd->hash, 64);
		dynamic_manager.hash[64] = '\0';
		WRITE_ONCE(dynamic_manager.is_set, true);
		scan = true;
		break;
	case DYNAMIC_MANAGER_OP_GET:
		if (!dynamic_manager.is_set) {
			ret = -ENODATA;
			break;
		}
		cmd->size = dynamic_manager.size;
		memcpy(cmd->hash, dynamic_manager.hash, 64);
		break;
	case DYNAMIC_MANAGER_OP_WIPE:
		WRITE_ONCE(dynamic_manager.is_set, false);
		dynamic_manager.size = 0x300;
		memset(dynamic_manager.hash, '0', 64);
		dynamic_manager.hash[64] = '\0';
		ksu_unregister_manager_by_signature_index(KSU_SIGNATURE_INDEX_DYNAMIC_MANAGER);
		break;
	default:
		ret = -EINVAL;
	}
	mutex_unlock(&dynamic_manager_mutex);
	/* Scanning calls the matcher: never hold its mutex across tracking. */
	mutex_unlock(&throne_tracker_mutex);
	if (scan)
		track_throne(cmd->operation == DYNAMIC_MANAGER_OP_SET_SYNCHRONOUS ?
			TRACK_THRONE_FORCE_SYNCHRONOUS : 0);
	return ret;
}
