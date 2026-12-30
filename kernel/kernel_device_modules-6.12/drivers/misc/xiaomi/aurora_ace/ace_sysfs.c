// SPDX-License-Identifier: GPL-2.0-only
/*
 * Aurora-ACE (ACE-v1) Sysfs Telemetry & Audit Interface (/sys/kernel/aurora_ace)
 */

#include <asm/page.h>
#include <linux/atomic.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/ktime.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/sysfs.h>

#include "aurora_ace_internal.h"

static ssize_t version_show(struct kobject *kobj, struct kobj_attribute *attr,
			    char *buf)
{
	return sysfs_emit(buf, "%s (abi=%u, kmi=6, target=mt6895/rubens)\n",
			  AURORA_ACE_VERSION, AURORA_ACE_ABI_REV);
}

static ssize_t status_show(struct kobject *kobj, struct kobj_attribute *attr,
			   char *buf)
{
	struct aurora_ace_ctx *ctx = ace_core_get_ctx();
	u64 now_ns = ktime_get_boottime_ns();

	return sysfs_emit(buf,
		"state=%s\n"
		"immutable_lock=%u\n"
		"baseline_sealed=%u\n"
		"baseline_slots=%u\n"
		"baseline_crc32=0x%08x\n"
		"verify_passes=%llu\n"
		"prologue_drifts=%llu\n"
		"mod_load_events=%llu\n"
		"mod_unload_events=%llu\n"
		"mod_flagged_events=%llu\n"
		"self_visible=%d\n"
		"pm_suspended=%d\n"
		"armed_uptime_ms=%llu\n",
		atomic_read(&ctx->rebooting) ? "disarming" : "armed",
		ctx->immutable_locked ? 1U : 0U,
		ctx->baseline_sealed ? 1U : 0U,
		ctx->slot_count,
		ctx->baseline_crc32,
		(unsigned long long)atomic64_read(&ctx->verify_passes),
		(unsigned long long)atomic64_read(&ctx->prologue_drifts),
		(unsigned long long)atomic64_read(&ctx->mod_load_events),
		(unsigned long long)atomic64_read(&ctx->mod_unload_events),
		(unsigned long long)atomic64_read(&ctx->mod_flagged_events),
		atomic_read(&ctx->self_visible),
		atomic_read(&ctx->pm_suspended),
		(unsigned long long)((now_ns - ctx->boot_armed_ns) / 1000000ULL));
}

static ssize_t baseline_sha256_show(struct kobject *kobj,
				    struct kobj_attribute *attr, char *buf)
{
	struct aurora_ace_ctx *ctx = ace_core_get_ctx();

	return sysfs_emit(buf, "%*phN\n", (int)SHA256_DIGEST_SIZE,
			  ctx->baseline_digest);
}

static ssize_t policy_show(struct kobject *kobj, struct kobj_attribute *attr,
			   char *buf)
{
	struct aurora_ace_ctx *ctx = ace_core_get_ctx();
	u32 m = ctx->policy_mask;

	return sysfs_emit(buf, "0x%02x [%s%s%s%s%s]\n", m,
			  (m & ACE_POLICY_MOD_AUDIT) ? "mod_audit " : "",
			  (m & ACE_POLICY_PROLOGUE_VERIFY) ? "prologue_verify " : "",
			  (m & ACE_POLICY_IMMUTABLE_LOCK) ? "immutable_lock " : "",
			  (m & ACE_POLICY_PM_SUSPEND_GUARD) ? "pm_guard " : "",
			  (m & ACE_POLICY_REBOOT_GUARD) ? "reboot_guard" : "");
}

static ssize_t audit_log_show(struct kobject *kobj,
			      struct kobj_attribute *attr, char *buf)
{
	struct aurora_ace_ctx *ctx = ace_core_get_ctx();
	struct ace_audit_event ev;
	unsigned long flags;
	u32 count, start, i;
	int len = 0;

	spin_lock_irqsave(&ctx->ring_lock, flags);
	count = ctx->ring_count;
	start = (ctx->ring_head + ACE_EVENT_RING_SIZE - count) %
		ACE_EVENT_RING_SIZE;
	spin_unlock_irqrestore(&ctx->ring_lock, flags);

	for (i = 0; i < count; i++) {
		spin_lock_irqsave(&ctx->ring_lock, flags);
		ev = ctx->ring[(start + i) % ACE_EVENT_RING_SIZE];
		spin_unlock_irqrestore(&ctx->ring_lock, flags);

		len += sysfs_emit_at(buf, len,
				     "[%llu ms] %-15s target=%s detail=%s\n",
				     (unsigned long long)(ev.ts_ns / 1000000ULL),
				     ace_event_type_str(ev.type),
				     ev.target, ev.detail);
		if (len >= PAGE_SIZE - 128)
			break;
	}

	return len;
}

static struct kobj_attribute ace_attr_version = __ATTR_RO(version);
static struct kobj_attribute ace_attr_status = __ATTR_RO(status);
static struct kobj_attribute ace_attr_baseline_sha256 =
	__ATTR_RO(baseline_sha256);
static struct kobj_attribute ace_attr_policy = __ATTR_RO(policy);
static struct kobj_attribute ace_attr_audit_log = __ATTR_RO(audit_log);

static struct attribute *ace_sysfs_attrs[] = {
	&ace_attr_version.attr,
	&ace_attr_status.attr,
	&ace_attr_baseline_sha256.attr,
	&ace_attr_policy.attr,
	&ace_attr_audit_log.attr,
	NULL,
};

static const struct attribute_group ace_sysfs_group = {
	.attrs = ace_sysfs_attrs,
};

int ace_sysfs_init(struct aurora_ace_ctx *ctx)
{
	int ret;

	ctx->sysfs_kobj = kobject_create_and_add(AURORA_ACE_TAG, kernel_kobj);
	if (!ctx->sysfs_kobj)
		return -ENOMEM;

	ret = sysfs_create_group(ctx->sysfs_kobj, &ace_sysfs_group);
	if (ret) {
		kobject_put(ctx->sysfs_kobj);
		ctx->sysfs_kobj = NULL;
		return ret;
	}

	return 0;
}

void ace_sysfs_exit(struct aurora_ace_ctx *ctx)
{
	if (!ctx->sysfs_kobj)
		return;

	sysfs_remove_group(ctx->sysfs_kobj, &ace_sysfs_group);
	kobject_put(ctx->sysfs_kobj);
	ctx->sysfs_kobj = NULL;
}
