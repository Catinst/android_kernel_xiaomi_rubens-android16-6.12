// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/build_bug.h>

#include "mdw_ioctl.h"
#include "mdw_cmn.h"
#include "mdw_cmd.h"

long mdw_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	int ret = 0;
	unsigned int usize = 0, nr = _IOC_NR(cmd);
	void *kdata = NULL;
	struct mdw_fpriv *mpriv = filp->private_data;

	BUILD_BUG_ON(APU_MDW_IOCTL_HANDSHAKE != 0xc0284120U);
	BUILD_BUG_ON(APU_MDW_IOCTL_MEM != 0xc0284121U);
	BUILD_BUG_ON(APU_MDW_IOCTL_CMD != 0xc0604122U);
	BUILD_BUG_ON(APU_MDW_IOCTL_UTIL != 0xc0204123U);
	BUILD_BUG_ON(sizeof(struct mdw_subcmd_exec_info) != 32);
	BUILD_BUG_ON(sizeof(struct mdw_cmd_exec_info) != 32);

	/* check nr before any actions */
	if (nr < APU_MDW_IOCTL_START || nr > APU_MDW_IOCTL_END) {
		mdw_drv_debug("not support nr(%u)\n", nr);
		return -ENOTTY;
	}

	/* allocate for user data */
	usize = _IOC_SIZE(cmd);
	/* check kzalloc return */
	kdata = kzalloc(usize, GFP_KERNEL);
	if (unlikely(ZERO_OR_NULL_PTR(kdata)))
		return -ENOMEM;
	/* copy from user data */
	if (cmd & IOC_IN) {
		if (copy_from_user(kdata, (void __user *)arg, usize)) {
			ret = -EFAULT;
			goto out;
		}
	}

	switch (cmd) {
	case APU_MDW_IOCTL_HANDSHAKE:
		ret = mdw_hs_ioctl(mpriv, kdata);
		break;
	case APU_MDW_IOCTL_MEM:
		ret = mdw_mem_ioctl(mpriv, kdata);
		break;
	case APU_MDW_IOCTL_MEM_13T: {
		union mdw_mem_args_13t *a13 = (union mdw_mem_args_13t *)kdata;
		union mdw_mem_args ax;

		BUILD_BUG_ON(sizeof(union mdw_mem_args_13t) != 0x30);
		BUILD_BUG_ON(APU_MDW_IOCTL_MEM_13T != 0xc0304121U);

		if (a13->in.op == MDW_MEM_IOCTL_FREE) {
			memset(a13, 0, sizeof(*a13));
			ret = 0;
			break;
		}
		memset(&ax, 0, sizeof(ax));
		ax.in.op = a13->in.op;
		ax.in.flags = a13->in.flags;
		switch (a13->in.op) {
		case MDW_MEM_IOCTL_ALLOC:
			ax.in.alloc.type = a13->in.alloc.type;
			ax.in.alloc.size = (uint32_t)a13->in.alloc.size;
			ax.in.alloc.align = (uint32_t)a13->in.alloc.align;
			ax.in.alloc.flags = a13->in.alloc.flags;
			break;
		case MDW_MEM_IOCTL_MAP:
			ax.in.map.handle = a13->in.map.handle;
			ax.in.map.size = (uint32_t)a13->in.map.size;
			break;
		case MDW_MEM_IOCTL_UNMAP:
			ax.in.unmap.handle = a13->in.unmap.handle;
			break;
		default:
			break;
		}
		ret = mdw_mem_ioctl(mpriv, &ax);
		memset(a13, 0, sizeof(*a13));
		if (!ret)
			a13->out = ax.out;
		break;
	}
	case APU_MDW_IOCTL_CMD:
		ret = mdw_cmd_ioctl(mpriv, kdata);
		break;
	case APU_MDW_IOCTL_CMD_13T:
		BUILD_BUG_ON(sizeof(struct mdw_subcmd_info_13t) != 0x60);
		BUILD_BUG_ON(sizeof(union mdw_cmd_args_13t) != 0xf0);
		BUILD_BUG_ON(APU_MDW_IOCTL_CMD_13T != 0xc0f04122U);
		ret = mdw_cmd_ioctl_13t(mpriv, kdata);
		break;
	case APU_MDW_IOCTL_UTIL:
		ret = mdw_util_ioctl(mpriv, kdata);
		break;
	default:
		ret = -EFAULT;
		goto out;
	}

	/* copy to user data */
	if (cmd & IOC_OUT) {
		if (copy_to_user((void __user *)arg, kdata, usize)) {
			ret = -EFAULT;
			goto out;
		}
	}

out:
	kfree(kdata);

	return ret;
}
