// SPDX-License-Identifier: GPL-2.0-only
/*
 * Aurora-ACE (ACE-v1) Core Lifecycle, Immutable Lock & PM/Reboot Guard
 *
 * Strictly KMI-6 compliant: uses only exported vmlinux symbols, zero
 * foreground fast-path hooks, and zero deep-sleep wakeup overhead.
 */

#define pr_fmt(fmt) AURORA_ACE_TAG ": " fmt

#include <linux/atomic.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/notifier.h>
#include <linux/reboot.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/suspend.h>

#include "aurora_ace_internal.h"

static bool immutable_lock = true;
module_param(immutable_lock, bool, 0444);
MODULE_PARM_DESC(immutable_lock,
		 "Lock module refcount at load to prevent runtime unloading");

static struct aurora_ace_ctx g_ace_ctx;

struct aurora_ace_ctx *ace_core_get_ctx(void)
{
	return &g_ace_ctx;
}

const char *ace_event_type_str(enum ace_event_type type)
{
	switch (type) {
	case ACE_EVT_BOOT_ARMED:
		return "boot_armed";
	case ACE_EVT_MOD_LOAD:
		return "mod_load";
	case ACE_EVT_MOD_UNLOAD:
		return "mod_unload";
	case ACE_EVT_SUSPICIOUS_MOD:
		return "suspicious_mod";
	case ACE_EVT_PROLOGUE_SEALED:
		return "prologue_sealed";
	case ACE_EVT_PROLOGUE_DRIFT:
		return "prologue_drift";
	case ACE_EVT_SELF_HIDDEN:
		return "self_hidden";
	case ACE_EVT_PM_SUSPEND:
		return "pm_suspend";
	case ACE_EVT_PM_RESUME:
		return "pm_resume";
	case ACE_EVT_REBOOT_DISARM:
		return "reboot_disarm";
	default:
		return "unknown";
	}
}

void ace_record_event(enum ace_event_type type, const char *target,
		      const char *detail)
{
	struct aurora_ace_ctx *ctx = &g_ace_ctx;
	struct ace_audit_event *evt;
	unsigned long flags;

	spin_lock_irqsave(&ctx->ring_lock, flags);
	evt = &ctx->ring[ctx->ring_head];
	evt->ts_ns = ktime_get_boottime_ns();
	evt->type = type;
	strscpy(evt->target, target ? target : "-", sizeof(evt->target));
	strscpy(evt->detail, detail ? detail : "-", sizeof(evt->detail));

	ctx->ring_head = (ctx->ring_head + 1U) % ACE_EVENT_RING_SIZE;
	if (ctx->ring_count < ACE_EVENT_RING_SIZE)
		ctx->ring_count++;
	spin_unlock_irqrestore(&ctx->ring_lock, flags);
}

static int ace_pm_notify(struct notifier_block *nb, unsigned long action,
			 void *data)
{
	struct aurora_ace_ctx *ctx = &g_ace_ctx;

	switch (action) {
	case PM_SUSPEND_PREPARE:
	case PM_HIBERNATION_PREPARE:
		atomic_set(&ctx->pm_suspended, 1);
		ace_prologue_pause(ctx);
		ace_record_event(ACE_EVT_PM_SUSPEND, "s2idle",
				 "deferrable verify paused");
		break;
	case PM_POST_SUSPEND:
	case PM_POST_HIBERNATION:
		atomic_set(&ctx->pm_suspended, 0);
		if (!atomic_read(&ctx->rebooting))
			ace_prologue_resume(ctx);
		ace_record_event(ACE_EVT_PM_RESUME, "s2idle",
				 "deferrable verify re-armed");
		break;
	default:
		break;
	}

	return NOTIFY_DONE;
}

static struct notifier_block ace_pm_nb = {
	.notifier_call = ace_pm_notify,
};

static int ace_reboot_notify(struct notifier_block *nb, unsigned long action,
			     void *data)
{
	struct aurora_ace_ctx *ctx = &g_ace_ctx;

	if (action == SYS_RESTART || action == SYS_HALT ||
	    action == SYS_POWER_OFF) {
		atomic_set(&ctx->rebooting, 1);
		ace_prologue_pause(ctx);
		ace_record_event(ACE_EVT_REBOOT_DISARM, "reboot-guard",
				 "clean shutdown transition");
	}

	return NOTIFY_DONE;
}

static struct notifier_block ace_reboot_nb = {
	.notifier_call = ace_reboot_notify,
};

static int __init aurora_ace_init(void)
{
	struct aurora_ace_ctx *ctx = &g_ace_ctx;
	int ret;

	memset(ctx, 0, sizeof(*ctx));
	spin_lock_init(&ctx->ring_lock);
	ctx->boot_armed_ns = ktime_get_boottime_ns();
	atomic_set(&ctx->pm_suspended, 0);
	atomic_set(&ctx->rebooting, 0);
	atomic_set(&ctx->self_visible, 1);

	ctx->policy_mask = ACE_POLICY_MOD_AUDIT |
			   ACE_POLICY_PROLOGUE_VERIFY |
			   ACE_POLICY_PM_SUSPEND_GUARD |
			   ACE_POLICY_REBOOT_GUARD;

	ret = ace_prologue_init(ctx);
	if (ret) {
		pr_err("prologue baseline init failed (%d)\n", ret);
		return ret;
	}

	ret = ace_mod_audit_init(ctx);
	if (ret) {
		pr_err("module notifier init failed (%d)\n", ret);
		goto err_prologue;
	}

	ret = register_pm_notifier(&ace_pm_nb);
	if (ret) {
		pr_warn("PM notifier registration skipped (%d)\n", ret);
		ctx->policy_mask &= ~ACE_POLICY_PM_SUSPEND_GUARD;
	}

	ret = register_reboot_notifier(&ace_reboot_nb);
	if (ret) {
		pr_warn("reboot notifier registration skipped (%d)\n", ret);
		ctx->policy_mask &= ~ACE_POLICY_REBOOT_GUARD;
	}

	ret = ace_sysfs_init(ctx);
	if (ret)
		pr_warn("sysfs telemetry interface unavailable (%d)\n", ret);

	if (immutable_lock && try_module_get(THIS_MODULE)) {
		ctx->immutable_locked = true;
		ctx->policy_mask |= ACE_POLICY_IMMUTABLE_LOCK;
	}

	ace_record_event(ACE_EVT_BOOT_ARMED, AURORA_ACE_VERSION,
			 ctx->immutable_locked ?
			 "EL1 monitor armed (immutable)" :
			 "EL1 monitor armed (unlocked)");

	pr_info("%s EL1 integrity monitor armed (slots=%u crc=0x%08x sha256=%8phN lock=%u KMI-6)\n",
		AURORA_ACE_VERSION, ctx->slot_count, ctx->baseline_crc32,
		ctx->baseline_digest, ctx->immutable_locked ? 1U : 0U);

	return 0;

err_prologue:
	ace_prologue_exit(ctx);
	return ret;
}

static void __exit aurora_ace_exit(void)
{
	struct aurora_ace_ctx *ctx = &g_ace_ctx;

	ace_sysfs_exit(ctx);
	if (ctx->policy_mask & ACE_POLICY_REBOOT_GUARD)
		unregister_reboot_notifier(&ace_reboot_nb);
	if (ctx->policy_mask & ACE_POLICY_PM_SUSPEND_GUARD)
		unregister_pm_notifier(&ace_pm_nb);
	ace_mod_audit_exit(ctx);
	ace_prologue_exit(ctx);
	pr_info("%s EL1 integrity monitor disarmed\n", AURORA_ACE_VERSION);
}

module_init(aurora_ace_init);
module_exit(aurora_ace_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Snownights");
MODULE_DESCRIPTION("Aurora-ACE EL1 Kernel Anti-Cheat & Integrity Subsystem (KMI-6)");
MODULE_VERSION(AURORA_ACE_VERSION);
