// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/kobject.h>
#include <linux/of.h>
#include <linux/sysfs.h>

/* Loaded after FPSGO v3. Keep its parameter callbacks and access modes. */
static bool linked;
static int __init rubens_fpsgo_init(void)
{
	struct kobject *self = &THIS_MODULE->mkobj.kobj;
	struct kobject *target;
	int ret;

	if (!of_machine_is_compatible("mediatek,MT6895") || !self->kset)
		return 0;
	target = kset_find_obj(self->kset, "mtk_fpsgo_v3");
	if (!target) {
		pr_warn("rubens: FPSGO v3 unavailable, skipping alias\n");
		return 0;
	}
	ret = sysfs_create_link_nowarn(self->parent, target, "mtk_fpsgo");
	kobject_put(target);
	linked = !ret;
	if (ret)
		pr_warn("rubens: FPSGO alias skipped (%d)\n", ret);
	return 0;
}

static void __exit rubens_fpsgo_exit(void)
{
	if (linked)
		sysfs_remove_link(THIS_MODULE->mkobj.kobj.parent, "mtk_fpsgo");
}
module_init(rubens_fpsgo_init);
module_exit(rubens_fpsgo_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("rubens legacy FPSGO sysfs path");
