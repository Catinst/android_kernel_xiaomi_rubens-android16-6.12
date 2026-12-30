// SPDX-License-Identifier: GPL-2.0-only
/*
 * Aurora-ACE (ACE-v1) EL1 Text & Dispatch Prologue Integrity Verifier
 *
 * Captures SHA-256 and CRC32 baselines of bounded ARM64 entry prologues
 * using copy_from_kernel_nofault() and verifies them opportunistically via
 * a deferrable workqueue that never wakes an idle CPU during s2idle.
 */

#define pr_fmt(fmt) AURORA_ACE_TAG ": " fmt

#include <crypto/sha2.h>
#include <linux/atomic.h>
#include <linux/crc32.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/ratelimit.h>
#include <linux/reboot.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

#include "aurora_ace_internal.h"

/* Classify ARM64 inline branch / literal-load trampoline instructions */
static bool ace_is_arm64_trampoline(const u8 *code)
{
	u32 insn0, insn1;

	memcpy(&insn0, code, sizeof(insn0));
	memcpy(&insn1, code + 4, sizeof(insn1));

	/* B <imm26> or BL <imm26> */
	if ((insn0 & 0xfc000000U) == 0x14000000U ||
	    (insn0 & 0xfc000000U) == 0x94000000U)
		return true;

	/* LDR Xn, #lit followed by BR/BLR Xn */
	if ((insn0 & 0xff000000U) == 0x58000000U &&
	    ((insn1 & 0xfffffc1fU) == 0xd61f0000U ||
	     (insn1 & 0xfffffc1fU) == 0xd63f0000U))
		return true;

	return false;
}

static void ace_register_slot(struct aurora_ace_ctx *ctx, const char *name,
			      const void *addr)
{
	struct ace_prologue_slot *slot;

	if (ctx->slot_count >= ACE_PROLOGUE_SLOTS || !addr)
		return;

	slot = &ctx->slots[ctx->slot_count++];
	slot->name = name;
	slot->addr = addr;
	slot->readable = false;
	slot->crc32 = 0;

	if (copy_from_kernel_nofault(slot->baseline, addr,
				     ACE_PROLOGUE_BYTES) == 0) {
		slot->crc32 = crc32_le(~0U, slot->baseline,
				       ACE_PROLOGUE_BYTES);
		slot->readable = true;
	}
}

static void ace_seal_baseline(struct aurora_ace_ctx *ctx)
{
	u8 aggregate[ACE_PROLOGUE_SLOTS * ACE_PROLOGUE_BYTES];
	size_t agg_len = 0;
	u32 i;

	memset(aggregate, 0, sizeof(aggregate));

	ace_register_slot(ctx, "register_module_notifier",
			  (const void *)(unsigned long)register_module_notifier);
	ace_register_slot(ctx, "try_module_get",
			  (const void *)(unsigned long)try_module_get);
	ace_register_slot(ctx, "register_reboot_notifier",
			  (const void *)(unsigned long)register_reboot_notifier);
	ace_register_slot(ctx, "sysfs_create_group",
			  (const void *)(unsigned long)sysfs_create_group);
	ace_register_slot(ctx, "ace_core_get_ctx",
			  (const void *)(unsigned long)ace_core_get_ctx);
	ace_register_slot(ctx, "ace_mod_audit_notify",
			  ace_mod_audit_entry_addr());
	ace_register_slot(ctx, "ace_prologue_verify_now",
			  (const void *)(unsigned long)ace_prologue_verify_now);

	for (i = 0; i < ctx->slot_count; i++) {
		if (!ctx->slots[i].readable)
			continue;
		memcpy(aggregate + agg_len, ctx->slots[i].baseline,
		       ACE_PROLOGUE_BYTES);
		agg_len += ACE_PROLOGUE_BYTES;
	}

	if (agg_len > 0) {
		sha256(aggregate, agg_len, ctx->baseline_digest);
		ctx->baseline_crc32 = crc32_le(~0U, aggregate, agg_len);
	} else {
		sha256((const u8 *)AURORA_ACE_VERSION,
		       sizeof(AURORA_ACE_VERSION) - 1U, ctx->baseline_digest);
		ctx->baseline_crc32 = 0;
	}

	ctx->baseline_sealed = true;
	ace_record_event(ACE_EVT_PROLOGUE_SEALED, "el1-text",
			 "SHA-256 + CRC32 baseline sealed");
}

void ace_prologue_verify_now(struct aurora_ace_ctx *ctx)
{
	u8 live[ACE_PROLOGUE_BYTES];
	u32 i;

	if (!ctx || !ctx->baseline_sealed)
		return;

	for (i = 0; i < ctx->slot_count; i++) {
		struct ace_prologue_slot *slot = &ctx->slots[i];

		if (!slot->readable)
			continue;

		if (copy_from_kernel_nofault(live, slot->addr,
					     ACE_PROLOGUE_BYTES) != 0)
			continue;

		if (memcmp(live, slot->baseline, ACE_PROLOGUE_BYTES) != 0) {
			const char *kind = ace_is_arm64_trampoline(live) ?
					   "trampoline-patch" : "text-drift";

			atomic64_inc(&ctx->prologue_drifts);
			ace_record_event(ACE_EVT_PROLOGUE_DRIFT, slot->name,
					 kind);
			pr_warn_ratelimited("prologue integrity drift on %s (%s)\n",
					    slot->name, kind);
		}
	}

	ace_mod_audit_check_self_visible(ctx);
	atomic64_inc(&ctx->verify_passes);
}

static void ace_verify_work_fn(struct work_struct *work)
{
	struct aurora_ace_ctx *ctx = container_of(to_delayed_work(work),
						  struct aurora_ace_ctx,
						  verify_work);

	if (atomic_read(&ctx->pm_suspended) || atomic_read(&ctx->rebooting))
		return;

	ace_prologue_verify_now(ctx);

	if (!atomic_read(&ctx->pm_suspended) && !atomic_read(&ctx->rebooting))
		queue_delayed_work(system_power_efficient_wq, &ctx->verify_work,
				   msecs_to_jiffies(ACE_VERIFY_INTERVAL_MS));
}

void ace_prologue_pause(struct aurora_ace_ctx *ctx)
{
	cancel_delayed_work_sync(&ctx->verify_work);
}

void ace_prologue_resume(struct aurora_ace_ctx *ctx)
{
	if (!ctx->baseline_sealed || atomic_read(&ctx->rebooting))
		return;

	queue_delayed_work(system_power_efficient_wq, &ctx->verify_work,
			   msecs_to_jiffies(ACE_VERIFY_INTERVAL_MS));
}

int ace_prologue_init(struct aurora_ace_ctx *ctx)
{
	ace_seal_baseline(ctx);
	INIT_DEFERRABLE_WORK(&ctx->verify_work, ace_verify_work_fn);
	ace_prologue_resume(ctx);
	return 0;
}

void ace_prologue_exit(struct aurora_ace_ctx *ctx)
{
	cancel_delayed_work_sync(&ctx->verify_work);
}
