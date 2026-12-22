/* SPDX-License-Identifier: GPL-2.0 */
#ifndef L11A_DC_H
#define L11A_DC_H

/* rubens /vendor/etc/cust_silky_brightness.xml, crc_coef0/1 and DCThreshold. */
#define L11A_DC_THRESHOLD 450U
#define L11A_DC_COEF0 5533U
#define L11A_DC_COEF1 65000U
#define L11A_DC_FULL_GAIN 255U
#define L11A_DC_MAX_COMMANDS 10U
#define L11A_DC_MAX_PAYLOAD 22U

struct l11a_dc_packet {
	unsigned int count;
	unsigned int dbv;
	unsigned int gain;
	unsigned char len[L11A_DC_MAX_COMMANDS];
	unsigned char cmd[L11A_DC_MAX_COMMANDS][L11A_DC_MAX_PAYLOAD];
};

/* All normal targets, including 0, are independent of any cached CRC value. */
static inline void l11a_dc_build(struct l11a_dc_packet *p,
				unsigned int level, int enabled)
{
	static const unsigned char gain_cmd[] = {
		0x92, 0xff, 0, 0, 0, 0xff, 0, 0, 0, 0xff, 0, 0xff,
		0xff, 0xff, 0, 0xff, 0xff, 0xff, 0, 0xff, 0xff, 0xff,
	};
	static const unsigned char init[][4] = {
		{0xf0, 0x5a, 0x5a}, {0x92, 0x83},
		{0xb0, 0, 1, 0x92}, {0x92, 0},
		{0xb0, 0, 0x2c, 0x92}, {0},
		{0xb0, 0, 0x56, 0x92}, {0x92, 0x16}, {0xf0, 0xa5, 0xa5},
	};
	static const unsigned char lengths[] = {3, 2, 4, 2, 4, 22, 4, 2, 3};
	unsigned int i, j, n;

	/* Valid panel range is 12 bits. Avoid wrapping an invalid target to black. */
	if (level > 4095U)
		level = 4095U;
	p->dbv = level;
	p->gain = L11A_DC_FULL_GAIN;
	if (!level) {
		/* Black is immediate; the next nonzero target always restores CRC. */
		p->count = 1;
		p->len[0] = 3;
		p->cmd[0][0] = 0x51;
		p->cmd[0][1] = 0;
		p->cmd[0][2] = 0;
		return;
	}
	if (enabled && level && level < L11A_DC_THRESHOLD) {
		p->dbv = L11A_DC_THRESHOLD;
		p->gain = (L11A_DC_COEF0 * level + L11A_DC_COEF1 + 5000U) / 10000U;
		if (p->gain > L11A_DC_FULL_GAIN)
			p->gain = L11A_DC_FULL_GAIN;
		if (!p->gain)
			p->gain = 1;
	}

	if (enabled) {
		for (i = 0; i < 9; ++i) {
			p->len[i] = lengths[i];
			for (j = 0; j < lengths[i]; ++j)
				p->cmd[i][j] = i == 5 ? gain_cmd[j] : init[i][j];
		}
		for (j = 1; j < sizeof(gain_cmd); ++j)
			if (p->cmd[5][j])
				p->cmd[5][j] = p->gain;
		n = 9;
	} else {
		/* Original panel_set_dc_crc_off sequence restores the normal path. */
		for (i = 0; i < 5; ++i) {
			unsigned int src = i == 4 ? 8 : i;

			p->len[i] = lengths[src];
			for (j = 0; j < lengths[src]; ++j)
				p->cmd[i][j] = init[src][j];
		}
		p->cmd[1][1] = 0;
		p->cmd[3][1] = 1;
		n = 5;
	}
	p->len[n] = 3;
	p->cmd[n][0] = 0x51;
	p->cmd[n][1] = (p->dbv >> 8) & 0xff;
	p->cmd[n][2] = p->dbv & 0xff;
	p->count = n + 1;
}
#endif
