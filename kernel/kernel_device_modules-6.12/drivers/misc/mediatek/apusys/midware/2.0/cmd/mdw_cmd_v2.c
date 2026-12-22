// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/sync_file.h>
#include <linux/sched/clock.h>

#include "mdw_trace.h"
#include "mdw_cmn.h"
#include "mdw_cmd.h"
#include "mdw_mem.h"
#include "mdw_mem_pool.h"
#include "rv/mdw_rv_tag.h"

static int mdw_cmd_run(struct mdw_fpriv *mpriv, struct mdw_cmd *c)
{
	struct mdw_device *mdev = mpriv->mdev;
	int ret = 0;

	mdw_cmd_show(c, mdw_cmd_debug);
	mutex_lock(&c->mtx);

	c->start_ts = sched_clock();
	ret = mdev->plat_funcs->run_cmd(mpriv, c);
	if (ret) {
		mdw_drv_err("s(0x%llx) run cmd(0x%llx) fail(%d)\n",
			(uint64_t) c->mpriv, c->kid, ret);

		dma_fence_set_error(&c->fence->base_fence, ret);
	} else {
		mdw_flw_debug("s(0x%llx) cmd(0x%llx) run\n",
			(uint64_t)c->mpriv, c->kid);
	}

	mutex_unlock(&c->mtx);

	return ret;
}

static void mdw_cmd_delete_v2(struct mdw_cmd *c)
{
	struct mdw_fpriv *mpriv = c->mpriv;
	struct dma_fence *f = &c->fence->base_fence;

	mdw_cmd_show(c, mdw_drv_debug);

	mutex_lock(&mpriv->mtx);
	mdw_cmd_unvoke_map(c);
	mdw_cmd_cmdbuf_out(mpriv, c);
	mdw_cmd_delete_infos(c->mpriv, c);
	list_del(&c->u_item);
	mpriv->mdev->plat_funcs->release_cmd(mpriv);
	mutex_unlock(&mpriv->mtx);
	mdw_mem_put(c->mpriv, c->exec_infos);
	dma_fence_signal(f);
	kfree(c->adj_matrix);
	kfree(c->ksubcmds);
	kfree(c->subcmds);
	dma_fence_put(f);
	kfree(c);

	mpriv->put(mpriv);
}

static int mdw_cmd_complete(struct mdw_cmd *c, int ret)
{
	mutex_lock(&c->mtx);

	c->end_ts = sched_clock();
	c->einfos->c.total_us = (c->end_ts - c->start_ts) / 1000;
	mdw_flw_debug("s(0x%llx) c(%s/0x%llx/0x%llx/0x%llx) ret(%d) sc_rets(0x%llx) complete, pid(%d/%d)(%d)\n",
		(uint64_t)c->mpriv, c->comm, c->uid, c->kid, c->rvid,
		ret, c->einfos->c.sc_rets,
		c->pid, c->tgid, task_pid_nr(current));

	/* check subcmds return value */
	if (c->einfos->c.sc_rets) {
		if (!ret)
			ret = -EIO;

		mdw_cmd_check_rets(c, ret);
	} else if (ret == -EBUSY) {
		mdw_exception("AP/uP busy:%s:ret(%d/0x%llx)pid(%d/%d)\n",
			c->comm, ret, c->einfos->c.sc_rets, c->pid, c->tgid);
	}
	c->einfos->c.ret = ret;

	if (ret) {
		mdw_drv_err("s(0x%llx) c(%s/0x%llx/0x%llx/0x%llx) ret(%d/0x%llx) time(%llu) pid(%d/%d)\n",
			(uint64_t)c->mpriv, c->comm, c->uid, c->kid, c->rvid,
			ret, c->einfos->c.sc_rets,
			c->einfos->c.total_us, c->pid, c->tgid);
		dma_fence_set_error(&c->fence->base_fence, ret);
	} else {
		mdw_flw_debug("s(0x%llx) c(%s/0x%llx/0x%llx/0x%llx) ret(%d/0x%llx) time(%llu) pid(%d/%d)\n",
			(uint64_t)c->mpriv, c->comm, c->uid, c->kid, c->rvid,
			ret, c->einfos->c.sc_rets,
			c->einfos->c.total_us, c->pid, c->tgid);
	}

	if (c->is_13t && c->einfos && c->num_subcmds) {
		uint32_t i;

		for (i = c->num_subcmds; i > 0; i--) {
			uint32_t idx = i - 1;
			struct mdw_subcmd_exec_info tmp =
				((struct mdw_subcmd_exec_info *)&c->einfos->sc)[idx];
			uint8_t *dst = (uint8_t *)&c->einfos->sc +
				idx * MDW_SUBCMD_EXEC_INFO_13T_SIZE;

			memset(dst, 0, MDW_SUBCMD_EXEC_INFO_13T_SIZE);
			memcpy(dst, &tmp, sizeof(tmp));
		}
	}

	mutex_unlock(&c->mtx);
	mdw_cmd_delete_v2(c);

	return 0;
}

static void mdw_cmd_trigger_func(struct work_struct *wk)
{
	struct mdw_cmd *c =
		container_of(wk, struct mdw_cmd, t_wk);

	if (c->wait_fence) {
		dma_fence_wait(c->wait_fence, false);
		dma_fence_put(c->wait_fence);
	}

	mdw_flw_debug("s(0x%llx) c(0x%llx) wait fence done, start run\n",
		(uint64_t)c->mpriv, c->kid);
	mdw_cmd_run(c->mpriv, c);
}

static struct mdw_cmd *mdw_cmd_create_common(struct mdw_fpriv *mpriv,
	union mdw_cmd_args *args, bool is_13t)
{
	struct mdw_cmd_in *in = (struct mdw_cmd_in *)args;
	struct mdw_cmd *c = NULL;

	mdw_trace_begin("apumdw:cmd_create|s:0x%llx", (uint64_t)mpriv);

	mutex_lock(&mpriv->mtx);
	/* check num subcmds maximum */
	if (in->exec.num_subcmds > MDW_SUBCMD_MAX) {
		mdw_drv_err("too much subcmds(%u)\n", in->exec.num_subcmds);
		goto out;
	}

	/* alloc mdw cmd */
	c = kzalloc(sizeof(*c), GFP_KERNEL);
	if (!c)
		goto out;

	mutex_init(&c->mtx);
	INIT_LIST_HEAD(&c->map_invokes);
	c->mpriv = mpriv;
	c->is_13t = is_13t;

	/* setup cmd info */
	c->pid = task_pid_nr(current);
	c->tgid = current->tgid;
	c->kid = (uint64_t)c;
	c->uid = in->exec.uid;
	//c->usr_id = in->exec.usr_id;
	get_task_comm(c->comm, current);
	c->priority = in->exec.priority;
	c->hardlimit = in->exec.hardlimit;
	c->softlimit = in->exec.softlimit;
	c->power_save = in->exec.power_save;
	c->power_plcy = in->exec.power_plcy;
	c->power_dtime = in->exec.power_dtime;
	c->app_type = in->exec.app_type;
	c->num_subcmds = in->exec.num_subcmds;
	c->exec_infos = mdw_mem_get(mpriv, in->exec.exec_infos);
	if (!c->exec_infos) {
		mdw_drv_err("get exec info fail\n");
		goto free_cmd;
	}

	/* check input params */
	if (mdw_cmd_sanity_check(c)) {
		mdw_drv_err("cmd sanity check fail\n");
		goto put_execinfos;
	}

	/* subcmds/ksubcmds */
	c->subcmds = kzalloc(c->num_subcmds * sizeof(*c->subcmds), GFP_KERNEL);
	if (!c->subcmds)
		goto put_execinfos;
	if (is_13t) {
		struct mdw_subcmd_info_13t *sc13t;
		uint32_t i;

		sc13t = kcalloc(c->num_subcmds, sizeof(*sc13t), GFP_KERNEL);
		if (!sc13t)
			goto free_subcmds;
		if (copy_from_user(sc13t, (void __user *)in->exec.subcmd_infos,
			c->num_subcmds * sizeof(*sc13t))) {
			kfree(sc13t);
			mdw_drv_err("copy 13t subcmds fail\n");
			goto free_subcmds;
		}
		for (i = 0; i < c->num_subcmds; i++) {
			c->subcmds[i].type = sc13t[i].type;
			c->subcmds[i].suggest_time = sc13t[i].suggest_time;
			c->subcmds[i].vlm_usage = sc13t[i].vlm_usage;
			c->subcmds[i].vlm_ctx_id = sc13t[i].vlm_ctx_id;
			c->subcmds[i].vlm_force = sc13t[i].vlm_force;
			c->subcmds[i].boost = sc13t[i].boost;
			c->subcmds[i].turbo_boost = sc13t[i].turbo_boost;
			c->subcmds[i].min_boost = sc13t[i].min_boost;
			c->subcmds[i].max_boost = sc13t[i].max_boost;
			c->subcmds[i].hse_en = sc13t[i].hse_en;
			c->subcmds[i].pack_id = sc13t[i].pack_id;
			c->subcmds[i].driver_time = sc13t[i].driver_time;
			c->subcmds[i].ip_time = sc13t[i].ip_time;
			c->subcmds[i].bw = sc13t[i].bw;
			c->subcmds[i].num_cmdbufs = sc13t[i].num_cmdbufs;
			c->subcmds[i].cmdbufs = sc13t[i].cmdbufs;
		}
		kfree(sc13t);
	} else {
		if (copy_from_user(c->subcmds, (void __user *)in->exec.subcmd_infos,
			c->num_subcmds * sizeof(*c->subcmds))) {
			mdw_drv_err("copy subcmds fail\n");
			goto free_subcmds;
		}
	}
	if (mdw_cmd_sc_sanity_check(c)) {
		mdw_drv_err("sc sanity check fail\n");
		goto free_subcmds;
	}

	c->ksubcmds = kzalloc(c->num_subcmds * sizeof(*c->ksubcmds),
		GFP_KERNEL);
	if (!c->ksubcmds)
		goto free_subcmds;

	/* adj matrix */
	c->adj_matrix = kzalloc(c->num_subcmds *
		c->num_subcmds * sizeof(uint8_t), GFP_KERNEL);
	if (!c->adj_matrix)
		goto free_ksubcmds;
	if (copy_from_user(c->adj_matrix, (void __user *)in->exec.adj_matrix,
		(c->num_subcmds * c->num_subcmds * sizeof(uint8_t)))) {
		mdw_drv_err("copy adj matrix fail\n");
		goto free_adj;
	}
	if (g_mdw_klog & MDW_DBG_CMD) {
		print_hex_dump(KERN_INFO, "[apusys] adj matrix: ",
			DUMP_PREFIX_OFFSET, 16, 1, c->adj_matrix,
			c->num_subcmds * c->num_subcmds, 0);
	}
	if (mdw_cmd_adj_check(c))
		goto free_adj;

	/* create infos */
	if (mdw_cmd_create_infos(mpriv, c)) {
		mdw_drv_err("create cmd info fail\n");
		goto free_adj;
	}

	c->mpriv->get(c->mpriv);
	c->complete = mdw_cmd_complete;
	INIT_WORK(&c->t_wk, &mdw_cmd_trigger_func);
	list_add_tail(&c->u_item, &mpriv->cmds_list);
	mdw_cmd_show(c, mdw_drv_debug);

	goto out;

free_adj:
	kfree(c->adj_matrix);
free_ksubcmds:
	kfree(c->ksubcmds);
free_subcmds:
	kfree(c->subcmds);
put_execinfos:
	mdw_mem_put(mpriv, c->exec_infos);
free_cmd:
	kfree(c);
	c = NULL;
out:
	mutex_unlock(&mpriv->mtx);
	mdw_trace_end();
	return c;
}

static int mdw_cmd_ioctl_run_common(struct mdw_fpriv *mpriv,
	union mdw_cmd_args *args, bool is_13t, uint64_t *out_kid)
{
	struct mdw_cmd_in *in = (struct mdw_cmd_in *)args;
	struct mdw_cmd *c = NULL;
	struct sync_file *sync_file = NULL;
	int ret = 0, fd = 0, wait_fd = 0;
	uint64_t kid = 0;

	/* get wait fd */
	wait_fd = in->exec.fence;

	c = mdw_cmd_create_common(mpriv, args, is_13t);
	if (!c) {
		mdw_drv_err("create cmd fail\n");
		ret = -EINVAL;
		goto out;
	}
	kid = c->kid;
	memset(args, 0, sizeof(*args));

	/* get sync_file fd */
	fd = get_unused_fd_flags(O_CLOEXEC);
	if (fd < 0) {
		mdw_drv_err("get unused fd fail\n");
		ret = -EINVAL;
		goto delete_cmd;
	}

	/* init fence */
	if (mdw_fence_init(c, fd)) {
		mdw_drv_err("cmd init fence fail\n");
		goto put_file;
	}

	sync_file = sync_file_create(&c->fence->base_fence);
	if (!sync_file) {
		mdw_drv_err("create sync file fail\n");
		ret = -ENOMEM;
		goto put_file;
	}

	/* check wait fence from other module */
	mdw_flw_debug("s(0x%llx)c(0x%llx) wait fence(%d)\n",
			(uint64_t)c->mpriv, c->kid, wait_fd);
	c->wait_fence = sync_file_get_fence(wait_fd);
	if (!c->wait_fence) {
		mdw_flw_debug("s(0x%llx)c(0x%llx) no wait fence, trigger directly\n",
			(uint64_t)c->mpriv, c->kid);
		ret = mdw_cmd_run(mpriv, c);
	} else {
		/* wait fence from wq */
		schedule_work(&c->t_wk);
	}

	if (ret)
		goto put_file;

	/* assign fd */
	fd_install(fd, sync_file->file);
	args->out.exec.fence = fd;
	if (out_kid)
		*out_kid = kid;
	mdw_flw_debug("async fd(%d)\n", fd);
	goto out;

put_file:
	put_unused_fd(fd);
delete_cmd:
	mdw_cmd_delete_v2(c);
out:
	return ret;
}
int mdw_cmd_ioctl_v2(struct mdw_fpriv *mpriv, void *data)
{
	union mdw_cmd_args *args = (union mdw_cmd_args *)data;
	int ret = 0;

	mdw_flw_debug("s(0x%llx) op::%d\n", (uint64_t)mpriv, args->in.op);

	switch (args->in.op) {
	case MDW_CMD_IOCTL_RUN:
		ret = mdw_cmd_ioctl_run_common(mpriv, args, false, NULL);
		break;

	default:
		ret = -EINVAL;
		break;
	}
	mdw_flw_debug("done\n");

	return ret;
}

int mdw_cmd_ioctl_13t(struct mdw_fpriv *mpriv, void *data)
{
	union mdw_cmd_args_13t *a13 = (union mdw_cmd_args_13t *)data;
	union mdw_cmd_args ax;
	uint64_t kid = 0;
	int ret = 0;

	if (a13->in.op == MDW_CMD_IOCTL_DEL_13T) {
		memset(a13, 0, sizeof(*a13));
		return 0;
	}
	if (a13->in.op != MDW_CMD_IOCTL_RUN)
		return -EINVAL;

	memset(&ax, 0, sizeof(ax));
	ax.in.op = MDW_CMD_IOCTL_RUN;
	ax.in.exec.usr_id = a13->in.exec.uid;
	ax.in.exec.uid = a13->in.exec.uid;
	ax.in.exec.priority = a13->in.exec.priority;
	ax.in.exec.hardlimit = a13->in.exec.hardlimit;
	ax.in.exec.softlimit = a13->in.exec.softlimit;
	ax.in.exec.power_save = a13->in.exec.power_save;
	ax.in.exec.power_plcy = a13->in.exec.power_plcy;
	ax.in.exec.power_dtime = a13->in.exec.power_dtime;
	ax.in.exec.app_type = a13->in.exec.app_type;
	ax.in.exec.flags = a13->in.exec.flags;
	ax.in.exec.num_subcmds = a13->in.exec.num_subcmds;
	ax.in.exec.subcmd_infos = a13->in.exec.subcmd_infos;
	ax.in.exec.adj_matrix = a13->in.exec.adj_matrix;
	ax.in.exec.fence = a13->in.exec.fence;
	ax.in.exec.exec_infos = a13->in.exec.exec_infos;

	ret = mdw_cmd_ioctl_run_common(mpriv, &ax, true, &kid);
	memset(a13, 0, sizeof(*a13));
	if (!ret) {
		a13->out.exec.id = kid;
		a13->out.exec.fence = ax.out.exec.fence;
	}
	return ret;
}

void mdw_cmd_mpriv_release_without_stale(struct mdw_fpriv *mpriv)
{
	if (!atomic_read(&mpriv->active) &&
		list_empty_careful(&mpriv->cmds_list)) {
		mdw_flw_debug("s(0x%llx) release mem\n", (uint64_t)mpriv);
		mdw_mem_mpriv_release(mpriv);
	}
}
