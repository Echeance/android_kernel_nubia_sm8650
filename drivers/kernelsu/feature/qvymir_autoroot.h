/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __KSU_H_QVYMIR_AUTOROOT
#define __KSU_H_QVYMIR_AUTOROOT

#include <linux/types.h>

// qvymir (nubia RedMagic 10 Air ROM): root granted without the manager to
//  - uid shell, only inside a real `adb shell` session (an adbd ancestor),
//  - uid system, only for processes of the ROM's own settings app (Nocta, org.qvymir.tweaks).
// Off: kernelsu.qvymir_autoroot=0 (written by init from persist.sys.qvymir.autoroot).
bool ksu_qvymir_autoroot_for_current(uid_t uid);

#endif
