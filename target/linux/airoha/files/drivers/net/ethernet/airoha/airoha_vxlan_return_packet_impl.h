/* SPDX-License-Identifier: GPL-2.0-only */
static bool airoha_vxlan_return_hw_matches(struct airoha_return_flow *f,
                                         const struct airoha_foe_entry *hwe)
{
 return hwe && FIELD_GET(AIROHA_FOE_IB1_BIND_STATE, hwe->ib1) == AIROHA_FOE_STATE_BIND &&
  (hwe->ib1 & AIROHA_FOE_IB1_BIND_UDP) &&
  FIELD_GET(AIROHA_FOE_IB1_BIND_PACKET_TYPE, hwe->ib1) == PPE_PKT_TYPE_IPV4_HNAPT &&
  airoha_vxlan_return_key_equal(&hwe->ipv4.orig_tuple, &f->key) &&
  airoha_vxlan_return_key_equal(&hwe->ipv4.new_tuple, &f->hwe.ipv4.new_tuple) &&
  hwe->ipv4.ib2 == f->hwe.ipv4.ib2 && hwe->ipv4.data == f->hwe.ipv4.data &&
  !memcmp(&hwe->ipv4.l2, &f->hwe.ipv4.l2, sizeof(hwe->ipv4.l2));
}

bool airoha_vxlan_return_tx_allowed(struct airoha_ppe *ppe)
{
 struct airoha_vxlan *v = ppe->vxlan;

 return v && READ_ONCE(v->ret.enabled) && !READ_ONCE(v->ret.observe) &&
        airoha_vxlan_return_domain_ok(v);
}

static unsigned int airoha_vxlan_return_rx(void *priv, struct sk_buff *skb,
                                         const struct nf_hook_state *state)
{
 struct airoha_vxlan *v = priv;
 struct airoha_return_flow *f;
 struct airoha_vxlan_return_lease live_lease;
 enum airoha_vxlan_return_packet_action action;
 struct airoha_foe_entry *hwe;
 struct nf_flowtable *flowtable;
 struct flow_offload *flow;
 struct sk_buff *copy;
 unsigned int udp_len;
 bool bound, pending, valid;
 const u8 *p;
 u8 buf[28];
 struct airoha_return_tunnel tunnel;
 int err;

 if (!READ_ONCE(v->ret.enabled) || skb->dev != READ_ONCE(v->ret.vdev) ||
     skb->protocol != htons(ETH_P_IP) || skb->pkt_type != PACKET_HOST ||
     skb->mark || skb_is_gso(skb) || skb_vlan_tag_present(skb) ||
     skb->ip_summed == CHECKSUM_PARTIAL || skb_network_offset(skb) ||
     !airoha_vxlan_return_domain_ok(v) ||
     !airoha_return_tunnel_read(skb->dev, &tunnel))
  return NF_ACCEPT;
 if (tunnel.kind == AIROHA_RETURN_VXLAN &&
     (!skb_mac_header_was_set(skb) || skb_headroom(skb) < ETH_HLEN ||
      skb_mac_header(skb) != skb->data - ETH_HLEN))
  return NF_ACCEPT;
 p = skb_header_pointer(skb, 0, sizeof(buf), buf);
 if (!p || p[0] != 0x45 || ip_fast_csum(p, 5) || p[9] != IPPROTO_UDP)
  return NF_ACCEPT;
 udp_len = (unsigned int)p[24] << 8 | p[25];
 if (udp_len < 8 || udp_len + 20 != ((unsigned int)p[2] << 8 | p[3]) ||
     udp_len + 20 > skb->len)
  return NF_ACCEPT;
 if ((p[26] || p[27]) && csum_tcpudp_magic(get_unaligned((__be32 *)(p + 12)),
       get_unaligned((__be32 *)(p + 16)), udp_len, IPPROTO_UDP,
       skb_checksum(skb, 20, udp_len, 0)))
  return NF_ACCEPT;
 spin_lock_bh(&ppe_lock);
 list_for_each_entry(f, &v->ret.flows, node) {
  if (f->idev != skb->dev || !f->ready || f->stale ||
      !airoha_vxlan_return_packet_ok(p, sizeof(buf), skb->len,
        f->key.src_ip, f->key.dest_ip, f->key.src_port, f->key.dest_port))
   continue;
  live_lease = (struct airoha_vxlan_return_lease) {
   .ifindex = skb->dev->ifindex,
   .vni = tunnel.id,
   .epoch = v->ret.epoch, .cookie = (unsigned long)f->ct,
  };
  flow = airoha_vxlan_return_flow_lookup(v, skb->dev, f->ct, &f->key,
                                        skb->len, &flowtable);
  valid = airoha_return_tunnel_equal(&f->tunnel, &tunnel) && flow && airoha_vxlan_return_flow_oif(flow) == f->flow_oif &&
          airoha_vxlan_return_same_lease(&f->lease, &live_lease) &&
          airoha_vxlan_return_ct_ok(v, f->ct);
  if (!valid) {
   f->stale = true;
   airoha_vxlan_return_unbind(v, f);
   airoha_vxlan_return_retire_forward(v, f);
   mod_delayed_work(system_wq, &v->ret.work, 0);
   break;
  }
  f->seen = jiffies;
  bound = false;
  if (!v->ret.observe && f->hash != 0xffff) {
   hwe = airoha_ppe_foe_get_entry_locked(v->ppe, f->hash);
   bound = airoha_vxlan_return_hw_matches(f, hwe);
   if (!bound && !airoha_vxlan_return_unbind(v, f))
    break;
  }
  pending = f->pending; /* One outstanding learning copy; no duplicate delivery. */
  action = airoha_vxlan_return_action(valid, v->ret.observe, bound, pending);
  if (action == AIROHA_RETURN_PASS)
   break;
  copy = skb_copy_expand(skb, NET_SKB_PAD + ETH_HLEN, 0, GFP_ATOMIC);
  if (!copy)
   break;
  if (tunnel.kind == AIROHA_RETURN_VXLAN) {
   memcpy(skb_push(copy, ETH_HLEN), skb_mac_header(skb), ETH_HLEN);
  } else if (airoha_return_l3_header(skb_push(copy, ETH_HLEN),
              f->data.eth.h_source, f->data.eth.h_dest)) {
   kfree_skb(copy);
   break;
  }
  if (action == AIROHA_RETURN_LEARN) {
   f->pending_len = skb->len;
   f->pending = true;
   f->probe_at = jiffies;
  }
  /* ppe_lock serializes the lease and hardware entry through submission.
   * TX completion never enters PPE callbacks for these reset-CT copies.
   */
  err = airoha_vxlan_return_xmit(v->ppe, netdev_from_priv(v->ret.owner), copy);
  if (err) {
   if (action == AIROHA_RETURN_LEARN)
    f->pending = false;
   break;
  }
  if (action == AIROHA_RETURN_LEARN) {
   atomic64_inc(&v->ret.counters[RETURN_LEARN]);
   break; /* The original supplies the first software delivery. */
  }
  v->ret.refresh(flowtable, flow, false);
  atomic64_inc(&v->ret.counters[RETURN_SENT]);
  spin_unlock_bh(&ppe_lock);
  consume_skb(skb);
  return NF_STOLEN;
 }
 atomic64_inc(&v->ret.counters[RETURN_FALLBACK]);
 spin_unlock_bh(&ppe_lock);
 return NF_ACCEPT;
}

/* The reserved table is CPU-exclusive. Consume cloned misses before normal
 * GDM dispatch, and bind only an exact pending referenced candidate.
 */
static bool airoha_vxlan_return_dma(struct airoha_ppe *ppe, u32 msg1,
                                  const void *data, unsigned int len)
{
 struct airoha_vxlan *v = ppe->vxlan;
 struct airoha_return_flow *f, *other;
 struct airoha_foe_entry entry, *hwe;
 unsigned int hash = msg1 & 0xffff;
 const u8 *p = data;
 int err;
 bool occupied;

 if (!v || !READ_ONCE(v->ret.enabled) || READ_ONCE(v->ret.observe) ||
     !READ_ONCE(ppe->eth->vxlan_return_reserved) || hash < 0x2000 || hash >= 0x4000)
  return false;
 WRITE_ONCE(v->ret.dma_count, READ_ONCE(v->ret.dma_count) + 1);
 WRITE_ONCE(v->ret.dma_stage, 1);
 WRITE_ONCE(v->ret.dma_len, len);
 WRITE_ONCE(v->ret.dma_msg, msg1);
 memcpy(v->ret.dma_bytes, data, min_t(unsigned int, len, sizeof(v->ret.dma_bytes)));
 if (len < ETH_HLEN + 28 || p[12] != 8 || p[13])
  return true;
 WRITE_ONCE(v->ret.dma_stage, 2);
 p += ETH_HLEN;
 spin_lock_bh(&ppe_lock);
 list_for_each_entry(f, &v->ret.flows, node) {
  if (!f->ready || f->stale || !f->pending || f->lease.epoch != v->ret.epoch ||
      !airoha_vxlan_return_ct_ok(v, f->ct) ||
      !airoha_vxlan_return_learning_ok(p, len - ETH_HLEN, f->pending_len,
        f->key.src_ip, f->key.dest_ip, f->key.src_port, f->key.dest_port))
   continue;
  WRITE_ONCE(v->ret.dma_stage, 3);
  occupied = false;
  list_for_each_entry(other, &v->ret.flows, node)
   if (other != f && other->hash == hash)
    occupied = true;
  if (occupied) {
   atomic64_inc(&v->ret.counters[RETURN_COLLISION]);
   break;
  }
  hwe = airoha_ppe_foe_get_entry_locked(ppe, hash);
  if (!hwe || FIELD_GET(AIROHA_FOE_IB1_BIND_STATE, hwe->ib1) != AIROHA_FOE_STATE_UNBIND ||
      !(hwe->ib1 & AIROHA_FOE_IB1_BIND_UDP) ||
      FIELD_GET(AIROHA_FOE_IB1_BIND_PACKET_TYPE, hwe->ib1) != PPE_PKT_TYPE_IPV4_HNAPT ||
      !airoha_vxlan_return_key_equal(&f->key, &hwe->ipv4.orig_tuple))
   break;
  if (f->hash != 0xffff && f->hash != hash && !airoha_vxlan_return_unbind(v, f))
   break;
  WRITE_ONCE(v->ret.dma_stage, 4);
  entry = f->hwe;
  /* Publish ownership before any commit which can partially succeed. */
  f->hash = hash;
  err = airoha_ppe_foe_commit_entry(ppe, &entry, hash, true);
  hwe = err ? NULL : airoha_ppe_foe_get_entry_locked(ppe, hash);
  if (!airoha_vxlan_return_hw_matches(f, hwe)) {
   atomic64_inc(&v->ret.counters[RETURN_HW_ERROR]);
   airoha_vxlan_return_unbind(v, f);
  } else {
   f->pending = false;
   atomic64_inc(&v->ret.counters[RETURN_BOUND]);
  }
  break;
 }
 spin_unlock_bh(&ppe_lock);
 return true;
}

static bool airoha_vxlan_return_command_allowed(struct airoha_ppe *ppe, void *data)
{
 struct flow_cls_offload *f = data;
 struct flow_rule *rule;
 struct flow_action_entry *act;
 struct airoha_vxlan *v = ppe->vxlan;
 int i;

 if (f->command == FLOW_CLS_DESTROY || f->command == FLOW_CLS_STATS)
  return true;
 if (!v || !v->ret.enabled || v->ret.observe || f->command != FLOW_CLS_REPLACE ||
     !airoha_vxlan_return_domain_ok(v))
  return false;
 rule = flow_cls_offload_flow_rule(f);
 flow_action_for_each(i, act, &rule->action)
  if (act->id == FLOW_ACTION_REDIRECT && act->dev && netif_is_vxlan(act->dev))
   return true; /* Existing native encapsulation admission still validates it. */
 return false;
}

static bool airoha_vxlan_return_allow_learning(struct airoha_ppe *ppe, u32 hash)
{
 struct airoha_vxlan *v = ppe->vxlan;

 return hash < 0x2000 && v && v->ret.enabled && !v->ret.observe &&
        airoha_vxlan_return_domain_ok(v);
}
