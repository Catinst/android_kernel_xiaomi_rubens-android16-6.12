// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2020 MediaTek Inc.
 */
#include <linux/module.h>
#include <linux/device.h>
#include <linux/of_device.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/devfreq.h>
#include <linux/pm_opp.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/arm-smccc.h>
#include <linux/soc/mediatek/mtk_dvfsrc.h>
#include <linux/soc/mediatek/mtk_sip_svc_vendor.h>
#include <mt-plat/dvfsrc-exp.h>

/* Query available frequencies. */
#define DVFSRC_DDR_DVFS_GET_FREQ_INFO	0x5

#define MAX_FREQ_COUNT 12

struct dvfsrc_devfreq {
	struct devfreq_dev_profile profile;
	struct devfreq *devfreq;
	struct device *ctrl_dev;
	int freq_count;
	unsigned long freq_table[MAX_FREQ_COUNT];
	int saved_level;
	int last_level;
};

static void dvfsrc_set_freq_level(struct dvfsrc_devfreq *dvfsrc,
				  u32 level)
{
	mtk_dvfsrc_send_request(dvfsrc->ctrl_dev,
		MTK_DVFSRC_CMD_DRAM_REQUEST,
		level);
}

/* Read the AP request independently of the aggregate DRAM rate. */
static int dvfsrc_request_level(struct dvfsrc_devfreq *dvfsrc)
{
	int val, ret;

	ret = mtk_dvfsrc_query_info(dvfsrc->ctrl_dev,
		MTK_DVFSRC_CMD_DRAM_LEVEL_QUERY, &val);
	if (ret)
		return ret;
	if (val < 0 || val >= dvfsrc->freq_count)
		return -ERANGE;

	return val;
}

static u32 dvfsrc_find_freq_level(struct dvfsrc_devfreq *dvfsrc,
				  unsigned long rate)
{
	u32 index;

	for (index = 0; index < dvfsrc->freq_count - 1; index++) {
		if (dvfsrc->freq_table[index] >= rate)
			break;
	}

	return index;
}

static int dvfsrc_devfreq_target(struct device *dev, unsigned long *freq,
				 u32 flags)
{
	struct dvfsrc_devfreq *dvfsrc = dev_get_drvdata(dev);
	struct dev_pm_opp *new_opp;
	unsigned long new_freq;
	u32 level;
	int requested;

	new_opp = devfreq_recommended_opp(dev, freq, flags);
	if (IS_ERR(new_opp)) {
		dev_err(dev, "failed to get recommended opp: %ld\n", PTR_ERR(new_opp));
		return PTR_ERR(new_opp);
	}
	new_freq = dev_pm_opp_get_freq(new_opp);
	dev_pm_opp_put(new_opp);

	level = dvfsrc_find_freq_level(dvfsrc, new_freq);
	if (dvfsrc->freq_table[level] != new_freq)
		return -EINVAL;
	requested = dvfsrc_request_level(dvfsrc);
	if (requested < 0)
		return requested;
	if (dvfsrc->freq_table[requested] != new_freq) {
		dvfsrc_set_freq_level(dvfsrc, level);
		dvfsrc->last_level = level;
		if (dvfsrc_request_level(dvfsrc) != level)
			return -EIO;
	}
	*freq = new_freq;

	return 0;
}

static int dvfsrc_devfreq_get_cur_freq(struct device *dev, unsigned long *freq)
{
	int khz = mtk_dvfsrc_query_opp_info(MTK_DVFSRC_CURR_DRAM_KHZ);

	*freq = khz > 0 ? (unsigned long)khz * 1000 : 0;
	return *freq ? 0 : -EAGAIN;
}

static int dvfsrc_devfreq_get_dev_status(struct device *dev, struct devfreq_dev_status *stat)
{
	stat->busy_time = 0;
	stat->total_time = 0;
	return dvfsrc_devfreq_get_cur_freq(dev, &stat->current_frequency);
}

static int dvfsrc_init_freq_info(struct device *dev)
{
	struct dvfsrc_devfreq *dvfsrc = dev_get_drvdata(dev);
	struct arm_smccc_res res;
	int index, err;
	unsigned long rate;

	dvfsrc->freq_count = mtk_dvfsrc_query_opp_info(MTK_DVFSRC_NUM_DRAM_OPP);
	if (!dvfsrc->freq_count)
		return -EPROBE_DEFER;
	if (dvfsrc->freq_count < 2 || dvfsrc->freq_count > MAX_FREQ_COUNT)
		return -EINVAL;

	for (index = 0; index < dvfsrc->freq_count; ++index) {
		arm_smccc_smc(MTK_SIP_VCOREFS_CONTROL,
				DVFSRC_DDR_DVFS_GET_FREQ_INFO,
				index, 0, 0, 0, 0, 0, &res);
		if (res.a0 || !res.a1 || res.a1 > 6400000UL)
			return -EINVAL;
		rate = res.a1 * 1000UL;
		/* Preserve firmware indices, register repeated speeds only once. */
		dvfsrc->freq_table[index] = rate;
		if (index && rate < dvfsrc->freq_table[index - 1])
			return -EINVAL;
		if (index && rate == dvfsrc->freq_table[index - 1])
			continue;

		err = dev_pm_opp_add(dev, rate, 0);
		if (err) {
			dev_err(dev, "failed to add opp: %d\n", err);
			return err;
		}
	}

	return dvfsrc->freq_table[0] == dvfsrc->freq_table[index - 1] ? -EINVAL : 0;
}

static int dvfsrc_devfreq_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct dvfsrc_devfreq *dvfsrc;
	struct device_node *np;
	struct platform_device *helper;
	struct device_link *link;
	const char *gov = DEVFREQ_GOV_USERSPACE;
	int ret;

	if (!of_machine_is_compatible("mediatek,MT6895") || !dev->parent)
		return -ENODEV;
	if (!dev_get_drvdata(dev->parent))
		return -EPROBE_DEFER;

	/* The helper owns the live-frequency callback. Unbind us before it. */
	np = of_get_child_by_name(dev->parent->of_node, "dvfsrc-helper");
	if (!np)
		return -ENODEV;
	helper = of_find_device_by_node(np);
	of_node_put(np);
	if (!helper)
		return -EPROBE_DEFER;
	if (!device_trylock(&helper->dev)) {
		put_device(&helper->dev);
		return -EPROBE_DEFER;
	}
	link = device_link_add(dev, &helper->dev, DL_FLAG_AUTOREMOVE_CONSUMER);
	ret = !link ? -EINVAL : !device_is_bound(&helper->dev) ? -EPROBE_DEFER : 0;
	device_unlock(&helper->dev);
	put_device(&helper->dev);
	if (ret)
		return ret;

	dvfsrc = devm_kzalloc(dev, sizeof(*dvfsrc), GFP_KERNEL);
	if (!dvfsrc)
		return -ENOMEM;

	platform_set_drvdata(pdev, dvfsrc);
	ret = dvfsrc_init_freq_info(dev);
	if (ret) {
		dev_err(dev, "failed to init dram freq info: %d\n", ret);
		goto err_free_opp;
	}
	dvfsrc->ctrl_dev = dev->parent;
	dvfsrc->profile.target = dvfsrc_devfreq_target;
	dvfsrc->profile.get_cur_freq = dvfsrc_devfreq_get_cur_freq;
	dvfsrc->profile.get_dev_status = dvfsrc_devfreq_get_dev_status;
	dvfsrc->saved_level = dvfsrc_request_level(dvfsrc);
	if (dvfsrc->saved_level < 0) {
		ret = dvfsrc->saved_level;
		goto err_free_opp;
	}
	dvfsrc->last_level = -1;
	dvfsrc->profile.initial_freq = dvfsrc->freq_table[dvfsrc->saved_level];
	dvfsrc->devfreq = devfreq_add_device(dev,
		&dvfsrc->profile, gov, NULL);

	if (IS_ERR(dvfsrc->devfreq)) {
		ret = PTR_ERR(dvfsrc->devfreq);
		dev_err(dev, "failed to add devfreq device: %d\n", ret);
		goto err_free_opp;
	}
	return 0;

err_free_opp:
	dev_pm_opp_remove_all_dynamic(dev);

	return ret;
}

static void dvfsrc_devfreq_remove(struct platform_device *pdev)
{
	struct dvfsrc_devfreq *dvfsrc = platform_get_drvdata(pdev);

	devfreq_remove_device(dvfsrc->devfreq);
	/* Release only the AP request we last wrote, not a newer external vote. */
	if (dvfsrc->last_level >= 0 &&
	    dvfsrc_request_level(dvfsrc) == dvfsrc->last_level)
		dvfsrc_set_freq_level(dvfsrc, dvfsrc->saved_level);
	dev_pm_opp_remove_all_dynamic(&pdev->dev);
}

static struct platform_driver dvfsrc_devfreq_platdrv = {
	.probe	= dvfsrc_devfreq_probe,
	.remove = dvfsrc_devfreq_remove,
	.driver = {
		.name	= "mtk-dvfsrc-devfreq",
	},
};
module_platform_driver(dvfsrc_devfreq_platdrv);
MODULE_DESCRIPTION("MTK DVFSRC devfreq driver");
MODULE_AUTHOR("Arvin wang <arvin.wang@mediatek.com>");
MODULE_LICENSE("GPL v2");
