/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_NEIGH_H
#define _AIROHA_VXLAN_NEIGH_H
#include <linux/types.h>
#include <linux/string.h>

struct airoha_vxlan_neigh_key {
	int ifindex;
	u32 addr;
	u8 mac[6];
};

/* Revalidate a rule's L2 action after neighbour events predating its ticket. */
static inline bool
airoha_vxlan_neigh_usable(const u8 expected[6], const u8 actual_mac[6],
			 bool valid, bool ipv4)
{
	return ipv4 && valid && !memcmp(expected, actual_mac, 6);
}

/* addr is an opaque, network-order IPv4 key, not an arithmetic value. */
static inline bool
airoha_vxlan_neigh_changed(const struct airoha_vxlan_neigh_key *underlay,
			  int inner_ifindex, const u8 inner_mac[6],
			  const struct airoha_vxlan_neigh_key *event, bool valid)
{
	if (event->ifindex == underlay->ifindex && event->addr == underlay->addr)
		return !valid || memcmp(event->mac, underlay->mac, 6);
	/* Any changed/invalid neighbour on the inner output device is handled
	 * conservatively: its route may use a gateway rather than the inner DA.
	 */
	if (event->ifindex == inner_ifindex)
		return !valid || memcmp(event->mac, inner_mac, 6);
	return false;
}
#endif
