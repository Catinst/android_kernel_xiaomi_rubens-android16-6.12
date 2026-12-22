// SPDX-License-Identifier: GPL-2.0
/* MT6895, based on MediaTek's emi_legacy/emi_legacy_v2/emi-mpu-v2.c.
 * Keep the original exported interface and module order. No region or
 * access permission changes. Only status/IRQ latches are acknowledged.
 */
#include <linux/of_platform.h>
#include <linux/ratelimit.h>

static const u32 md1_cen_dump[] = { 0x1f0, 0x1f8, 0x1fc };
static const u32 md1_miu_dump[] = {
	0x1c0, 0x1c4, 0x1c8, 0x1cc, 0x1d0, 0x1d4, 0x1d8, 0x1dc, 0x1e4, 0x1e8,
	0x3c0, 0x3c4, 0x3c8, 0x3cc, 0x3d0, 0x3d4, 0x3d8, 0x3dc, 0x3e4, 0x3e8
};
static const u32 md1_cen_ack[] = {
	0x1f0, 0x80000000, 1, 0x160, 0xffffffff, 16, 0x200, 3, 16
};
static const u32 md1_hp_ack[] = { 0x1fc, 0x40000000, 1 };
static const u32 md1_kp_ack[] = { 0x20, 1, 1, 0x20, 0, 1 };
static const u32 md1_miu_ack[] = {
	0x1c0, 1, 1, 0x1c0, 0, 1, 0x3c0, 1, 1, 0x3c0, 0, 1
};
static const u32 md1_irq_spec[] = { 0, 234, 4, 0 };

struct rubens_v2 {
	struct emi_mpu mpu;
	void __iomem *cen[2], *kp[2], *miu[2];
	u32 emi[2][ARRAY_SIZE(md1_cen_dump)];
	u32 detail[2][ARRAY_SIZE(md1_miu_dump)];
	unsigned int events;
};

static bool md1_match(struct device_node *np, const char *name,
		      const u32 *expected, size_t n)
{
	u32 actual[ARRAY_SIZE(md1_miu_dump)];

	return n <= ARRAY_SIZE(actual) && of_property_count_u32_elems(np, name) == n &&
		!of_property_read_u32_array(np, name, actual, n) &&
		!memcmp(actual, expected, n * sizeof(*expected));
}
#define MD1_MATCH(node, prop, a) md1_match(node, prop, a, ARRAY_SIZE(a))

static int md1_map(struct device *dev, struct device_node *node,
		   void __iomem **map, u32 first, u32 second)
{
	struct resource res;
	int i;

	for (i = 0; i < 2; i++) {
		if (of_address_to_resource(node, i, &res) || resource_size(&res) != SZ_4K ||
		    res.start != (i ? second : first))
			return -EINVAL;
		/* These are shared resources owned by the EMI/MIU devices. */
		map[i] = devm_ioremap(dev, res.start, resource_size(&res));
		if (!map[i])
			return -ENOMEM;
	}
	return 0;
}

static void md1_ack(void __iomem *base, const u32 *seq, size_t n)
{
	unsigned int i, j;

	for (i = 0; i + 2 < n; i += 3)
		for (j = 0; j < seq[i + 2]; j++)
			writel(seq[i + 1], base + seq[i] + j * 4);
	mb();
}
#define MD1_ACK(base, a) md1_ack(base, a, ARRAY_SIZE(a))

/* Snapshot before acknowledging. IRQF_ONESHOT keeps the snapshot stable
 * until the threaded handler finishes calling the CCCI diagnostic hook. */
static irqreturn_t md1_irq(int irq, void *arg)
{
	struct rubens_v2 *v = container_of((struct emi_mpu *)arg, struct rubens_v2, mpu);
	unsigned int i, j;

	v->events = 0;
	for (i = 0; i < 2; i++) {
		for (j = 0; j < ARRAY_SIZE(md1_cen_dump); j++)
			v->emi[i][j] = readl(v->cen[i] + md1_cen_dump[j]);
		if (!(v->emi[i][0] | v->emi[i][1] | v->emi[i][2]))
			continue;
		v->events |= BIT(i);
		if (v->emi[i][2] & 0x600000)
			for (j = 0; j < ARRAY_SIZE(md1_miu_dump); j++)
				v->detail[i][j] = readl(v->miu[i] + md1_miu_dump[j]);
		MD1_ACK(v->cen[i], md1_cen_ack);
		MD1_ACK(v->cen[i], md1_hp_ack);
		MD1_ACK(v->kp[i], md1_kp_ack);
		MD1_ACK(v->miu[i], md1_miu_ack);
	}
	return v->events ? IRQ_WAKE_THREAD : IRQ_NONE;
}

static irqreturn_t md1_report(int irq, void *arg)
{
	static DEFINE_RATELIMIT_STATE(md_dumps, 10 * HZ, 1);
	struct emi_mpu *mpu = arg;
	struct rubens_v2 *v = container_of(mpu, struct rubens_v2, mpu);
	emimpu_md_handler notify = READ_ONCE(mpu->md_handler);
	char msg[512];
	unsigned int i, j;
	size_t used = 0;
	bool emi_event = false;

	for (i = 0; i < 2; i++) {
		if (!(v->events & BIT(i)))
			continue;
		if (!(v->emi[i][2] & 0x600000))
			emi_event = true;
		used += scnprintf(msg + used, sizeof(msg) - used,
			"[MD1-EMI%u] 1f0=%08x 1f8=%08x 1fc=%08x ",
			i, v->emi[i][0], v->emi[i][1], v->emi[i][2]);
	}
	for (i = 0; i < 2; i++) {
		if (!(v->events & BIT(i)) || !(v->emi[i][2] & 0x600000))
			continue;
		/* Fixed device-tree order, including zero words. Both channels
		 * together must fit the 512-byte CCCI exception buffer. */
		used += scnprintf(msg + used, sizeof(msg) - used, "MIU%u", i);
		for (j = 0; j < ARRAY_SIZE(md1_miu_dump); j++)
			used += scnprintf(msg + used, sizeof(msg) - used,
					  " %08x", v->detail[i][j]);
		used += scnprintf(msg + used, sizeof(msg) - used, " ");
	}
	pr_err_ratelimited("rubens MD1 V2 %s\n", msg);
	/* MIU also carries unrelated translation faults. Keep the snapshot
	 * in the kernel log without requesting an MD clock/register dump.
	 * Limit expensive CCCI captures independently from IRQ servicing.
	 */
	if (emi_event && notify && __ratelimit(&md_dumps))
		notify(msg);
	return IRQ_HANDLED;
}

static int rubens_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct device_node *cen, *kp, *miu;
	struct rubens_v2 *v;
	struct resource *res;
	int ret = -EINVAL, irq;

	if (!of_machine_is_compatible("mediatek,MT6895"))
		return -ENODEV;
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res || res->start != 0x10226000 || resource_size(res) != SZ_4K)
		return -EINVAL;
	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	if (!res || res->start != 0x10225000 || resource_size(res) != SZ_4K)
		return -EINVAL;
	irq = platform_get_irq(pdev, 0);
	if (irq <= 0)
		return irq ?: -ENXIO;
	v = devm_kzalloc(dev, sizeof(*v), GFP_KERNEL);
	if (!v)
		return -ENOMEM;
	cen = of_parse_phandle(np, "mediatek,emi-reg", 0);
	kp = of_parse_phandle(np, "mediatek,miukp-reg", 0);
	miu = of_parse_phandle(np, "mediatek,miumpu-reg", 0);
	if (!cen || !kp || !miu || !MD1_MATCH(np, "interrupts", md1_irq_spec) ||
	    !MD1_MATCH(np, "dump", md1_cen_dump) || !MD1_MATCH(miu, "dump", md1_miu_dump) ||
	    !MD1_MATCH(np, "clear", md1_cen_ack) || !MD1_MATCH(np, "clear_hp", md1_hp_ack) ||
	    !MD1_MATCH(kp, "clear", md1_kp_ack) || !MD1_MATCH(miu, "clear", md1_miu_ack))
		goto out;
	ret = md1_map(dev, cen, v->cen, 0x10219000, 0x1021d000);
	if (!ret)
		ret = md1_map(dev, kp, v->kp, 0x10350000, 0x10354000);
	if (!ret)
		ret = md1_map(dev, miu, v->miu, 0x10352000, 0x10356000);
out:
	of_node_put(miu);
	of_node_put(kp);
	of_node_put(cen);
	if (ret)
		return dev_err_probe(dev, ret, "rubens MD1 V2 layout mismatch\n");
	v->mpu.irq = irq;
	v->mpu.version = EMIMPUVER2;
	v->mpu.emi_cen_base = v->cen;
	v->mpu.emi_cen_cnt = ARRAY_SIZE(v->cen);
	ret = request_threaded_irq(irq, md1_irq, md1_report, IRQF_ONESHOT, "emimpu", &v->mpu);
	if (ret)
		return dev_err_probe(dev, ret, "rubens MD1 V2 IRQ unavailable\n");
	platform_set_drvdata(pdev, &v->mpu);
	WRITE_ONCE(global_emi_mpu, &v->mpu);
	dev_info(dev, "rubens MD1 V2 ready irq=%d\n", irq);
	return 0;
}
