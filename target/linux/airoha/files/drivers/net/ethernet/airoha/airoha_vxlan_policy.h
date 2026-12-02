/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_POLICY_H
#define _AIROHA_VXLAN_POLICY_H
#include <linux/types.h>
#include <net/flow_dissector.h>

/* CPU0 action7 experiment: the same outer tuple stripped VNI237 and238
 * into identical RX virtual-interface metadata. Until an independent match
 * domain is verified, keep every VXLAN ingress/ENC rule in software.
 */
static inline bool airoha_vxlan_decap_must_fallback(bool vxlan_ingress, u64 keys)
{
	return vxlan_ingress ||
	       (keys & ((1ULL << FLOW_DISSECTOR_KEY_ENC_KEYID) |
			(1ULL << FLOW_DISSECTOR_KEY_ENC_IPV4_ADDRS)));
}

static inline bool airoha_vxlan_keys_supported(u64 keys)
{
	const u64 allowed =
		(1ULL << FLOW_DISSECTOR_KEY_META) |
		(1ULL << FLOW_DISSECTOR_KEY_CONTROL) |
		(1ULL << FLOW_DISSECTOR_KEY_BASIC) |
		(1ULL << FLOW_DISSECTOR_KEY_IPV4_ADDRS) |
		(1ULL << FLOW_DISSECTOR_KEY_PORTS) |
		(1ULL << FLOW_DISSECTOR_KEY_IP) |
		(1ULL << FLOW_DISSECTOR_KEY_TCP);

	return !(keys & ~allowed);
}
static inline bool airoha_vxlan_fixed_port(u16 min, u16 max)
{
	return min >= 1024 && (u32)max == (u32)min + 1;
}
#endif
