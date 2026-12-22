#ifndef __KSU_H_APK_V2_SIGN
#define __KSU_H_APK_V2_SIGN

#include <linux/types.h>
#include <linux/compiler.h>

enum ksu_manager_type {
	KSU_MANAGER_UNKNOWN = 0,
	KSU_MANAGER_OFFICIAL,
	KSU_MANAGER_KSUN,
	KSU_MANAGER_BKSU,
	KSU_MANAGER_KAZESU,
};

/* 1 trusted, 0 rejected, negative errno for a scan that must be retried. */
int is_manager_apk(char *path, u8 *signature_index);
enum ksu_manager_type ksu_manager_type_from_signature_index(u8 signature_index);
enum ksu_manager_type ksu_get_manager_type(void);
u32 ksu_get_manager_version(void);
const char *ksu_get_manager_version_tag(void);
const char *ksu_get_manager_version_full(void);
int get_pkg_from_apk_dir_path(char *pkg, const char *path);

#endif
