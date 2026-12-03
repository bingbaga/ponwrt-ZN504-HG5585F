/* SPDX-License-Identifier: GPL-2.0-only */
/* Always consumes the copied skb, including validation/BUSY failures. */
int airoha_vxlan_return_xmit(struct airoha_ppe *ppe, struct net_device *owner,
                            struct sk_buff *skb)
{
 struct airoha_vxlan_lab_tx lab = { .result = -EINPROGRESS };
 struct airoha_gdm_dev *dev;

 if (!owner || owner->netdev_ops != &airoha_netdev_ops ||
     !net_eq(dev_net(owner), &init_net) || !netif_running(owner) ||
     !airoha_vxlan_return_tx_allowed(ppe))
  goto reject;
 dev = netdev_priv(owner);
 if (dev->eth != ppe->eth || dev->port->id != AIROHA_GDM1_IDX ||
     test_bit(AIROHA_DEV_F_PON, &dev->flags))
  goto reject;
 skb->dev = owner;
 skb->protocol = htons(ETH_P_IP);
 skb->ip_summed = CHECKSUM_NONE;
 skb_dst_drop(skb);
 nf_reset_ct(skb);
 skb_reset_mac_header(skb);
 skb_set_network_header(skb, ETH_HLEN);
 skb_set_queue_mapping(skb, 7);
 lab.msg0 = FIELD_PREP(QDMA_ETH_TXMSG_CHAN_MASK, 7);
 lab.msg1 = FIELD_PREP(QDMA_ETH_TXMSG_FPORT_MASK, FE_PSE_PORT_PPE2) |
  FIELD_PREP(QDMA_ETH_TXMSG_METER_MASK, 0x7f) | 0x7ff;
 if (airoha_dev_xmit_common(skb, owner, dev, NULL, &lab) == NETDEV_TX_BUSY)
  dev_kfree_skb_any(skb);
 return lab.result;
reject:
 dev_kfree_skb_any(skb);
 return -EPERM;
}
