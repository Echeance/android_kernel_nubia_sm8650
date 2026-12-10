// SPDX-License-Identifier: GPL-2.0-only
// qvymir: automatic KernelSU root for adb and for the ROM's settings app (Nocta), see qvymir_autoroot.h.
#include <linux/cred.h>
#include <linux/moduleparam.h>
#include <linux/rcupdate.h>
#include <linux/sched.h>
#include <linux/string.h>

#include "feature/qvymir_autoroot.h"
#include "selinux/selinux.h"

static bool qvymir_autoroot = true;
module_param(qvymir_autoroot, bool, 0644);

#define QVYMIR_SHELL_UID 2000
#define QVYMIR_SYSTEM_UID 1000
#define QVYMIR_MAX_DEPTH 32
// The kernel keeps the last 15 characters of the process name: "org.qvymir.tweaks" -> "g.qvymir.tweaks"
#define QVYMIR_APP_COMM "g.qvymir.tweaks"

static bool is_nocta_app(const struct task_struct *t, const struct cred *cred)
{
    return __kuid_val(cred->uid) == QVYMIR_SYSTEM_UID && !strncmp(t->comm, QVYMIR_APP_COMM, TASK_COMM_LEN);
}

bool ksu_qvymir_autoroot_for_current(uid_t uid)
{
    struct task_struct *t;
    int depth = 0;
    bool found = false;

    if (!READ_ONCE(qvymir_autoroot) || (uid != QVYMIR_SHELL_UID && uid != QVYMIR_SYSTEM_UID))
        return false;

    rcu_read_lock();
    // Stop at init: orphans reparented to it are not attached to the session / the app any more
    for (t = current; t->pid > 1 && depth < QVYMIR_MAX_DEPTH; t = rcu_dereference(t->real_parent), depth++) {
        const struct cred *cred = __task_cred(t);
        if (uid == QVYMIR_SHELL_UID ? is_adbd(cred) : is_nocta_app(t, cred)) {
            found = true;
            break;
        }
    }
    rcu_read_unlock();
    return found;
}
