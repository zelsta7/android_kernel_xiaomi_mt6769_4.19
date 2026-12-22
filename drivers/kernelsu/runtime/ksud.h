#ifndef __KSU_H_KSUD
#define __KSU_H_KSUD

#define KSUD_PATH "/data/adb/ksud"

void ksu_ksud_init();
void ksu_ksud_exit();

static void ksu_stop_input_hook_runtime();

extern bool ksu_vfs_read_hook;
extern bool ksu_input_hook;

#endif
