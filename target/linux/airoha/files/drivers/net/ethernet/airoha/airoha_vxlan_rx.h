/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_RX_H
#define _AIROHA_VXLAN_RX_H

#include <linux/types.h>
#include <linux/if_ether.h>

struct airoha_vxlan_ingress {
	u32 logical_ifindex;
	u32 conduit_ifindex;
	u8 port;
	bool dsa;
};

struct airoha_vxlan_rx_context {
	u32 ifindex;
	u32 port;
	u16 skb_protocol;
	u16 frame_protocol;
	bool hw_port_mux;
	bool metadata_owned;
};

static inline bool
airoha_vxlan_ingress_match(const struct airoha_vxlan_ingress *in,
			   const struct airoha_vxlan_rx_context *rx)
{
	if (!in->logical_ifindex || !in->conduit_ifindex ||
	    rx->ifindex != in->conduit_ifindex || rx->frame_protocol != ETH_P_IP)
		return false;
	if (in->dsa)
		return rx->skb_protocol == ETH_P_XDSA && rx->hw_port_mux &&
		       rx->metadata_owned && rx->port == in->port;
	return in->logical_ifindex == in->conduit_ifindex &&
	       rx->skb_protocol == ETH_P_IP && !rx->hw_port_mux;
}

/* The FE strips the MTK tag and supplies METADATA_HW_PORT_MUX. skb->data
 * already points to the real L3 header, although protocol is ETH_P_XDSA.
 * Never advance it by an invented tag length or accept an in-band tag.
 */
static inline bool
airoha_vxlan_ipv4_match(const u8 *p, u32 available, u32 packet_len,
			u32 src_ip, u32 dst_ip, u16 src_port, u16 dst_port, u8 proto)
{
	u32 src, dst, total, minimum, l4_len;

	if (available < 24 || p[0] != 0x45 || p[1] ||
	    (p[6] & 0xbf) || p[7] || p[9] != proto ||
	    (proto != 6 && proto != 17))
		return false;
	total = (u32)p[2] << 8 | p[3];
	minimum = proto == 6 ? 40 : 28;
	if (total < minimum || total > packet_len || available < minimum)
		return false;
	if (proto == 6) {
		l4_len = (p[32] >> 4) * 4;
		if (l4_len < 20 || l4_len > total - 20)
			return false;
	} else {
		l4_len = (u32)p[24] << 8 | p[25];
		if (l4_len < 8 || l4_len > total - 20)
			return false;
	}
	src = (u32)p[12] << 24 | (u32)p[13] << 16 | (u32)p[14] << 8 | p[15];
	dst = (u32)p[16] << 24 | (u32)p[17] << 16 | (u32)p[18] << 8 | p[19];
	return src == src_ip && dst == dst_ip &&
	       ((u16)p[20] << 8 | p[21]) == src_port &&
	       ((u16)p[22] << 8 | p[23]) == dst_port;
}
#endif
