/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __KSU_H_QVYMIR_AUTOROOT
#define __KSU_H_QVYMIR_AUTOROOT

#include <linux/types.h>

// qvymir (nubia RedMagic 10 Air ROM): root granted without the manager to
//  - uid shell, only inside a real `adb shell` session (an adbd ancestor),
//  - uid system, only for processes of the ROM's own settings app (Nocta, org.qvymir.tweaks).
// Off: kernelsu.qvymir_autoroot=0 (written by init from persist.sys.qvymir.autoroot).
bool ksu_qvymir_autoroot_for_current(uid_t uid);

// KernelSU only hooks the syscalls of MARKED tasks, and marks a zygote child at setresuid() from its uid alone,
// before the app has its name. With autoroot on, every uid system child is marked there (so that Nocta is), then
// ksu_qvymir_unmark_if_foreign() (called from the hooked syscalls) unmarks it as soon as it has a name and is
// neither Nocta nor a descendant of it: system_server, Settings... are not hooked any more.
bool ksu_qvymir_mark_on_setuid(uid_t new_uid);
void ksu_qvymir_unmark_if_foreign(void);

#endif
