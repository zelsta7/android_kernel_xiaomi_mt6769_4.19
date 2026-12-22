#ifndef __KSU_H_DYNAMIC_MANAGER
#define __KSU_H_DYNAMIC_MANAGER

#include <linux/types.h>

struct ksu_dynamic_manager_cmd;
int ksu_handle_dynamic_manager(struct ksu_dynamic_manager_cmd *cmd);
bool ksu_is_dynamic_manager_enabled(void);
bool ksu_match_dynamic_manager(unsigned int size, const char *hash, u8 *index);

#endif
