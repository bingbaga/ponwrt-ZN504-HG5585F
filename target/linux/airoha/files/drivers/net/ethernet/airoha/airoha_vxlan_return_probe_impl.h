/* SPDX-License-Identifier: GPL-2.0-only */
#include "airoha_vxlan_return_probe.h"

/* A fixed CPU-output-only rule. No LAN output, caller tuple, or action input.
 * Both physical sources remain live for simultaneous same-tuple negatives.
 * The independent DUT watchdog must reboot after the all-DMA quarantine.
 */
static int airoha_vxlan_return_probe_start(struct airoha_vxlan *v, int ifindex)
{
 struct airoha_vxlan_decap_probe *p = &v->probe;
 struct airoha_eth *eth = v->ppe->eth;
 struct airoha_vxlan_return_probe_gate g = {};
 struct airoha_foe_entry entry = {}, zero = {}, *hwe;
 struct net_device *owner;
 unsigned int i;
 int err, cleanup;
 bool submitted = false;

 lockdep_assert_held(&flow_offload_mutex);
 if (!READ_ONCE(eth->vxlan_return_reserved) || eth->vxlan_external_users)
  return -EOPNOTSUPP;
 owner = dev_get_by_index(&init_net, ifindex);
 if (!owner)
  return -ENODEV;
 err = airoha_vxlan_reinject_start(v, ifindex, 1, 1);
 if (err)
  goto put;
 msleep(40);
 if (!rtnl_trylock()) {
  err = -EBUSY;
  goto put;
 }
 spin_lock_bh(&ppe_lock);
 g.reserved = READ_ONCE(eth->vxlan_return_reserved);
 g.isolated = p->isolated;
 g.quarantine = p->state.quarantine;
 g.wed_fenced = READ_ONCE(eth->vxlan_reinject_wed_blocked);
 g.external_users = eth->vxlan_external_users;
 g.hash = 0x2c84;
 g.routes_safe = !rcu_access_pointer(eth->npu) &&
  !airoha_fe_rr(eth, REG_GDM_RXCHN_EN(2)) &&
  !(airoha_fe_rr(eth, REG_GDM_LPBK_CFG(2)) & LPBK_EN_MASK);
 g.tx_blocked = true;
 for (i = 1; i <= 4; i++) {
  u32 want = i == 2 ? 0xffff : 0x4444;

  if ((airoha_fe_rr(eth, REG_GDM_FWD_CFG(i)) & 0xffff) != want)
   g.routes_safe = false;
  if (airoha_fe_rr(eth, REG_GDM_TXCHN_EN(i)))
   g.tx_blocked = false;
 }
 if (!airoha_vxlan_return_probe_admit(&g) || p->records != 6) {
  err = -EOPNOTSUPP;
  goto unlock;
 }
 for (i = 0; i < 6; i++)
  if ((p->ring[i].msg[1] & 0xffff) != g.hash || p->ring[i].learned_error) {
   err = -EINVAL;
   goto unlock;
  }
 hwe = airoha_ppe_foe_get_entry_locked(v->ppe, g.hash);
 if (!hwe ||
     FIELD_GET(AIROHA_FOE_IB1_BIND_STATE, hwe->ib1) !=
     AIROHA_FOE_STATE_UNBIND ||
     hwe->ipv4.orig_tuple.src_ip != 0xc0a8c701 ||
     hwe->ipv4.orig_tuple.dest_ip != 0xc0a8c764 ||
     hwe->ipv4.orig_tuple.src_port != 55237 ||
     hwe->ipv4.orig_tuple.dest_port != 4789) {
  err = -EINVAL;
  goto unlock;
 }
 entry.ib1 = FIELD_PREP(AIROHA_FOE_IB1_BIND_STATE, AIROHA_FOE_STATE_BIND) |
  FIELD_PREP(AIROHA_FOE_IB1_BIND_PACKET_TYPE, PPE_PKT_TYPE_IPV4_HNAPT) |
  AIROHA_FOE_IB1_BIND_UDP | AIROHA_FOE_IB1_BIND_TTL;
 entry.ipv4.orig_tuple = hwe->ipv4.orig_tuple;
 entry.ipv4.new_tuple = entry.ipv4.orig_tuple;
 /* A hit is observable only as a CPU return with the destination port
  * changed to4790. No physical output is possible during this probe.
  */
 entry.ipv4.new_tuple.dest_port = 4790;
 entry.ipv4.ib2 = FIELD_PREP(AIROHA_FOE_IB2_PORT_AG, 0x1f) |
  FIELD_PREP(AIROHA_FOE_IB2_PSE_PORT, FE_PSE_PORT_CDM2);
 entry.ipv4.data = FIELD_PREP(AIROHA_FOE_SHAPER_ID, 0x7f);
 entry.ipv4.l2.common.dest_mac_hi = get_unaligned_be32(owner->dev_addr);
 entry.ipv4.l2.common.dest_mac_lo = get_unaligned_be16(owner->dev_addr + 4);
 entry.ipv4.l2.common.src_mac_hi = 0x0272696e;
 entry.ipv4.l2.src_mac_lo = 0x6a01;
 entry.ipv4.l2.common.etype = ETH_P_IP;
 p->return_hash = g.hash;
 /* Even a failed commit may have changed SRAM: always invalidate it. */
 submitted = true;
 err = airoha_ppe_foe_commit_entry(v->ppe, &entry, g.hash, true);
 memcpy(p->written_foe, &entry, sizeof(entry));
 hwe = err ? NULL : airoha_ppe_foe_get_entry_locked(v->ppe, g.hash);
 if (hwe)
  memcpy(p->returned_foe, hwe, sizeof(*hwe));
 if (!hwe || memcmp(hwe, &entry, sizeof(entry)))
  err = -EIO;
 p->return_bind_error = err;
 spin_unlock_bh(&ppe_lock);
 if (!err) {
  for (i = 0; i < 2; i++) {
   u32 msgs[2];

   err = airoha_vxlan_reinject_xmit(v->ppe, owner, 1, 0, 1, msgs);
   if (err)
    break;
   p->return_tx++;
   msleep(20);
  }
  /* Bounded window for independently scheduled physical same-tuple input. */
  msleep(2000);
 }
 spin_lock_bh(&ppe_lock);
unlock:
 if (submitted) {
  cleanup = airoha_ppe_foe_commit_entry(v->ppe, &zero, g.hash, true);
  hwe = cleanup ? NULL : airoha_ppe_foe_get_entry_locked(v->ppe, g.hash);
  if (!hwe || (hwe->ib1 & AIROHA_FOE_IB1_BIND_STATE))
   cleanup = -EIO;
  p->return_remove_error = cleanup;
  if (cleanup) {
   airoha_vxlan_fail_closed(v);
   err = cleanup;
  }
 }
 p->last_error = err;
 spin_unlock_bh(&ppe_lock);
 rtnl_unlock();
put:
 dev_put(owner);
 return err;
}
