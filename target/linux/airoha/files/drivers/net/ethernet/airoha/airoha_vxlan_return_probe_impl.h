/* SPDX-License-Identifier: GPL-2.0-only */
#include "airoha_vxlan_return_probe.h"
#include "airoha_vxlan_gre_probe.h"

static int airoha_gre_probe_readback(struct airoha_vxlan *v, unsigned int slot,
                                      const u32 *expected)
{
 u32 bank_words[4];
 unsigned int bank;
 int err;

 for (bank = 0; bank < 5; bank++) {
  err = airoha_vxlan_table_read(v, slot, bank, bank_words);
  if (err)
   return err;
  if (bank == 4 ? bank_words[3] != expected[0] :
      memcmp(bank_words, expected + 1 + bank * 4, sizeof(bank_words)))
   return -EIO;
 }
 return 0;
}

/* Fixed discrimination/DNAT rules; no caller tuple or arbitrary action input.
 * Both physical sources remain live for simultaneous same-tuple negatives.
 * The independent DUT watchdog must reboot after the all-DMA quarantine.
 */
static int airoha_vxlan_return_probe_start(struct airoha_vxlan *v, int ifindex,
                                           bool lan, bool gre)
{
 struct airoha_vxlan_decap_probe *p = &v->probe;
 struct airoha_eth *eth = v->ppe->eth;
 struct airoha_vxlan_return_probe_gate g = {};
 struct airoha_foe_entry entry = {}, zero = {}, *hwe;
 struct net_device *owner;
 struct airoha_gdm_dev *egress = NULL;
 struct airoha_flow_data data = {};
 struct neighbour *neigh;
 struct net_device *bridge;
 __be32 client = cpu_to_be32(0xc0a863b3);
 unsigned int i;
 int err, cleanup = 0, slot = 0;
 u32 empty_template[AIROHA_VXLAN_WORDS] = {};
 bool submitted = false;

 lockdep_assert_held(&flow_offload_mutex);
 if ((gre && !lan) || !READ_ONCE(eth->vxlan_return_reserved) || eth->vxlan_external_users)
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
 if (lan) {
  bridge = __dev_get_by_name(&init_net, "br-lan");
  if (!bridge || !netif_is_bridge_master(bridge)) {
   err = -ENODEV;
   goto unlock;
  }
  neigh = neigh_lookup(&arp_tbl, &client, bridge);
  if (!neigh) {
   err = -EHOSTUNREACH;
   goto unlock;
  }
  read_lock_bh(&neigh->lock);
  if (!(neigh->nud_state & NUD_VALID)) {
   read_unlock_bh(&neigh->lock);
   neigh_release(neigh);
   err = -EHOSTUNREACH;
   goto unlock;
  }
  ether_addr_copy(data.eth.h_dest, neigh->ha);
  read_unlock_bh(&neigh->lock);
  neigh_release(neigh);
  ether_addr_copy(data.eth.h_source, bridge->dev_addr);
  err = airoha_ppe_foe_entry_prepare(eth, &entry, bridge,
      PPE_PKT_TYPE_IPV4_HNAPT, &data, IPPROTO_UDP, 0, &egress, false);
  if (err)
   goto unlock;
  if (!egress || egress->port->id != AIROHA_GDM1_IDX ||
      !airoha_is_lan_gdm_dev(egress) ||
      FIELD_GET(AIROHA_FOE_IB2_PSE_PORT, entry.ipv4.ib2) != FE_PSE_PORT_GDM1) {
   err = -EOPNOTSUPP;
   goto unlock;
  }
  entry.ipv4.orig_tuple = hwe->ipv4.orig_tuple;
  entry.ipv4.new_tuple = entry.ipv4.orig_tuple;
  entry.ipv4.new_tuple.dest_ip = 0xc0a863b3;
 } else {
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
 }
 if (gre) {
  entry.ipv4.new_tuple = entry.ipv4.orig_tuple;
  err = airoha_gre_probe_template(p->words, data.eth.h_dest, data.eth.h_source);
  if (err)
   goto unlock;
  slot = airoha_vxlan_slot_get(&v->pool, p->words, airoha_vxlan_write, v);
  if (slot < 0) {
   err = slot;
   slot = 0;
   goto unlock;
  }
  p->gre_slot = slot;
  err = airoha_gre_probe_readback(v, slot, p->words);
  if (!err)
   err = airoha_gre_probe_encode((u32 *)&entry, slot);
  p->gre_template_error = err;
  if (err)
   goto unlock;
 }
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
  if (lan) {
   WRITE_ONCE(eth->vxlan_return_lab_lan, true);
   airoha_fe_wr(eth, REG_GDM_TXCHN_EN(1), 0xffffffff);
   if (airoha_fe_rr(eth, REG_GDM_TXCHN_EN(1)) != 0xffffffff)
    err = -EIO;
  }
  for (i = 0; !err && i < 2; i++) {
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
  if (lan) {
   airoha_fe_wr(eth, REG_GDM_TXCHN_EN(1), 0);
   if (airoha_fe_rr(eth, REG_GDM_TXCHN_EN(1))) {
    airoha_vxlan_fail_closed(v);
    err = -EIO;
   }
   WRITE_ONCE(eth->vxlan_return_lab_lan, false);
  }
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
 if (slot) {
  bool safe = !submitted || !cleanup;

  cleanup = airoha_vxlan_slot_put(&v->pool, slot, safe, airoha_vxlan_write, v);
  if (!cleanup)
   cleanup = airoha_gre_probe_readback(v, slot, empty_template);
  p->gre_remove_error = cleanup;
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
