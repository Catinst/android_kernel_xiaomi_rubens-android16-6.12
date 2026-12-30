// SPDX-License-Identifier: GPL-2.0-only
/*
 * Aurora-ACE (ACE-v1) Runtime Module & Symbol-Profile Auditor
 *
 * Monitors LKM lifecycle transitions via standard kernel module_notifier
 * (O(1) event-driven path with zero runtime overhead during steady state)
 * and verifies sysfs module-kset visibility against hidden/unlinked LKMs.
 */

#define pr_fmt(fmt) AURORA_ACE_TAG ": " fmt

#include <linux/atomic.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/notifier.h>
#include <linux/ratelimit.h>
#include <linux/string.h>

#include "aurora_ace_internal.h"

/* Known benign platform / GKI / KSU prefixes exempted from heuristic flags */
static const char * const ace_allow_prefixes[] = {
	"mtk",
	"mt6895",
	"mt63",
	"ccci",
	"conn",
	"wlan_",
	"wmt_",
	"bt_",
	"gps_",
	"mali_",
	"panel",
	"fts_",
	"xiaomi_",
	"millet_",
	"binder_",
	"rubens_",
	"aurora_",
	"kernelsu",
	"aw86",
	"tfa98",
	"sc8551",
	"bq2",
	"elliptic",
	"gf_spi",
	"fpc",
	"nxp_",
	"p73",
	"apusys",
	"apu_",
	"imgsensor",
	"camera_",
	"snd_",
};

/* Heuristic substrings associated with unauthorized physical-memory R/W LKMs */
static const char * const ace_suspect_patterns[] = {
	"memrw",
	"rwproc",
	"physmem",
	"phyread",
	"kread",
	"kwrite",
	"pagewalk",
	"va2pa",
	"v2p_",
	"dmabypass",
	"cheat",
	"aimbot",
	"esp_drv",
	"hide_mod",
	"unlinked",
};

static inline char ace_tolower(char c)
{
	if (c >= 'A' && c <= 'Z')
		return (char)(c + ('a' - 'A'));
	return c;
}

static bool ace_has_ci_substr(const char *haystack, const char *needle)
{
	size_t hlen, nlen, i, j;

	if (!haystack || !needle)
		return false;

	hlen = strlen(haystack);
	nlen = strlen(needle);
	if (nlen == 0 || nlen > hlen)
		return false;

	for (i = 0; i <= hlen - nlen; i++) {
		for (j = 0; j < nlen; j++) {
			if (ace_tolower(haystack[i + j]) !=
			    ace_tolower(needle[j]))
				break;
		}
		if (j == nlen)
			return true;
	}
	return false;
}

static bool ace_is_allowlisted(const char *name)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(ace_allow_prefixes); i++) {
		if (!strncasecmp(name, ace_allow_prefixes[i],
				 strlen(ace_allow_prefixes[i])))
			return true;
	}
	return false;
}

static const char *ace_match_suspect_profile(const char *name)
{
	size_t i;

	if (!name || !name[0] || ace_is_allowlisted(name))
		return NULL;

	for (i = 0; i < ARRAY_SIZE(ace_suspect_patterns); i++) {
		if (ace_has_ci_substr(name, ace_suspect_patterns[i]))
			return ace_suspect_patterns[i];
	}
	return NULL;
}

static int ace_mod_audit_notify(struct notifier_block *nb,
				unsigned long state, void *data)
{
	struct aurora_ace_ctx *ctx = ace_core_get_ctx();
	struct module *mod = data;
	const char *matched;

	if (!mod || !mod->name[0])
		return NOTIFY_DONE;

	switch (state) {
	case MODULE_STATE_COMING:
		atomic64_inc(&ctx->mod_load_events);
		matched = ace_match_suspect_profile(mod->name);
		if (matched) {
			atomic64_inc(&ctx->mod_flagged_events);
			ace_record_event(ACE_EVT_SUSPICIOUS_MOD, mod->name,
					 matched);
			pr_warn_ratelimited("audit flag: module '%s' matched profile '%s'\n",
					    mod->name, matched);
		} else {
			ace_record_event(ACE_EVT_MOD_LOAD, mod->name,
					 "coming");
		}
		break;
	case MODULE_STATE_GOING:
		atomic64_inc(&ctx->mod_unload_events);
		ace_record_event(ACE_EVT_MOD_UNLOAD, mod->name, "going");
		break;
	default:
		break;
	}

	return NOTIFY_DONE;
}

static struct notifier_block ace_mod_nb = {
	.notifier_call = ace_mod_audit_notify,
};

const void *ace_mod_audit_entry_addr(void)
{
	return (const void *)(unsigned long)ace_mod_audit_notify;
}

bool ace_mod_audit_check_self_visible(struct aurora_ace_ctx *ctx)
{
	struct kobject *self = &THIS_MODULE->mkobj.kobj;
	struct kobject *found;
	bool visible = true;

	if (!self->kset)
		return true;

	found = kset_find_obj(self->kset, THIS_MODULE->name);
	if (found) {
		kobject_put(found);
		atomic_set(&ctx->self_visible, 1);
	} else {
		visible = false;
		if (atomic_xchg(&ctx->self_visible, 0) != 0) {
			ace_record_event(ACE_EVT_SELF_HIDDEN, THIS_MODULE->name,
					 "kset entry missing");
			pr_warn_ratelimited("integrity warning: module kobject unlinked\n");
		}
	}

	return visible;
}

int ace_mod_audit_init(struct aurora_ace_ctx *ctx)
{
	int ret;

	ret = register_module_notifier(&ace_mod_nb);
	if (ret)
		return ret;

	ace_mod_audit_check_self_visible(ctx);
	return 0;
}

void ace_mod_audit_exit(struct aurora_ace_ctx *ctx)
{
	unregister_module_notifier(&ace_mod_nb);
}
