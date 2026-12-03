#include "airoha_vxlan_return_probe.h"
/* SPDX-License-Identifier: GPL-2.0-only */
/* Private, fixed-packet entry; ordinary ndo/PON traffic cannot select it. */
int airoha_vxlan_reinject_xmit(struct airoha_ppe *ppe,
			     struct net_device *owner, unsigned int ppe_id,
			     unsigned int variant, unsigned int profile,
			     u32 msgs[2])
{
	struct airoha_vxlan_reinject_frame frame;
	struct airoha_vxlan_lab_tx lab = { .result = -EINPROGRESS };
	struct airoha_gdm_dev *dev;
	struct sk_buff *skb;
	unsigned int i;
	int err;

	ASSERT_RTNL();
	if (!owner || owner->netdev_ops != &airoha_netdev_ops ||
	    !net_eq(dev_net(owner), &init_net) || !netif_running(owner) ||
	    ppe_id >= ppe->eth->soc->num_ppe || ppe_id > 1)
		return -EINVAL;
	dev = netdev_priv(owner);
	if (dev->eth != ppe->eth || test_bit(AIROHA_DEV_F_PON, &dev->flags) ||
	    !airoha_vxlan_reinject_tx_allowed(ppe))
		return -EPERM;
	for (i = 1; i <= 4; i++)
		if (!airoha_vxlan_return_tx_gate_allowed(
		    READ_ONCE(dev->eth->vxlan_return_reserved),
		    READ_ONCE(dev->eth->vxlan_return_lab_lan), i,
		    airoha_fe_rr(dev->eth, REG_GDM_TXCHN_EN(i))))
			return -EPERM;
	err = airoha_vxlan_reinject_build_profile(&frame, owner->dev_addr, variant,
						 profile);
	if (err)
		return err;
	skb = alloc_skb(frame.len + NET_SKB_PAD, GFP_KERNEL);
	if (!skb)
		return -ENOMEM;
	skb_reserve(skb, NET_SKB_PAD);
	skb_put_data(skb, frame.bytes, frame.len);
	skb->dev = owner;
	skb->protocol = cpu_to_be16(variant ? ETH_P_8021Q : ETH_P_IP);
	skb_reset_mac_header(skb);
	skb_set_queue_mapping(skb, 7);
	lab.msg0 = FIELD_PREP(QDMA_ETH_TXMSG_CHAN_MASK, 7);
	lab.msg1 = FIELD_PREP(QDMA_ETH_TXMSG_FPORT_MASK,
			      ppe_id ? FE_PSE_PORT_PPE2 : FE_PSE_PORT_PPE1) |
		   FIELD_PREP(QDMA_ETH_TXMSG_METER_MASK, 0x7f) | 0x7ff;
	msgs[0] = lab.msg0;
	msgs[1] = lab.msg1;
	if (airoha_dev_xmit_common(skb, owner, dev, NULL, &lab) == NETDEV_TX_BUSY)
		dev_kfree_skb_any(skb);
	return lab.result;
}
