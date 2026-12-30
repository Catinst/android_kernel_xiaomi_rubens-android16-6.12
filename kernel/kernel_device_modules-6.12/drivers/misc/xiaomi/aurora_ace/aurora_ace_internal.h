/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Aurora-ACE (ACE-v1) EL1 Kernel Anti-Cheat & Integrity Subsystem
 *
 * Copyright (C) 2026 Aurora Kernel Project (Snownights)
 */

#ifndef _AURORA_ACE_INTERNAL_H
#define _AURORA_ACE_INTERNAL_H

#include <crypto/sha2.h>
#include <linux/atomic.h>
#include <linux/bits.h>
#include <linux/kobject.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/workqueue.h>

#define AURORA_ACE_VERSION		"ACE-v1.0.0"
#define AURORA_ACE_ABI_REV		1U
#define AURORA_ACE_TAG			"aurora_ace"

#define ACE_POLICY_MOD_AUDIT		BIT(0)
#define ACE_POLICY_PROLOGUE_VERIFY	BIT(1)
#define ACE_POLICY_IMMUTABLE_LOCK	BIT(2)
#define ACE_POLICY_PM_SUSPEND_GUARD	BIT(3)
#define ACE_POLICY_REBOOT_GUARD		BIT(4)

#define ACE_PROLOGUE_BYTES		32U
#define ACE_PROLOGUE_SLOTS		8U
#define ACE_VERIFY_INTERVAL_MS		120000U

#define ACE_EVENT_RING_SIZE		32U
#define ACE_TARGET_NAME_LEN		40U
#define ACE_DETAIL_STR_LEN		64U

enum ace_event_type {
	ACE_EVT_BOOT_ARMED = 0,
	ACE_EVT_MOD_LOAD,
	ACE_EVT_MOD_UNLOAD,
	ACE_EVT_SUSPICIOUS_MOD,
	ACE_EVT_PROLOGUE_SEALED,
	ACE_EVT_PROLOGUE_DRIFT,
	ACE_EVT_SELF_HIDDEN,
	ACE_EVT_PM_SUSPEND,
	ACE_EVT_PM_RESUME,
	ACE_EVT_REBOOT_DISARM,
};

struct ace_audit_event {
	u64 ts_ns;
	enum ace_event_type type;
	char target[ACE_TARGET_NAME_LEN];
	char detail[ACE_DETAIL_STR_LEN];
};

struct ace_prologue_slot {
	const char *name;
	const void *addr;
	u8 baseline[ACE_PROLOGUE_BYTES];
	u32 crc32;
	bool readable;
};

struct aurora_ace_ctx {
	u64 boot_armed_ns;
	u32 policy_mask;
	bool immutable_locked;
	bool baseline_sealed;

	atomic_t pm_suspended;
	atomic_t rebooting;
	atomic_t self_visible;

	atomic64_t mod_load_events;
	atomic64_t mod_unload_events;
	atomic64_t mod_flagged_events;
	atomic64_t verify_passes;
	atomic64_t prologue_drifts;

	u8 baseline_digest[SHA256_DIGEST_SIZE];
	u32 baseline_crc32;
	u32 slot_count;
	struct ace_prologue_slot slots[ACE_PROLOGUE_SLOTS];
	struct delayed_work verify_work;

	spinlock_t ring_lock;
	u32 ring_head;
	u32 ring_count;
	struct ace_audit_event ring[ACE_EVENT_RING_SIZE];

	struct kobject *sysfs_kobj;
};

struct aurora_ace_ctx *ace_core_get_ctx(void);
void ace_record_event(enum ace_event_type type, const char *target,
		      const char *detail);
const char *ace_event_type_str(enum ace_event_type type);

int ace_mod_audit_init(struct aurora_ace_ctx *ctx);
void ace_mod_audit_exit(struct aurora_ace_ctx *ctx);
bool ace_mod_audit_check_self_visible(struct aurora_ace_ctx *ctx);
const void *ace_mod_audit_entry_addr(void);

int ace_prologue_init(struct aurora_ace_ctx *ctx);
void ace_prologue_exit(struct aurora_ace_ctx *ctx);
void ace_prologue_verify_now(struct aurora_ace_ctx *ctx);
void ace_prologue_pause(struct aurora_ace_ctx *ctx);
void ace_prologue_resume(struct aurora_ace_ctx *ctx);

int ace_sysfs_init(struct aurora_ace_ctx *ctx);
void ace_sysfs_exit(struct aurora_ace_ctx *ctx);

#endif /* _AURORA_ACE_INTERNAL_H */
