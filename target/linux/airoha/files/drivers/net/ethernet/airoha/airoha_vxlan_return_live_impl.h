/* SPDX-License-Identifier: GPL-2.0-only */
/* Included after native FOE builders and the private reservation helpers. */
static unsigned int airoha_vxlan_return_rx(void *priv, struct sk_buff *skb,
                                         const struct nf_hook_state *state);

static bool airoha_vxlan_return_domain_ok(struct airoha_vxlan *v)
{
 struct airoha_eth *eth = v->ppe->eth;
 unsigned int i;

 if (!READ_ONCE(eth->vxlan_return_reserved) ||
     !READ_ONCE(eth->vxlan_lab_pon_parked) ||
     !READ_ONCE(eth->vxlan_reinject_wed_blocked) ||
     READ_ONCE(eth->vxlan_external_users) || rcu_access_pointer(eth->npu) ||
     !READ_ONCE(v->ppe->hw_initialized) || READ_ONCE(v->fatal) ||
     READ_ONCE(v->controller_failed) || READ_ONCE(v->stopping) ||
     READ_ONCE(v->blocked) || READ_ONCE(v->probe.state.quarantine) ||
     !airoha_ppe_is_enabled(eth, 1) ||
     airoha_fe_rr(eth, REG_GDM_RXCHN_EN(2)) ||
     (airoha_fe_rr(eth, REG_GDM_LPBK_CFG(2)) & LPBK_EN_MASK))
  return false;
 for (i = 1; i <= 4; i++)
  if ((airoha_fe_rr(eth, REG_GDM_FWD_CFG(i)) & 0xffff) !=
      (i == 2 ? 0xffff : 0x4444))
   return false;
 return true;
}

static bool airoha_vxlan_return_ct_ok(struct airoha_vxlan *v, struct nf_conn *ct)
{
 unsigned long status = READ_ONCE(ct->status);
 struct airoha_vxlan_return_admission g = {
  .reserved = READ_ONCE(v->ppe->eth->vxlan_return_reserved),
  .enabled = READ_ONCE(v->ret.enabled),
  .confirmed = !!(status & IPS_CONFIRMED),
  .reply = true, .seen_reply = !!(status & IPS_SEEN_REPLY),
  .flow_owned = !!(status & IPS_OFFLOAD),
  .dying = !!(status & IPS_DYING), .expired = nf_ct_is_expired(ct),
  .snat = !!(status & IPS_SRC_NAT), .dnat = !!(status & IPS_DST_NAT),
  .proto = ct->tuplehash[IP_CT_DIR_REPLY].tuple.dst.protonum,
 };

#ifdef CONFIG_NF_CONNTRACK_ZONES
 g.zone = ct->zone.id;
 if (ct->zone.dir != NF_CT_DEFAULT_ZONE_DIR)
  return false;
#endif
 return nf_ct_net(ct) == &init_net &&
        ct->tuplehash[IP_CT_DIR_REPLY].tuple.src.l3num == AF_INET &&
        airoha_vxlan_return_admit_live(&g);
}

static bool airoha_vxlan_return_vdev_ok(struct net_device *dev, __be32 vni)
{
 struct vxlan_dev *vxlan;
 struct vxlan_config *cfg;

 if (!netif_is_vxlan(dev) || !net_eq(dev_net(dev), &init_net) ||
     READ_ONCE(dev->reg_state) != NETREG_REGISTERED || !netif_running(dev) ||
     netif_is_bridge_port(dev))
  return false;
 vxlan = netdev_priv(dev);
 cfg = &vxlan->cfg;
 return READ_ONCE(cfg->vni) == vni &&
        cfg->saddr.sa.sa_family == AF_INET &&
        cfg->remote_ip.sa.sa_family == AF_INET &&
        cfg->saddr.sin.sin_addr.s_addr && cfg->remote_ip.sin.sin_addr.s_addr &&
        !(READ_ONCE(cfg->flags) & ~(VXLAN_F_UDP_ZERO_CSUM_TX | VXLAN_F_LOCALBYPASS)) &&
        (READ_ONCE(cfg->flags) & VXLAN_F_UDP_ZERO_CSUM_TX) &&
        !READ_ONCE(cfg->tos) && READ_ONCE(cfg->ttl) &&
        cfg->df == VXLAN_DF_UNSET && ntohs(cfg->dst_port) == 4789 &&
        airoha_vxlan_fixed_port(cfg->port_min, cfg->port_max);
}

static unsigned int airoha_vxlan_return_flow_oif(const struct flow_offload *flow)
{
 const struct flow_offload_tuple *t = &flow->tuplehash[FLOW_OFFLOAD_DIR_REPLY].tuple;

 if (t->xmit_type == FLOW_OFFLOAD_XMIT_DIRECT)
  return t->out.ifidx;
 if (t->xmit_type == FLOW_OFFLOAD_XMIT_NEIGH)
  return t->ifidx;
 return 0;
}

/* Typed NFT flowtable hooks own their priv pointer under the network RCU
 * read section. Re-lookup the actual live flow on every injection; a cached
 * IPS_OFFLOAD flag alone cannot distinguish removal/replacement of a table.
 */
static struct flow_offload *
airoha_vxlan_return_flow_lookup(struct airoha_vxlan *v, struct net_device *idev,
                               struct nf_conn *ct,
                               const struct airoha_foe_ipv4_tuple *key,
                               unsigned int len, struct nf_flowtable **table)
{
 struct flow_offload_tuple tuple = {
  .src_v4.s_addr = htonl(key->src_ip), .dst_v4.s_addr = htonl(key->dest_ip),
  .src_port = htons(key->src_port), .dst_port = htons(key->dest_port),
  .iifidx = idev->ifindex, .l3proto = NFPROTO_IPV4, .l4proto = IPPROTO_UDP,
 };
 const struct nf_hook_entries *entries;
 struct nf_hook_ops **ops;
 struct flow_offload_tuple_rhash *found;
 struct flow_offload *flow, *match = NULL;
 unsigned int i;

 RCU_LOCKDEP_WARN(!rcu_read_lock_held(), "VXLAN return flow lookup without RCU");
 WRITE_ONCE(v->ret.flow_stage, 1);
 if (!v->ret.lookup)
  return NULL;
 entries = rcu_dereference(idev->nf_hooks_ingress);
 if (!entries)
  return NULL;
 WRITE_ONCE(v->ret.flow_stage, 2);
 ops = nf_hook_entries_get_hook_ops(entries);
 for (i = 0; i < entries->num_hook_entries; i++) {
  if (ops[i]->hook_ops_type != NF_HOOK_OP_NFT_FT || ops[i]->priority != 0 ||
      !entries->hooks[i].priv)
   continue;
  WRITE_ONCE(v->ret.flow_stage, 3);
  found = v->ret.lookup(entries->hooks[i].priv, &tuple);
  if (found)
   WRITE_ONCE(v->ret.flow_stage, 4);
  if (!found || found->tuple.dir != FLOW_OFFLOAD_DIR_REPLY ||
      found->tuple.mtu < len || found->tuple.dscp)
   continue;
  flow = container_of(found, struct flow_offload, tuplehash[FLOW_OFFLOAD_DIR_REPLY]);
  /* bridge_path describes a routed LAN bridge traversal too. It does not
   * make this a bridge-only flow; the actual flow type is authoritative.
   */
  if (!airoha_vxlan_return_route_profile(flow->type == NF_FLOW_OFFLOAD_ROUTE,
       found->tuple.encap_num, found->tuple.bridge_vlan, found->tuple.port_vlans) ||
      !airoha_vxlan_return_flow_oif(flow) || flow->ct != ct ||
      !test_bit(NF_FLOW_SNAT, &flow->flags) || test_bit(NF_FLOW_DNAT, &flow->flags) ||
      test_bit(NF_FLOW_TEARDOWN, &flow->flags) || test_bit(NF_FLOW_CLOSING, &flow->flags) ||
      (__s32)(READ_ONCE(flow->timeout) - (u32)jiffies) <= 0)
   continue;
  WRITE_ONCE(v->ret.flow_stage, 5);
  if (match)
   return NULL; /* Multiple flowtables must not compete for one lease. */
  match = flow;
  *table = entries->hooks[i].priv;
 }
 return match;
}

static bool airoha_vxlan_return_key_equal(const struct airoha_foe_ipv4_tuple *a,
                                        const struct airoha_foe_ipv4_tuple *b)
{
 return a->src_ip == b->src_ip && a->dest_ip == b->dest_ip && a->ports == b->ports;
}

/* No allocator, neighbour lock or sleeping operation under ppe_lock. */
static bool airoha_vxlan_return_unbind(struct airoha_vxlan *v,
                                     struct airoha_return_flow *f)
{
 struct airoha_foe_entry zero = {}, *hwe;
 int err;

 lockdep_assert_held(&ppe_lock);
 if (f->hash == 0xffff)
  return true;
 err = airoha_ppe_foe_commit_entry(v->ppe, &zero, f->hash, true);
 hwe = err ? NULL : airoha_ppe_foe_get_entry_locked(v->ppe, f->hash);
 if (!hwe || (hwe->ib1 & AIROHA_FOE_IB1_BIND_STATE)) {
  atomic64_inc(&v->ret.counters[RETURN_HW_ERROR]);
  airoha_vxlan_fail_closed(v);
  return false;
 }
 f->hash = 0xffff;
 f->pending = false;
 return true;
}

/* A deleted CT may be recreated with a new NAT port while the asynchronous
 * native flowtable callback still has its old encapsulation entry. Retire
 * that related forward shadow too, so it cannot keep transmitting old NAT.
 */
static void airoha_vxlan_return_retire_forward(struct airoha_vxlan *v,
                                             struct airoha_return_flow *f)
{
 const struct nf_conntrack_tuple *orig = &f->ct->tuplehash[IP_CT_DIR_ORIGINAL].tuple;
 struct airoha_flow_table_entry *e, *tmp;

 lockdep_assert_held(&ppe_lock);
 list_for_each_entry_safe(e, tmp, &v->flows, vxlan_node) {
  const struct airoha_foe_ipv4_tuple *key = &e->data.ipv4.orig_tuple;

  if (!airoha_vxlan_return_related_orig(key->src_ip, key->dest_ip,
       key->src_port, key->dest_port, ntohl(orig->src.u3.ip),
       ntohl(orig->dst.u3.ip), ntohs(orig->src.u.udp.port), ntohs(orig->dst.u.udp.port)))
   continue;
  hlist_del_init(&e->list);
  e->vxlan_stale = true;
  airoha_vxlan_release(v->ppe, e);
 }
}

static void airoha_vxlan_return_flush_locked(struct airoha_vxlan *v)
{
 struct airoha_return_flow *f;

 lockdep_assert_held(&ppe_lock);
 v->ret.epoch++;
 list_for_each_entry(f, &v->ret.flows, node) {
  f->stale = true;
  airoha_vxlan_return_unbind(v, f);
  airoha_vxlan_return_retire_forward(v, f);
 }
}

static unsigned int airoha_vxlan_return_post(void *priv, struct sk_buff *skb,
                                           const struct nf_hook_state *state)
{
 struct airoha_vxlan *v = priv;
 struct airoha_return_flow *f, *candidate;
 const struct nf_conntrack_tuple *orig, *reply;
 struct airoha_foe_ipv4_tuple key;
 enum ip_conntrack_info info;
 struct net_device *idev;
 struct nf_conn *ct;
 struct nf_flowtable *flowtable;
 struct flow_offload *flow;
 const u8 *p;
 u8 buf[28];
 unsigned int count = 0, offset;

 WRITE_ONCE(v->ret.post_count, READ_ONCE(v->ret.post_count) + 1);
 WRITE_ONCE(v->ret.post_stage, 1);
 WRITE_ONCE(v->ret.post_iif, skb->skb_iif);
 if (!READ_ONCE(v->ret.enabled) || !state->out || skb->mark ||
     skb_is_gso(skb) || skb_vlan_tag_present(skb) ||
     !airoha_vxlan_return_domain_ok(v))
  return NF_ACCEPT;
 WRITE_ONCE(v->ret.post_stage, 2);
 ct = nf_ct_get(skb, &info);
 WRITE_ONCE(v->ret.post_status, ct ? READ_ONCE(ct->status) : 0);
 if (!ct || CTINFO2DIR(info) != IP_CT_DIR_REPLY ||
     !airoha_vxlan_return_ct_ok(v, ct))
  return NF_ACCEPT;
 WRITE_ONCE(v->ret.post_stage, 3);
 orig = &ct->tuplehash[IP_CT_DIR_ORIGINAL].tuple;
 reply = &ct->tuplehash[IP_CT_DIR_REPLY].tuple;
 offset = skb_network_offset(skb);
 p = skb_header_pointer(skb, offset, sizeof(buf), buf);
 if (!p || !airoha_vxlan_return_packet_ok(p, sizeof(buf), skb->len - offset,
        ntohl(reply->src.u3.ip), ntohl(orig->src.u3.ip),
        ntohs(reply->src.u.udp.port), ntohs(orig->src.u.udp.port)))
  return NF_ACCEPT;
 WRITE_ONCE(v->ret.post_stage, 4);
 idev = dev_get_by_index_rcu(&init_net, skb->skb_iif);
 if (!idev || !netif_is_vxlan(idev))
  return NF_ACCEPT;
 WRITE_ONCE(v->ret.post_stage, 5);
 key.src_ip = ntohl(reply->src.u3.ip);
 key.dest_ip = ntohl(reply->dst.u3.ip);
 key.src_port = ntohs(reply->src.u.udp.port);
 key.dest_port = ntohs(reply->dst.u.udp.port);
 flow = airoha_vxlan_return_flow_lookup(v, idev, ct, &key, skb->len - offset, &flowtable);
 if (!flow)
  return NF_ACCEPT;
 WRITE_ONCE(v->ret.post_stage, 6);
 candidate = kzalloc(sizeof(*candidate), GFP_ATOMIC);
 if (!candidate)
  return NF_ACCEPT;
 spin_lock_bh(&ppe_lock);
 list_for_each_entry(f, &v->ret.flows, node) {
  count++;
  if (!f->stale && f->ct == ct && f->idev == idev) {
   kfree(candidate);
   spin_unlock_bh(&ppe_lock);
   return NF_ACCEPT;
  }
  if (!f->stale && airoha_vxlan_return_key_equal(&f->key, &key)) {
   /* A referenced old CT cannot ABA into a new connection identity. */
   f->stale = true;
   airoha_vxlan_return_unbind(v, f);
   atomic64_inc(&v->ret.counters[RETURN_COLLISION]);
   kfree(candidate);
   spin_unlock_bh(&ppe_lock);
   mod_delayed_work(system_wq, &v->ret.work, 0);
   return NF_ACCEPT;
  }
 }
 if (count >= AIROHA_RETURN_MAX_FLOWS || !v->ret.enabled ||
     !airoha_vxlan_return_ct_ok(v, ct)) {
  kfree(candidate);
  spin_unlock_bh(&ppe_lock);
  return NF_ACCEPT;
 }
 candidate->flow_oif = airoha_vxlan_return_flow_oif(flow);
 candidate->ct = ct;
 nf_conntrack_get(&ct->ct_general);
 candidate->idev = idev;
 candidate->odev = state->out;
 dev_hold(idev);
 dev_hold(state->out);
 candidate->key = key;
 candidate->data.v4.src_addr = reply->src.u3.ip;
 candidate->data.v4.dst_addr = orig->src.u3.ip;
 candidate->data.src_port = reply->src.u.udp.port;
 candidate->data.dst_port = orig->src.u.udp.port;
 candidate->lease.ifindex = idev->ifindex;
 candidate->lease.vni = ntohl(READ_ONCE(((struct vxlan_dev *)netdev_priv(idev))->cfg.vni));
 candidate->lease.epoch = v->ret.epoch;
 candidate->lease.cookie = (unsigned long)ct;
 candidate->id = ++v->ret.next_id;
 candidate->hash = 0xffff;
 candidate->seen = jiffies;
 list_add_tail(&candidate->node, &v->ret.flows);
 atomic64_inc(&v->ret.counters[RETURN_CANDIDATE]);
 spin_unlock_bh(&ppe_lock);
 mod_delayed_work(system_wq, &v->ret.work, 0);
 return NF_ACCEPT;
}

static int airoha_vxlan_return_prepare_flow(struct airoha_vxlan *v,
                                          struct airoha_return_flow *f)
{
 struct airoha_gdm_dev *egress = NULL;
 struct airoha_foe_entry entry;
 struct airoha_flow_data data = f->data;
 struct flowi4 fl4 = {
  .flowi4_oif = f->odev->ifindex, .flowi4_flags = FLOWI_FLAG_ANYSRC,
  .flowi4_proto = IPPROTO_UDP, .saddr = data.v4.src_addr,
  .daddr = data.v4.dst_addr, .fl4_sport = data.src_port, .fl4_dport = data.dst_port,
 };
 struct neighbour *neigh;
 struct net_device *portdev;
 struct rtable *rt;
 struct nf_flowtable *flowtable;
 struct flow_offload *flow;
 bool flow_live;
 int err = -EOPNOTSUPP;

 ASSERT_RTNL();
 rcu_read_lock();
 flow = airoha_vxlan_return_flow_lookup(v, f->idev, f->ct, &f->key, 28, &flowtable);
 flow_live = flow && airoha_vxlan_return_flow_oif(flow) == f->flow_oif;
 rcu_read_unlock();
 if (!flow_live)
  return -EAGAIN;
 if (!airoha_vxlan_return_vdev_ok(f->idev, htonl(f->lease.vni)) ||
     !netif_running(f->odev) ||
     (v->ret.vdev && (v->ret.vdev != f->idev ||
                     v->ret.vni != htonl(f->lease.vni))))
  return -EOPNOTSUPP;
 rt = ip_route_output_key(&init_net, &fl4);
 if (IS_ERR(rt))
  return PTR_ERR(rt);
 if (rt->rt_type != RTN_UNICAST || rt->dst.dev != f->odev ||
     rt->dst.lwtstate || dst_xfrm(&rt->dst))
  goto out;
 neigh = dst_neigh_lookup(&rt->dst, &fl4.daddr);
 if (!neigh)
  goto out;
 read_lock_bh(&neigh->lock);
 if (!neigh->dead && (neigh->nud_state & NUD_VALID) &&
     neigh->tbl->family == AF_INET && is_valid_ether_addr(neigh->ha)) {
  ether_addr_copy(data.eth.h_dest, neigh->ha);
  ether_addr_copy(data.eth.h_source, f->odev->dev_addr);
  err = 0;
 }
 read_unlock_bh(&neigh->lock);
 neigh_release(neigh);
 if (err)
  goto out;
 portdev = airoha_ppe_resolve_bridge_port(f->odev, &data);
 if ((portdev ? portdev->ifindex : f->odev->ifindex) != f->flow_oif) {
  if (portdev)
   dev_put(portdev);
  err = -EAGAIN;
  goto out;
 }
 if (portdev)
  dev_put(portdev);
 err = airoha_ppe_foe_entry_prepare(v->ppe->eth, &entry, f->odev,
          PPE_PKT_TYPE_IPV4_HNAPT, &data, IPPROTO_UDP, 0, &egress, false);
 if (err)
  goto out;
 if (!egress || egress->port->id != AIROHA_GDM1_IDX ||
     !airoha_is_lan_gdm_dev(egress) ||
     FIELD_GET(AIROHA_FOE_IB2_PSE_PORT, entry.ipv4.ib2) != FE_PSE_PORT_GDM1) {
  err = -EOPNOTSUPP;
  goto out;
 }
 entry.ipv4.orig_tuple = f->key;
 entry.ipv4.new_tuple.src_ip = ntohl(data.v4.src_addr);
 entry.ipv4.new_tuple.dest_ip = ntohl(data.v4.dst_addr);
 entry.ipv4.new_tuple.src_port = ntohs(data.src_port);
 entry.ipv4.new_tuple.dest_port = ntohs(data.dst_port);
 if (!v->ret.ingress_registered) {
  v->ret.ingress = (struct nf_hook_ops) {
   .hook = airoha_vxlan_return_rx, .priv = v,
   .pf = NFPROTO_NETDEV, .hooknum = NF_NETDEV_INGRESS,
   .priority = -1, .dev = f->idev,
  };
  err = nf_register_net_hook(&init_net, &v->ret.ingress);
  if (err)
   goto out;
  dev_hold(f->idev);
  v->ret.vdev = f->idev;
  v->ret.vni = htonl(f->lease.vni);
  v->ret.owner = egress;
  v->ret.ingress_registered = true;
 }
 spin_lock_bh(&ppe_lock);
 if (f->stale || f->lease.epoch != v->ret.epoch ||
     !airoha_vxlan_return_ct_ok(v, f->ct)) {
  err = -EAGAIN;
 } else {
  f->hwe = entry;
  f->data.eth = data.eth;
  f->ready = true;
  atomic64_inc(&v->ret.counters[RETURN_READY]);
 }
 spin_unlock_bh(&ppe_lock);
out:
 ip_rt_put(rt);
 return err;
}

static void airoha_vxlan_return_free(struct airoha_return_flow *f)
{
 nf_conntrack_put(&f->ct->ct_general);
 dev_put(f->idev);
 dev_put(f->odev);
 kfree(f);
}

static void airoha_vxlan_return_work(struct work_struct *work)
{
 struct airoha_vxlan_return *r = container_of(to_delayed_work(work),
                                            struct airoha_vxlan_return, work);
 struct airoha_vxlan *v = container_of(r, struct airoha_vxlan, ret);
 struct airoha_return_flow *f, *tmp, *prepare;
 LIST_HEAD(garbage);
 bool again;
 int err;

 if (!rtnl_trylock()) {
  if (!READ_ONCE(v->stopping))
   mod_delayed_work(system_wq, &r->work, HZ / 10);
  return;
 }
 mutex_lock(&flow_offload_mutex);
 for (;;) {
  prepare = NULL;
  spin_lock_bh(&ppe_lock);
  list_for_each_entry_safe(f, tmp, &r->flows, node) {
   if (!r->enabled || v->stopping || f->stale ||
       f->lease.epoch != v->ret.epoch || !airoha_vxlan_return_ct_ok(v, f->ct) ||
       time_after(jiffies, f->seen + AIROHA_RETURN_IDLE) ||
       !airoha_vxlan_return_vdev_ok(f->idev, htonl(f->lease.vni))) {
    f->stale = true;
    airoha_vxlan_return_unbind(v, f);
    airoha_vxlan_return_retire_forward(v, f);
    list_move_tail(&f->node, &garbage);
    atomic64_inc(&r->counters[RETURN_INVALIDATED]);
   } else if (!f->ready && !prepare) {
    prepare = f;
   }
  }
  spin_unlock_bh(&ppe_lock);
  if (r->ingress_registered &&
      (!r->enabled || v->stopping ||
       !airoha_vxlan_return_vdev_ok(r->vdev, r->vni))) {
   nf_unregister_net_hook(&init_net, &r->ingress);
   r->ingress_registered = false;
   dev_put(r->vdev);
   r->vdev = NULL;
   r->owner = NULL;
  }
  if (!prepare)
   break;
  err = airoha_vxlan_return_prepare_flow(v, prepare);
  if (err) {
   spin_lock_bh(&ppe_lock);
   prepare->stale = true;
   atomic64_inc(&r->counters[RETURN_REJECT]);
   spin_unlock_bh(&ppe_lock);
  }
 }
 again = r->enabled && !v->stopping;
 mutex_unlock(&flow_offload_mutex);
 rtnl_unlock();
 list_for_each_entry_safe(f, tmp, &garbage, node) {
  list_del(&f->node);
  airoha_vxlan_return_free(f);
 }
 if (again)
  mod_delayed_work(system_wq, &r->work, HZ);
}

static int airoha_vxlan_return_start(struct airoha_vxlan *v, bool observe)
{
 int err;

 lockdep_assert_held(&flow_offload_mutex);
 if (!v->ret.lookup)
  v->ret.lookup = (void *)__symbol_get("flow_offload_lookup");
 if (!v->ret.refresh)
  v->ret.refresh = (void *)__symbol_get("flow_offload_refresh");
 if (!v->ret.lookup || !v->ret.refresh)
  return -EOPNOTSUPP;
 if (!airoha_vxlan_return_domain_ok(v) || !v->probe.isolated)
  return -EOPNOTSUPP;
 if (!v->ret.post_registered) {
  v->ret.post = (struct nf_hook_ops) {
   .hook = airoha_vxlan_return_post, .priv = v,
   .pf = NFPROTO_IPV4, .hooknum = NF_INET_POST_ROUTING,
   .priority = NF_IP_PRI_CONNTRACK_CONFIRM - 1,
  };
  err = nf_register_net_hook(&init_net, &v->ret.post);
  if (err)
   return err;
  v->ret.post_registered = true;
 }
 WRITE_ONCE(v->ret.observe, observe);
 WRITE_ONCE(v->ret.enabled, true);
 mod_delayed_work(system_wq, &v->ret.work, 0);
 return 0;
}

static void airoha_vxlan_return_stop(struct airoha_vxlan *v)
{
 lockdep_assert_held(&flow_offload_mutex);
 WRITE_ONCE(v->ret.enabled, false);
 if (v->ret.post_registered) {
  nf_unregister_net_hook(&init_net, &v->ret.post);
  v->ret.post_registered = false;
 }
 spin_lock_bh(&ppe_lock);
 airoha_vxlan_return_flush_locked(v);
 spin_unlock_bh(&ppe_lock);
 mod_delayed_work(system_wq, &v->ret.work, 0);
}

static void airoha_vxlan_return_init(struct airoha_vxlan *v)
{
 v->ret.epoch = 1;
 INIT_LIST_HEAD(&v->ret.flows);
 INIT_DELAYED_WORK(&v->ret.work, airoha_vxlan_return_work);
}

static void airoha_vxlan_return_fini(struct airoha_vxlan *v)
{
 struct airoha_return_flow *f, *tmp;
 LIST_HEAD(garbage);

 WRITE_ONCE(v->ret.enabled, false);
 if (v->ret.post_registered)
  nf_unregister_net_hook(&init_net, &v->ret.post);
 cancel_delayed_work_sync(&v->ret.work);
 if (v->ret.ingress_registered) {
  nf_unregister_net_hook(&init_net, &v->ret.ingress);
  dev_put(v->ret.vdev);
 }
 spin_lock_bh(&ppe_lock);
 airoha_vxlan_return_flush_locked(v);
 /* Notifier and already-entered DMA readers use ppe_lock too. Detach
  * the shared list before dropping it; release references afterwards.
  */
 list_splice_init(&v->ret.flows, &garbage);
 spin_unlock_bh(&ppe_lock);
 list_for_each_entry_safe(f, tmp, &garbage, node) {
  list_del(&f->node);
  airoha_vxlan_return_free(f);
 }
 if (v->ret.lookup)
  __symbol_put("flow_offload_lookup");
 if (v->ret.refresh)
  __symbol_put("flow_offload_refresh");
}

static int airoha_vxlan_return_show(struct seq_file *m, void *unused)
{
 static const char * const names[] = {"candidate", "ready", "sent", "learn", "bound",
  "fallback", "invalidated", "reject", "collision", "hw_error"};
 struct airoha_ppe *ppe = m->private;
 struct airoha_vxlan *v = ppe->vxlan;
 struct airoha_return_flow *f;
 unsigned int i;

 if (!v)
  return -ENODEV;
 for (i = 0; i < RETURN_COUNTERS; i++)
  seq_printf(m, "%s %lld\n", names[i], atomic64_read(&v->ret.counters[i]));
 seq_printf(m, "dma_count %u stage %u msg %08x len %u bytes %*phN\n",
  READ_ONCE(v->ret.dma_count), READ_ONCE(v->ret.dma_stage), READ_ONCE(v->ret.dma_msg),
  READ_ONCE(v->ret.dma_len), (int)sizeof(v->ret.dma_bytes), v->ret.dma_bytes);
 seq_printf(m, "post_count %u post_stage %u post_iif %u post_status %x flow_stage %u\n",
  READ_ONCE(v->ret.post_count), READ_ONCE(v->ret.post_stage), READ_ONCE(v->ret.post_iif),
  READ_ONCE(v->ret.post_status), READ_ONCE(v->ret.flow_stage));
 spin_lock_bh(&ppe_lock);
 seq_printf(m, "enabled %u observe %u ifindex %u vni %u epoch %u\n",
  v->ret.enabled, v->ret.observe, v->ret.vdev ? v->ret.vdev->ifindex : 0,
  ntohl(v->ret.vni), v->ret.epoch);
 list_for_each_entry(f, &v->ret.flows, node)
  seq_printf(m, "flow %u ifindex %u vni %u epoch %u hash %x ready %u stale %u ct_status %lx key %08x:%u->%08x:%u new %08x:%u\n",
   f->id, f->lease.ifindex, f->lease.vni, f->lease.epoch, f->hash,
   f->ready, f->stale, READ_ONCE(f->ct->status), f->key.src_ip, f->key.src_port,
   f->key.dest_ip, f->key.dest_port, ntohl(f->data.v4.dst_addr), ntohs(f->data.dst_port));
 spin_unlock_bh(&ppe_lock);
 return 0;
}
DEFINE_SHOW_ATTRIBUTE(airoha_vxlan_return);
