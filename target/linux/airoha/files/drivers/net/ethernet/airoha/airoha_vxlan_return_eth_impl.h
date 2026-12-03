/* SPDX-License-Identifier: GPL-2.0-only */
/* Private eth-side operations, invoked with RTNL and flow_offload_mutex. */
int airoha_vxlan_park_pon(struct airoha_eth *eth)
{
 unsigned int i, j;
 bool found = false;

 ASSERT_RTNL();
 lockdep_assert_held(&flow_offload_mutex);
 for (i = 0; i < ARRAY_SIZE(eth->ports); i++) {
  struct airoha_gdm_port *port = eth->ports[i];

  if (!port)
   continue;
  for (j = 0; j < ARRAY_SIZE(port->devs); j++) {
   struct airoha_gdm_dev *dev = port->devs[j];
   struct net_device *ndev;

   if (!dev || !test_bit(AIROHA_DEV_F_PON, &dev->flags))
    continue;
   found = true;
   ndev = netdev_from_priv(dev);
   if (!airoha_vxlan_pon_parkable(netif_running(ndev),
       netif_carrier_ok(ndev), port->users,
       test_bit(AIROHA_DEV_F_TX_QOS, &dev->flags)))
    return -EBUSY;
  }
 }
 if (!found || !airoha_is_7581(eth))
  return -EOPNOTSUPP;
 WRITE_ONCE(eth->vxlan_lab_pon_parked, true);
 for (i = 0; i < ARRAY_SIZE(eth->ports); i++) {
  struct airoha_gdm_port *port = eth->ports[i];

  if (!port)
   continue;
  for (j = 0; j < ARRAY_SIZE(port->devs); j++) {
   struct airoha_gdm_dev *dev = port->devs[j];

   if (dev && test_bit(AIROHA_DEV_F_PON, &dev->flags))
    clear_bit(AIROHA_DEV_F_WAN, &dev->flags);
  }
 }
 airoha_set_gdm_port_fwd_cfg(eth, REG_GDM_FWD_CFG(AIROHA_GDM2_IDX),
                            FE_PSE_PORT_DROP);
 return 0;
}

int airoha_vxlan_reserve_ports(struct airoha_eth *eth)
{
 unsigned int i, j;

 ASSERT_RTNL();
 lockdep_assert_held(&flow_offload_mutex);
 if (!airoha_is_7581(eth) || !READ_ONCE(eth->vxlan_lab_pon_parked) ||
     rcu_access_pointer(eth->npu) || eth->vxlan_external_users)
  return -EOPNOTSUPP;
 for (i = 0; i < ARRAY_SIZE(eth->ports); i++) {
  struct airoha_gdm_port *port = eth->ports[i];

  if (!port)
   continue;
  if ((port->id == AIROHA_GDM2_IDX || port->id == AIROHA_GDM3_IDX) &&
      port->users)
   return -EBUSY;
  for (j = 0; j < ARRAY_SIZE(port->devs); j++) {
   struct airoha_gdm_dev *dev = port->devs[j];

   if (dev && (test_bit(AIROHA_DEV_F_WAN, &dev->flags) ||
               test_bit(AIROHA_DEV_F_TX_QOS, &dev->flags)))
    return -EBUSY;
  }
 }
 /* Latched BEFORE MMIO; never release on a failed readback. RTNL excludes
  * open/stop/QoS changes; flow mutex excludes offload setup/entry migration.
  */
 WRITE_ONCE(eth->vxlan_return_reserved, true);
 airoha_fe_wr(eth, REG_GDM_RXCHN_EN(AIROHA_GDM2_IDX), 0);
 airoha_fe_clear(eth, REG_GDM_LPBK_CFG(AIROHA_GDM2_IDX), LPBK_EN_MASK);
 for (i = 1; i <= 4; i++)
  airoha_set_gdm_port_fwd_cfg(eth, REG_GDM_FWD_CFG(i),
       i == AIROHA_GDM2_IDX ? FE_PSE_PORT_DROP : FE_PSE_PORT_PPE1);
 wmb();
 if (airoha_fe_rr(eth, REG_GDM_RXCHN_EN(AIROHA_GDM2_IDX)) ||
     (airoha_fe_rr(eth, REG_GDM_LPBK_CFG(AIROHA_GDM2_IDX)) & LPBK_EN_MASK))
  return -EIO;
 for (i = 1; i <= 4; i++) {
  u32 expected = i == AIROHA_GDM2_IDX ? 0xffff : 0x4444;

  if ((airoha_fe_rr(eth, REG_GDM_FWD_CFG(i)) & 0xffff) != expected)
   return -EIO;
 }
 return 0;
}
