/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _FPSGO_NATIVE_H
#define _FPSGO_NATIVE_H

int fpsgo_native_init(void);
void fpsgo_native_exit(void);
int fpsgo_update_task_min(const void *owner, int pid, unsigned int value);
void fpsgo_release_task_votes(const void *owner);

#endif
