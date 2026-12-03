/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_REINJECT_H
#define _AIROHA_VXLAN_REINJECT_H
#include <linux/types.h>
#include <linux/string.h>
#include <linux/errno.h>

struct airoha_vxlan_reinject_gate {
	u32 cpus[2], miss;
	bool initialized, enabled, tx_blocked, wed_attach_blocked, npu, busy;
};

static inline bool
airoha_vxlan_reinject_admit(const struct airoha_vxlan_reinject_gate *g)
{
	unsigned int i;

	if (!g->initialized || !g->enabled || !g->tx_blocked ||
	    !g->wed_attach_blocked ||
	    g->npu || g->busy || g->miss != 3)
		return false;
	for (i = 0; i < 16; i++) {
		u32 port = (g->cpus[i / 8] >> ((i % 8) * 4)) & 0xf;

		if (port && port != 5)
			return false;
	}
	return true;
}

struct airoha_vxlan_reinject_frame {
	u32 len;
	u8 bytes[64];
};

static inline int
airoha_vxlan_reinject_build_profile(struct airoha_vxlan_reinject_frame *f,
				   const u8 mac[6], unsigned int variant,
				   unsigned int profile)
{
	static const u8 source[6] = { 0x02, 0x72, 0x69, 0x6e, 0x6a, 0x01 };
	u32 sum = 0, i, off = variant ? 18 : 14;
	u8 *ip;

	if (variant > 2 || profile > 1)
		return -EINVAL;
	memset(f, 0, sizeof(*f));
	f->len = sizeof(f->bytes);
	memcpy(f->bytes, mac, 6);
	memcpy(f->bytes + 6, source, 6);
	if (variant) {
		f->bytes[12] = 0x81;
		f->bytes[15] = 225 + variant;
		f->bytes[16] = 8;
	} else {
		f->bytes[12] = 8;
	}
	ip = f->bytes + off;
	ip[0] = 0x45;
	ip[3] = f->len - off;
	ip[6] = 0x40;
	ip[8] = 64;
	ip[9] = 17;
	ip[12] = ip[16] = 198;
	ip[13] = ip[17] = 18;
	ip[14] = ip[18] = 238;
	ip[15] = 2;
	ip[19] = 1;
	ip[20] = ip[22] = 0xa0;
	ip[21] = 0x33;
	ip[23] = 0x34;
	ip[25] = f->len - off - 20;
	if (profile) {
		static const u8 tuple[] = {
			192, 168, 199, 1, 192, 168, 199, 100,
			0xd7, 0xc5, 0x12, 0xb5,
		};

		memcpy(ip + 12, tuple, sizeof(tuple));
	}
	memcpy(ip + 28, "PONRINJ", 7);
	ip[35] = variant;
	for (i = 0; i < 20; i += 2)
		sum += ((u32)ip[i] << 8) | ip[i + 1];
	while (sum >> 16)
		sum = (sum & 0xffff) + (sum >> 16);
	ip[10] = (~sum >> 8) & 0xff;
	ip[11] = ~sum & 0xff;
	return 0;
}
static inline int
airoha_vxlan_reinject_build(struct airoha_vxlan_reinject_frame *f,
			   const u8 mac[6], unsigned int variant)
{
	return airoha_vxlan_reinject_build_profile(f, mac, variant, 0);
}
#endif
