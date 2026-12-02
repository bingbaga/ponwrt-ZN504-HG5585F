/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_DECAP_FORMAT_H
#define _AIROHA_VXLAN_DECAP_FORMAT_H
#include "airoha_vxlan_format.h"

struct airoha_vxlan_decap_candidate {
	u32 src_ip, dst_ip, vni;
	u8 slot, virtual_if, pse_port;
};

static inline bool
airoha_vxlan_decap_foe_equal(const u32 expected[20], const u32 actual[20])
{
	return !((expected[0] ^ actual[0]) & ~0x7fffU) &&
	       !memcmp(expected + 1, actual + 1, 19 * sizeof(u32));
}

/* Experimental action7 encoding reconstructed from the native host driver.
 * This is a candidate for measurement, not a production decap rule.
 */
static inline int
airoha_vxlan_decap_candidate_encode(const struct airoha_vxlan_decap_candidate *c,
				     u32 words[17], u32 foe[20])
{
	if (((foe[0] >> 25) & 7) > 1)
		return -EOPNOTSUPP;
	if (!airoha_vxlan_unicast_ip(c->src_ip) ||
	    !airoha_vxlan_unicast_ip(c->dst_ip) || c->vni > 0xffffff ||
	    c->slot < 32 || c->slot > 63 ||
	    c->virtual_if < 0xe2 || c->virtual_if > 0xf5 ||
	    (c->pse_port != 0 && c->pse_port != 4))
		return -EINVAL;
	memset(words, 0, 17 * sizeof(*words));
	words[0] = 0x80001245;
	words[7] = c->dst_ip;
	words[8] = c->src_ip;
	words[15] = c->vni << 8;
	foe[8] = (foe[8] & 0x000fffff) | 0xe0000000;
	foe[10] = (foe[10] & 0x00ffff80) | (u32)c->virtual_if << 24 |
		  0x40 | c->slot;
	foe[11] = (foe[11] & 0xffff) | 0x72980000;
	foe[4] = (foe[4] & ~0x1e0U) | (u32)c->pse_port << 5;
	return 0;
}
#endif
