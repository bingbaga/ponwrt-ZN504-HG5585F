#include "airoha_vxlan_return_domain.h"
/* SPDX-License-Identifier: GPL-2.0-only */
/* Private extension, included only by airoha_ppe.c after its FOE helpers. */
#include <linux/module.h>
#include <linux/rtnetlink.h>
#include <net/fib_notifier.h>
#include <net/netevent.h>
#include <net/neighbour.h>
#include <net/dst_metadata.h>
#include <net/switchdev.h>
#include <net/vxlan.h>
#include "airoha_vxlan_policy.h"
#include "airoha_vxlan_table.h"
#include "airoha_vxlan_decap.h"
#include "airoha_vxlan_return_state.h"
#include "airoha_return_tunnel_impl.h"

static bool vxlan_encap;
module_param(vxlan_encap, bool, 0400);
MODULE_PARM_DESC(vxlan_encap, "Experimental AN7581 IPv4 VXLAN encapsulation (default off)");

static bool vxlan_decap_probe;
module_param(vxlan_decap_probe, bool, 0400);
MODULE_PARM_DESC(vxlan_decap_probe, "AN7581 VXLAN decapsulation lab observations (default off)");

enum airoha_vxlan_counter {
	VXLAN_RULES, VXLAN_REJECT_RULE, VXLAN_REJECT_INGRESS, VXLAN_RETRY_RTNL,
	VXLAN_REJECT_ROUTE, VXLAN_TEMPLATES, VXLAN_WRITE_ERRORS,
	VXLAN_RX_MATCH, VXLAN_RX_REJECT, VXLAN_BIND_ERRORS,
	VXLAN_NEIGH_EVENTS, VXLAN_NEIGH_FLUSHES, VXLAN_READ_ERRORS, VXLAN_COUNTERS,
};

struct airoha_vxlan {
	struct airoha_ppe *ppe;
	struct airoha_vxlan_pool pool;
	struct list_head flows;
	struct work_struct work;
	struct notifier_block netdev_nb, neigh_nb, fib_nb, fdb_nb;
	atomic64_t counters[VXLAN_COUNTERS];
	u32 epoch, table_generation;
	bool blocked, stopping, fatal, controller_failed;
	bool netdev_registered, neigh_registered, fib_registered, fdb_registered;
	struct airoha_vxlan_decap_probe probe;
	struct airoha_vxlan_return ret;
};

/* Offsets are relative to FE at 0x1fb50000. Vendor fe_core.ko writes
 * bfb5208c,88,84,80 then bfb5207c and waits for bit 31 to become SET.
 */
static u32 airoha_vxlan_table_rr(void *ctx, u32 reg)
{
	struct airoha_vxlan *v = ctx;

	return airoha_fe_rr(v->ppe->eth, reg);
}

static void airoha_vxlan_table_wr(void *ctx, u32 reg, u32 value)
{
	struct airoha_vxlan *v = ctx;

	airoha_fe_wr(v->ppe->eth, reg, value);
}

static int airoha_vxlan_table_wait(void *ctx)
{
	struct airoha_vxlan *v = ctx;
	u32 val;

	return read_poll_timeout_atomic(airoha_fe_rr, val, val & BIT(31),
					10, 1000, false, v->ppe->eth,
					VXLAN_TABLE_CTRL);
}

static int airoha_vxlan_table_read(struct airoha_vxlan *v, unsigned int slot,
				 unsigned int bank, u32 data[4])
{
	const struct airoha_vxlan_table_io io = {
		.ctx = v, .read = airoha_vxlan_table_rr,
		.write = airoha_vxlan_table_wr, .wait_done = airoha_vxlan_table_wait,
	};
	int err;

	lockdep_assert_held(&ppe_lock);
	err = airoha_vxlan_table_bank_read(&io, &v->controller_failed,
					 slot, bank, data);
	if (err)
		atomic64_inc(&v->counters[VXLAN_READ_ERRORS]);
	return err;
}

static int airoha_vxlan_write(void *ctx, unsigned int slot,
			    unsigned int bank, const u32 data[4])
{
	struct airoha_vxlan *v = ctx;
	int i, err;

	lockdep_assert_held(&ppe_lock);
	if (slot >= 64 || bank > 4)
		return -EINVAL;
	if (v->controller_failed)
		return -EIO;
	v->table_generation++;
	for (i = 0; i < 4; i++)
		airoha_fe_wr(v->ppe->eth, VXLAN_TABLE_DATA(i), data[i]);
	/* Publish all four data registers before issuing the table request. */
	wmb();
	airoha_fe_wr(v->ppe->eth, VXLAN_TABLE_CTRL,
		     (slot << 8) | (bank << 16) | 0x11);
	err = airoha_vxlan_table_wait(v);
	if (err) {
		v->controller_failed = true;
		atomic64_inc(&v->counters[VXLAN_WRITE_ERRORS]);
	}
	return err;
}

static bool airoha_vxlan_faulted(struct airoha_ppe *ppe)
{
	return ppe->vxlan && READ_ONCE(ppe->vxlan->fatal);
}

static bool airoha_vxlan_probe_isolated(struct airoha_ppe *ppe)
{
	return airoha_vxlan_return_isolated(
		READ_ONCE(ppe->eth->vxlan_return_reserved),
		ppe->vxlan && READ_ONCE(ppe->vxlan->probe.isolated));
}

/* If invalidation cannot be confirmed, stop PPE and prohibit automatic
 * reinitialization. A live FOE must never see a recycled tunnel template.
 */
static void airoha_vxlan_fail_closed(struct airoha_vxlan *v)
{
	int i;

	v->fatal = true;
	for (i = 0; i < v->ppe->eth->soc->num_ppe; i++)
		airoha_fe_clear(v->ppe->eth, REG_PPE_GLO_CFG(i),
				PPE_GLO_CFG_EN_MASK);
	WRITE_ONCE(v->ppe->hw_initialized, false);
}

static void airoha_vxlan_bind_failed(struct airoha_ppe *ppe)
{
	atomic64_inc(&ppe->vxlan->counters[VXLAN_BIND_ERRORS]);
	airoha_vxlan_fail_closed(ppe->vxlan);
}

static bool airoha_vxlan_rx_match(struct airoha_ppe *ppe,
				 struct airoha_flow_table_entry *e,
				 struct sk_buff *skb, bool rx_wlan)
{
	struct airoha_vxlan_rx_context rx = {};
	struct airoha_vxlan *v = ppe->vxlan;
	struct metadata_dst *md;
	struct airoha_gdm_dev *gdm;
	const struct ethhdr *eth;
	u8 buffer[40], *header;
	u32 header_len;
	u8 proto;

	if (!e->vxlan_slot)
		return true;
	if (rx_wlan || !skb->dev || skb_vlan_tag_present(skb) || skb->mark ||
	    !skb_mac_header_was_set(skb) ||
	    skb_mac_header(skb) < skb->head ||
	    skb_mac_header(skb) + ETH_HLEN != skb->data)
		goto reject;
	rx.ifindex = skb->dev->ifindex;
	rx.skb_protocol = ntohs(skb->protocol);
	eth = eth_hdr(skb);
	rx.frame_protocol = ntohs(eth->h_proto);
	md = skb_metadata_dst(skb);
	if (md) {
		if (md->type != METADATA_HW_PORT_MUX)
			goto reject;
		rx.hw_port_mux = true;
		rx.port = md->u.port_info.port_id;
		gdm = netdev_priv(skb->dev);
		if (airoha_is_valid_gdm_dev(ppe->eth, gdm) &&
		    rx.port < ARRAY_SIZE(gdm->port->dsa_meta))
			rx.metadata_owned = md == gdm->port->dsa_meta[rx.port];
	}
	if (!airoha_vxlan_ingress_match(&e->vxlan_ingress, &rx))
		goto reject;
	proto = e->data.ib1 & AIROHA_FOE_IB1_BIND_UDP ? IPPROTO_UDP : IPPROTO_TCP;
	header_len = proto == IPPROTO_TCP ? 40 : 28;
	header = skb_header_pointer(skb, 0, header_len, buffer);
	if (!header)
		goto reject;
	if (!airoha_vxlan_ipv4_match(header, header_len, skb->len,
				    e->data.ipv4.orig_tuple.src_ip,
				    e->data.ipv4.orig_tuple.dest_ip,
				    e->data.ipv4.orig_tuple.src_port,
				    e->data.ipv4.orig_tuple.dest_port, proto))
		goto reject;
	atomic64_inc(&v->counters[VXLAN_RX_MATCH]);
	return true;
reject:
	atomic64_inc(&v->counters[VXLAN_RX_REJECT]);
	return false;
}

/* One software flow can bind more than one learned hash. Scan every shadow
 * FOE, not merely e->hash, before releasing the last template reference.
 * slot == 0 invalidates all slots owned by this extension.
 */
static bool airoha_vxlan_invalidate(struct airoha_vxlan *v, unsigned int slot)
{
	struct airoha_ppe *ppe = v->ppe;
	struct airoha_foe_entry *hwe = ppe->foe;
	u32 count = airoha_ppe_get_total_num_entries(ppe);
	unsigned int i;
	bool safe = !v->fatal;

	lockdep_assert_held(&ppe_lock);
	for (i = 0; i < count; i++) {
		struct airoha_foe_entry entry;
		u32 type = FIELD_GET(AIROHA_FOE_IB1_BIND_PACKET_TYPE, hwe[i].ib1);
		u32 id = FIELD_GET(AIROHA_FOE_TUNNEL_ID, hwe[i].ipv4.data);

		if (type > PPE_PKT_TYPE_IPV4_ROUTE ||
		    !(hwe[i].ipv4.data & AIROHA_FOE_TUNNEL) ||
		    id < 32 || id > 63 || (slot && id != slot))
			continue;
		memcpy(&entry, &hwe[i], sizeof(entry));
		entry.ib1 &= ~AIROHA_FOE_IB1_BIND_STATE;
		if (ppe->hw_initialized &&
		    airoha_ppe_foe_commit_entry(ppe, &entry, i, false)) {
			safe = false;
			airoha_vxlan_fail_closed(v);
		}
	}
	return safe;
}

static bool airoha_vxlan_live(struct airoha_ppe *ppe,
			      struct airoha_flow_table_entry *e)
{
	if (!e->vxlan_slot)
		return !e->vxlan_stale;
	return !ppe->vxlan->blocked && !ppe->vxlan->stopping &&
	       !ppe->vxlan->fatal;
}

static void airoha_vxlan_release(struct airoha_ppe *ppe,
			       struct airoha_flow_table_entry *e)
{
	struct airoha_vxlan *v = ppe->vxlan;
	bool safe;

	lockdep_assert_held(&ppe_lock);
	if (!e->vxlan_slot)
		return;
	safe = airoha_vxlan_invalidate(v, e->vxlan_slot);
	airoha_vxlan_slot_put(&v->pool, e->vxlan_slot, safe,
			      airoha_vxlan_write, v);
	list_del_init(&e->vxlan_node);
	e->vxlan_slot = 0;
	e->hash = 0xffff;
}

static void airoha_vxlan_flush(struct airoha_vxlan *v)
{
	struct airoha_flow_table_entry *e, *tmp;
	bool safe;

	spin_lock_bh(&ppe_lock);
	v->blocked = true;
	v->epoch++;
	airoha_vxlan_return_flush_locked(v);
	/* Remove templates from lookup BEFORE invalidating their hardware copies. */
	list_for_each_entry(e, &v->flows, vxlan_node) {
		hlist_del_init(&e->list);
		e->vxlan_stale = true;
		e->hash = 0xffff;
	}
	safe = airoha_vxlan_invalidate(v, 0);
	list_for_each_entry_safe(e, tmp, &v->flows, vxlan_node) {
		airoha_vxlan_slot_put(&v->pool, e->vxlan_slot, safe,
				      airoha_vxlan_write, v);
		e->vxlan_slot = 0;
		list_del_init(&e->vxlan_node);
	}
	spin_unlock_bh(&ppe_lock);
}

static void airoha_vxlan_work(struct work_struct *work)
{
	struct airoha_vxlan *v = container_of(work, struct airoha_vxlan, work);

	/* FIB/FDB notifications can precede mutation. Wait until RTNL writers
	 * finish before accepting another snapshot. Admission uses rtnl_trylock
	 * while holding flow_offload_mutex, so it cannot deadlock this order.
	 */
	rtnl_lock();
	mutex_lock(&flow_offload_mutex);
	airoha_vxlan_flush(v);
	spin_lock_bh(&ppe_lock);
	if (!v->stopping)
		v->blocked = false;
	spin_unlock_bh(&ppe_lock);
	mutex_unlock(&flow_offload_mutex);
	rtnl_unlock();
}

static void airoha_vxlan_changed(struct airoha_vxlan *v)
{
	airoha_vxlan_flush(v);
	if (!READ_ONCE(v->stopping))
		schedule_work(&v->work);
}

static int airoha_vxlan_netdev_event(struct notifier_block *nb,
				   unsigned long event, void *ptr)
{
	struct airoha_vxlan *v = container_of(nb, struct airoha_vxlan, netdev_nb);

	switch (event) {
	case NETDEV_DOWN:
	case NETDEV_UNREGISTER:
	case NETDEV_CHANGE:
	case NETDEV_CHANGEADDR:
	case NETDEV_CHANGEMTU:
	case NETDEV_CHANGEUPPER:
	case NETDEV_CHANGEINFODATA:
		airoha_vxlan_changed(v);
		break;
	}
	return NOTIFY_DONE;
}

static int airoha_vxlan_neigh_event(struct notifier_block *nb,
				  unsigned long event, void *ptr)
{
	struct airoha_vxlan *v = container_of(nb, struct airoha_vxlan, neigh_nb);

	struct airoha_vxlan_neigh_key key;
	struct airoha_flow_table_entry *e;
	struct airoha_return_flow *ret;
	struct neighbour *neigh = ptr;
	bool valid, changed = false;

	if (event == NETEVENT_REDIRECT) {
		airoha_vxlan_changed(v);
		return NOTIFY_DONE;
	}
	if (event != NETEVENT_NEIGH_UPDATE || neigh->tbl->family != AF_INET ||
	    !net_eq(dev_net(neigh->dev), &init_net))
		return NOTIFY_DONE;

	/* Snapshot before taking ppe_lock; never invert neighbour/PPE locks. */
	read_lock_bh(&neigh->lock);
	key.ifindex = neigh->dev->ifindex;
	memcpy(&key.addr, neigh->primary_key, sizeof(key.addr));
	ether_addr_copy(key.mac, neigh->ha);
	valid = !neigh->dead && (neigh->nud_state & NUD_VALID);
	read_unlock_bh(&neigh->lock);

	atomic64_inc(&v->counters[VXLAN_NEIGH_EVENTS]);
	spin_lock_bh(&ppe_lock);
	/* Even an event with no active dependency advances the admission epoch:
	 * it can race a ticket between the RTNL snapshot and attach.
	 */
	v->epoch++;
	list_for_each_entry(e, &v->flows, vxlan_node) {
		if (airoha_vxlan_neigh_changed(&e->vxlan_neigh, e->vxlan_ifindex,
					      e->vxlan_inner_mac, &key, valid)) {
			changed = true;
			break;
		}
	}
	list_for_each_entry(ret, &v->ret.flows, node) {
		if (!ret->stale && ret->ready &&
		    airoha_vxlan_return_neighbour_changed(ret->odev->ifindex,
			ret->data.v4.dst_addr, key.ifindex, key.addr, valid,
			ether_addr_equal(ret->data.eth.h_dest, key.mac))) {
			changed = true;
			break;
		}
	}
	spin_unlock_bh(&ppe_lock);
	if (changed) {
		atomic64_inc(&v->counters[VXLAN_NEIGH_FLUSHES]);
		airoha_vxlan_changed(v);
	}
	return NOTIFY_DONE;
}

static int airoha_vxlan_fib_event(struct notifier_block *nb,
				unsigned long event, void *ptr)
{
	struct airoha_vxlan *v = container_of(nb, struct airoha_vxlan, fib_nb);

	airoha_vxlan_changed(v);
	return NOTIFY_DONE;
}

static int airoha_vxlan_fdb_event(struct notifier_block *nb,
				unsigned long event, void *ptr)
{
	struct airoha_vxlan *v = container_of(nb, struct airoha_vxlan, fdb_nb);

	if (event == SWITCHDEV_VXLAN_FDB_ADD_TO_DEVICE ||
	    event == SWITCHDEV_VXLAN_FDB_DEL_TO_DEVICE ||
	    event == SWITCHDEV_FDB_ADD_TO_DEVICE ||
	    event == SWITCHDEV_FDB_DEL_TO_DEVICE)
		airoha_vxlan_changed(v);
	return NOTIFY_DONE;
}

struct airoha_vxlan_fdb_lookup {
	struct notifier_block nb;
	const u8 *mac;
	unsigned int exact, fallback;
	struct switchdev_notifier_vxlan_fdb_info dst, zero;
};

static int airoha_vxlan_fdb_collect(struct notifier_block *nb,
				  unsigned long event, void *ptr)
{
	struct airoha_vxlan_fdb_lookup *lookup =
		container_of(nb, struct airoha_vxlan_fdb_lookup, nb);
	struct switchdev_notifier_vxlan_fdb_info *info = ptr;

	if (ether_addr_equal(info->eth_addr, lookup->mac)) {
		lookup->dst = *info;
		lookup->exact++;
	} else if (is_zero_ether_addr(info->eth_addr)) {
		lookup->zero = *info;
		lookup->fallback++;
	}
	return NOTIFY_DONE;
}

static int airoha_vxlan_resolve(struct airoha_ppe *ppe, struct net_device *odev,
				const u8 *dmac, struct airoha_vxlan_ticket *ticket)
{
	struct vxlan_dev *vxlan = netdev_priv(odev);
	struct airoha_vxlan_encap encap = {};
	struct airoha_vxlan_fdb_lookup lookup = {
		.nb.notifier_call = airoha_vxlan_fdb_collect, .mac = dmac,
	};
	struct switchdev_notifier_vxlan_fdb_info *remote;
	int (*replay)(const struct net_device *dev, __be32 vni,
		      struct notifier_block *nb, struct netlink_ext_ack *extack);
	struct vxlan_config *cfg = &vxlan->cfg;
	struct flowi4 fl4 = {};
	struct neighbour *neigh;
	struct rtable *rt;
	int err = -EOPNOTSUPP;

	ASSERT_RTNL();
	if (!net_eq(dev_net(odev), &init_net) || !net_eq(vxlan->net, &init_net) ||
	    !netif_running(odev) || cfg->saddr.sa.sa_family != AF_INET ||
	    cfg->remote_ip.sa.sa_family != AF_INET ||
	    (cfg->flags & ~(VXLAN_F_UDP_ZERO_CSUM_TX | VXLAN_F_LOCALBYPASS)) ||
	    !(cfg->flags & VXLAN_F_UDP_ZERO_CSUM_TX) ||
	    cfg->tos || !cfg->ttl || cfg->df != VXLAN_DF_UNSET ||
	    ntohs(cfg->dst_port) != 4789 ||
	    !airoha_vxlan_fixed_port(cfg->port_min, cfg->port_max))
		return -EOPNOTSUPP;

	/* Resolve through the loaded module without linking built-in Ethernet to
	 * a modular VXLAN. Replay enumerates ALL remotes, unlike find_uc which
	 * returns only the first and could silently discard replication.
	 */
	replay = (void *)__symbol_get("vxlan_fdb_replay");
	if (!replay)
		return -EOPNOTSUPP;
	err = replay(odev, cfg->vni, &lookup.nb, NULL);
	__symbol_put("vxlan_fdb_replay");
	if (err)
		return err;
	if (lookup.exact == 1)
		remote = &lookup.dst;
	else if (!lookup.exact && lookup.fallback == 1)
		remote = &lookup.zero;
	else
		return -EOPNOTSUPP;
	if (remote->remote_ip.sa.sa_family != AF_INET ||
	    remote->remote_ip.sin.sin_addr.s_addr != cfg->remote_ip.sin.sin_addr.s_addr ||
	    (remote->remote_port && remote->remote_port != cfg->dst_port) ||
	    (remote->remote_vni && remote->remote_vni != cfg->vni) ||
	    remote->remote_ifindex != cfg->remote_ifindex)
		return -EOPNOTSUPP;

	fl4.flowi4_oif = cfg->remote_ifindex;
	fl4.flowi4_proto = IPPROTO_UDP;
	fl4.saddr = cfg->saddr.sin.sin_addr.s_addr;
	fl4.daddr = remote->remote_ip.sin.sin_addr.s_addr;
	fl4.fl4_sport = htons(cfg->port_min);
	fl4.fl4_dport = cfg->dst_port;
	rt = ip_route_output_key(&init_net, &fl4);
	if (IS_ERR(rt))
		return PTR_ERR(rt);
	if (rt->rt_type != RTN_UNICAST ||
	    rt->rt_flags & (RTCF_LOCAL | RTCF_BROADCAST | RTCF_MULTICAST) ||
	    rt->dst.lwtstate || dst_xfrm(&rt->dst) ||
	    !netif_running(rt->dst.dev) ||
	    !airoha_is_valid_gdm_dev(ppe->eth, netdev_priv(rt->dst.dev)) ||
	    test_bit(AIROHA_DEV_F_PON,
		     &((struct airoha_gdm_dev *)netdev_priv(rt->dst.dev))->flags) ||
	    odev->mtu + 50 > dst_mtu(&rt->dst)) {
		err = -EOPNOTSUPP;
		goto out_route;
	}
	neigh = dst_neigh_lookup(&rt->dst, &fl4.daddr);
	if (!neigh) {
		err = -EAGAIN;
		goto out_route;
	}
	/* IPv4 via an IPv6 next hop needs an IPv6 dependency key/notifier. */
	if (neigh->tbl->family != AF_INET) {
		neigh_release(neigh);
		err = -EOPNOTSUPP;
		goto out_route;
	}
	read_lock_bh(&neigh->lock);
	if (neigh->dead || !(neigh->nud_state & NUD_VALID)) {
		err = -EAGAIN;
	} else {
		ether_addr_copy(encap.dest_mac, neigh->ha);
		ether_addr_copy(encap.src_mac, rt->dst.dev->dev_addr);
		encap.src_ip = ntohl(fl4.saddr);
		encap.dst_ip = ntohl(fl4.daddr);
		encap.vni = ntohl(cfg->vni);
		encap.src_port = cfg->port_min;
		encap.dst_port = 4789;
		encap.ttl = cfg->ttl;
		err = airoha_vxlan_encode(&encap, ticket->words);
		if (!err) {
			ticket->neigh.ifindex = neigh->dev->ifindex;
			memcpy(&ticket->neigh.addr, neigh->primary_key,
			       sizeof(ticket->neigh.addr));
			ether_addr_copy(ticket->neigh.mac, neigh->ha);
			ticket->inner_ifindex = odev->ifindex;
			ether_addr_copy(ticket->inner_mac, dmac);
			ticket->dev = rt->dst.dev;
			dev_hold(ticket->dev);
		}
	}
	read_unlock_bh(&neigh->lock);
	neigh_release(neigh);
out_route:
	ip_rt_put(rt);
	return err;
}

/* The control plane sees a DSA user netdev; QDMA learning sees its conduit.
 * Preserve both identities and accept only the FE's own port metadata.
 */
static int airoha_vxlan_ingress_resolve(struct airoha_ppe *ppe,
				       struct net_device *idev,
				       struct airoha_vxlan_ingress *in)
{
	struct net_device *conduit = idev;
	struct airoha_gdm_dev *gdm;
#if IS_ENABLED(CONFIG_NET_DSA)
	struct dsa_port *dp;
#endif

	ASSERT_RTNL();
	if (!idev || !net_eq(dev_net(idev), &init_net) || !netif_running(idev))
		return -EOPNOTSUPP;
	in->logical_ifindex = idev->ifindex;
#if IS_ENABLED(CONFIG_NET_DSA)
	dp = dsa_port_from_netdev(idev);
	if (!IS_ERR(dp)) {
		if (!dp->cpu_dp || dp->ds->index || dp->cpu_port_in_lag || dp->lag ||
		    dp->index >= AIROHA_MAX_DSA_PORTS ||
		    !dp->cpu_dp->tag_ops || dp->cpu_dp->tag_ops->proto != DSA_TAG_PROTO_MTK)
			return -EOPNOTSUPP;
		conduit = dsa_port_to_conduit(dp);
		if (!conduit || conduit->dsa_ptr != dp->cpu_dp || dp->user != idev)
			return -EOPNOTSUPP;
		in->dsa = true;
		in->port = dp->index;
	}
#endif
	if (!in->dsa && netdev_uses_dsa(idev))
		return -EOPNOTSUPP;
	if (!net_eq(dev_net(conduit), &init_net))
		return -EOPNOTSUPP;
	gdm = netdev_priv(conduit);
	if (!airoha_is_valid_gdm_dev(ppe->eth, gdm) ||
	    test_bit(AIROHA_DEV_F_PON, &gdm->flags) ||
	    (in->dsa && !gdm->port->dsa_meta[in->port]))
		return -EOPNOTSUPP;
	in->conduit_ifindex = conduit->ifindex;
	return 0;
}

/* The netfilter action can predate our admission epoch. Re-resolve the
 * translated inner route and compare its live neighbour with that action.
 * IPv4 via IPv6 next hops are rejected on both sides of the tunnel.
 */
static int airoha_vxlan_inner_check(struct flow_rule *rule, struct net_device *odev,
				  const u8 *dmac)
{
	struct airoha_flow_data inner = {};
	struct flow_match_ipv4_addrs addrs;
	struct flow_match_ports ports;
	struct flow_match_basic basic;
	struct flow_action_entry *act;
	struct neighbour *neigh;
	struct flowi4 fl4 = {};
	struct rtable *rt;
	int i, err = 0;

	ASSERT_RTNL();
	flow_rule_match_ipv4_addrs(rule, &addrs);
	flow_rule_match_ports(rule, &ports);
	flow_rule_match_basic(rule, &basic);
	inner.v4.src_addr = addrs.key->src;
	inner.v4.dst_addr = addrs.key->dst;
	inner.src_port = ports.key->src;
	inner.dst_port = ports.key->dst;
	flow_action_for_each(i, act, &rule->action) {
		if (act->id != FLOW_ACTION_MANGLE)
			continue;
		switch (act->mangle.htype) {
		case FLOW_ACT_MANGLE_HDR_TYPE_IP4:
			err = airoha_ppe_flow_mangle_ipv4(act, &inner);
			break;
		case FLOW_ACT_MANGLE_HDR_TYPE_TCP:
		case FLOW_ACT_MANGLE_HDR_TYPE_UDP:
			err = airoha_ppe_flow_mangle_ports(act, &inner);
			break;
		case FLOW_ACT_MANGLE_HDR_TYPE_ETH:
			break;
		default:
			return -EOPNOTSUPP;
		}
		if (err)
			return err;
	}
	fl4.flowi4_oif = odev->ifindex;
	fl4.flowi4_flags = FLOWI_FLAG_ANYSRC;
	fl4.flowi4_proto = basic.key->ip_proto;
	fl4.saddr = inner.v4.src_addr;
	fl4.daddr = inner.v4.dst_addr;
	fl4.fl4_sport = inner.src_port;
	fl4.fl4_dport = inner.dst_port;
	rt = ip_route_output_key(&init_net, &fl4);
	if (IS_ERR(rt))
		return PTR_ERR(rt);
	if (rt->rt_type != RTN_UNICAST || rt->dst.dev != odev ||
	    rt->dst.lwtstate || dst_xfrm(&rt->dst)) {
		err = -EOPNOTSUPP;
		goto out;
	}
	neigh = dst_neigh_lookup(&rt->dst, &fl4.daddr);
	if (!neigh) {
		err = -EAGAIN;
		goto out;
	}
	read_lock_bh(&neigh->lock);
	if (!airoha_vxlan_neigh_usable(dmac, neigh->ha,
				      !neigh->dead && (neigh->nud_state & NUD_VALID),
				      neigh->tbl->family == AF_INET))
		err = -EAGAIN;
	read_unlock_bh(&neigh->lock);
	neigh_release(neigh);
out:
	ip_rt_put(rt);
	return err;
}

static int airoha_vxlan_prepare(struct airoha_ppe *ppe, struct flow_rule *rule,
			       struct net_device *odev,
			       struct airoha_flow_data *data,
			       struct airoha_vxlan_ticket *ticket)
{
	struct airoha_vxlan *v = ppe->vxlan;
	struct flow_match_control control;
	struct flow_match_ipv4_addrs addrs;
	struct flow_match_ports ports;
	struct flow_match_meta meta;
	struct flow_match_basic basic;
	struct flow_action_entry *act;
	int i, redirects = 0;
	struct net_device *idev;
	bool vxlan_ingress = false;
	int err;

	if (flow_rule_match_key(rule, FLOW_DISSECTOR_KEY_META)) {
		flow_rule_match_meta(rule, &meta);
		rcu_read_lock();
		idev = dev_get_by_index_rcu(&init_net, meta.key->ingress_ifindex);
		vxlan_ingress = idev && (netif_is_vxlan(idev) || airoha_return_l3_tunnel(idev));
		rcu_read_unlock();
	}
	if (airoha_vxlan_decap_must_fallback(vxlan_ingress,
					    rule->match.dissector->used_keys))
		return -EOPNOTSUPP;
	if (!odev || !netif_is_vxlan(odev))
		return 0;
	if (v)
		atomic64_inc(&v->counters[VXLAN_RULES]);
	if (!vxlan_encap || !v || READ_ONCE(v->blocked) || READ_ONCE(v->stopping) ||
	    READ_ONCE(v->fatal) || READ_ONCE(v->controller_failed) ||
	    rule->is_bridge || data->vlan.num || data->pppoe.num ||
	    !flow_rule_match_key(rule, FLOW_DISSECTOR_KEY_IPV4_ADDRS) ||
	    !flow_rule_match_key(rule, FLOW_DISSECTOR_KEY_PORTS))
		goto unsupported;
	flow_rule_match_control(rule, &control);
	flow_rule_match_ipv4_addrs(rule, &addrs);
	flow_rule_match_ports(rule, &ports);
	flow_rule_match_meta(rule, &meta);
	flow_rule_match_basic(rule, &basic);
	if (basic.mask->ip_proto != 0xff ||
	    (basic.key->ip_proto != IPPROTO_TCP && basic.key->ip_proto != IPPROTO_UDP))
		goto unsupported;
	if (!airoha_vxlan_keys_supported(rule->match.dissector->used_keys))
		goto unsupported;
	if (flow_rule_match_key(rule, FLOW_DISSECTOR_KEY_IP)) {
		struct flow_match_ip ip;

		flow_rule_match_ip(rule, &ip);
		if (ip.key->tos || ip.mask->ttl)
			goto unsupported;
	}
	flow_action_for_each(i, act, &rule->action) {
		if (act->id == FLOW_ACTION_REDIRECT)
			redirects++;
		else if (act->id != FLOW_ACTION_MANGLE && act->id != FLOW_ACTION_CSUM)
			goto unsupported;
	}
	if (redirects != 1)
		goto unsupported;
	if (control.key->addr_type != FLOW_DISSECTOR_KEY_IPV4_ADDRS ||
	    addrs.mask->src != cpu_to_be32(~0U) ||
	    addrs.mask->dst != cpu_to_be32(~0U) ||
	    ports.mask->src != cpu_to_be16(0xffff) ||
	    ports.mask->dst != cpu_to_be16(0xffff) ||
	    meta.mask->ingress_ifindex != ~0U)
		goto unsupported;
	if (!rtnl_trylock()) {
		atomic64_inc(&v->counters[VXLAN_RETRY_RTNL]);
		return -EAGAIN;
	}
	idev = __dev_get_by_index(&init_net, meta.key->ingress_ifindex);
	err = airoha_vxlan_ingress_resolve(ppe, idev, &ticket->ingress);
	if (err) {
		atomic64_inc(&v->counters[VXLAN_REJECT_INGRESS]);
		goto unlock;
	}
	ticket->epoch = READ_ONCE(v->epoch);
	err = airoha_vxlan_inner_check(rule, odev, data->eth.h_dest);
	if (!err)
		err = airoha_vxlan_resolve(ppe, odev, data->eth.h_dest, ticket);
	if (err)
		atomic64_inc(&v->counters[VXLAN_REJECT_ROUTE]);
unlock:
	rtnl_unlock();
	return err;
unsupported:
	if (v)
		atomic64_inc(&v->counters[VXLAN_REJECT_RULE]);
	return -EOPNOTSUPP;
}

static int airoha_vxlan_attach(struct airoha_ppe *ppe,
			      struct airoha_flow_table_entry *e,
			      const struct airoha_vxlan_ticket *ticket)
{
	struct airoha_vxlan *v = ppe->vxlan;
	int slot, err;

	if (!ticket->words[0])
		return 0;
	spin_lock_bh(&ppe_lock);
	if (v->blocked || v->stopping || v->fatal || v->controller_failed ||
	    ticket->epoch != v->epoch) {
		err = -EAGAIN;
		goto out;
	}
	slot = airoha_vxlan_slot_get(&v->pool, ticket->words, airoha_vxlan_write, v);
	if (slot < 0) {
		err = slot;
		goto out;
	}
	err = airoha_vxlan_foe_encode((u32 *)&e->data, slot);
	if (err) {
		airoha_vxlan_slot_put(&v->pool, slot, true, airoha_vxlan_write, v);
		goto out;
	}
	e->vxlan_slot = slot;
	e->vxlan_ingress = ticket->ingress;
	e->vxlan_neigh = ticket->neigh;
	e->vxlan_ifindex = ticket->inner_ifindex;
	ether_addr_copy(e->vxlan_inner_mac, ticket->inner_mac);
	atomic64_inc(&v->counters[VXLAN_TEMPLATES]);
	list_add_tail(&e->vxlan_node, &v->flows);
out:
	spin_unlock_bh(&ppe_lock);
	return err;
}

static void airoha_vxlan_fini(struct airoha_ppe *ppe)
{
	struct airoha_vxlan *v = ppe->vxlan;

	if (!v)
		return;
	airoha_vxlan_decap_fini(v);
	WRITE_ONCE(v->stopping, true);
	airoha_vxlan_return_fini(v);
	if (v->fdb_registered)
		unregister_switchdev_notifier(&v->fdb_nb);
	if (v->fib_registered)
		unregister_fib_notifier(&init_net, &v->fib_nb);
	if (v->neigh_registered)
		unregister_netevent_notifier(&v->neigh_nb);
	if (v->netdev_registered)
		unregister_netdevice_notifier(&v->netdev_nb);
	cancel_work_sync(&v->work);
	airoha_vxlan_flush(v);
}

static int airoha_vxlan_debug_show(struct seq_file *m, void *unused)
{
	static const char * const names[VXLAN_COUNTERS] = {
		"rules", "reject_rule", "reject_ingress", "retry_rtnl",
		"reject_route", "templates", "write_errors",
		"rx_match", "rx_reject", "bind_errors",
		"neigh_events", "neigh_flushes", "read_errors",
	};
	struct airoha_ppe *ppe = m->private;
	struct airoha_vxlan *v = ppe->vxlan;
	int i;

	if (!v)
		return 0;
	for (i = 0; i < VXLAN_COUNTERS; i++)
		seq_printf(m, "%s: %lld\n", names[i], atomic64_read(&v->counters[i]));
	spin_lock_bh(&ppe_lock);
	seq_printf(m, "blocked: %u fatal: %u controller_failed: %u epoch: %u\n",
		   v->blocked, v->fatal, v->controller_failed, v->epoch);
	for (i = 0; i < AIROHA_VXLAN_SLOTS; i++) {
		struct airoha_vxlan_slot *slot = &v->pool.slots[i];

		if (slot->refs || slot->poisoned)
			seq_printf(m, "slot %d refs %u quarantined %u\n",
				   i + AIROHA_VXLAN_FIRST_SLOT, slot->refs, slot->poisoned);
	}
	spin_unlock_bh(&ppe_lock);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(airoha_vxlan_debug);

#include "airoha_vxlan_decap_impl.h"
#include "airoha_vxlan_domain_impl.h"
#include "airoha_vxlan_reinject_impl.h"
#include "airoha_vxlan_return_probe_impl.h"
#include "airoha_vxlan_return_live_impl.h"
#include "airoha_vxlan_return_packet_impl.h"

static int airoha_vxlan_tables_show(struct seq_file *m, void *unused)
{
	struct airoha_ppe *ppe = m->private;
	struct airoha_vxlan *v = ppe->vxlan;
	u32 words[AIROHA_VXLAN_WORDS], data[4], epoch, generation;
	unsigned int slot, bank, i;
	int err;

	if (!v)
		return -ENODEV;
	for (slot = 0; slot < 64; slot++) {
		spin_lock_bh(&ppe_lock);
		epoch = v->epoch;
		generation = v->table_generation;
		spin_unlock_bh(&ppe_lock);
		for (bank = 0; bank < 5; bank++) {
			spin_lock_bh(&ppe_lock);
			err = v->stopping || v->epoch != epoch ||
			      v->table_generation != generation ? -EAGAIN :
				airoha_vxlan_table_read(v, slot, bank, data);
			spin_unlock_bh(&ppe_lock);
			if (err) {
				seq_printf(m, "slot %u invalid error %d epoch %u\n",
					   slot, err, epoch);
				return 0;
			}
			if (bank == 4)
				words[0] = data[3];
			else
				memcpy(words + 1 + bank * 4, data, sizeof(data));
		}
		seq_printf(m, "slot %u valid epoch %u", slot, epoch);
		for (i = 0; i < AIROHA_VXLAN_WORDS; i++)
			seq_printf(m, " %08x", words[i]);
		seq_putc(m, '\n');
		cond_resched();
	}
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(airoha_vxlan_tables);

static void airoha_vxlan_init(struct airoha_ppe *ppe)
{
	struct airoha_vxlan *v;
	int err;

	if ((!vxlan_encap && !vxlan_decap_probe) || !airoha_is_7581(ppe->eth) ||
	    !IS_ENABLED(CONFIG_NET_SWITCHDEV))
		return;
	v = devm_kzalloc(ppe->eth->dev, sizeof(*v), GFP_KERNEL);
	if (!v)
		return;
	v->ppe = ppe;
	v->epoch = 1;
	v->blocked = true;
	INIT_LIST_HEAD(&v->flows);
	INIT_WORK(&v->work, airoha_vxlan_work);
	v->netdev_nb.notifier_call = airoha_vxlan_netdev_event;
	v->neigh_nb.notifier_call = airoha_vxlan_neigh_event;
	v->fib_nb.notifier_call = airoha_vxlan_fib_event;
	v->fdb_nb.notifier_call = airoha_vxlan_fdb_event;
	ppe->vxlan = v;
	airoha_vxlan_decap_init(v);
	airoha_vxlan_return_init(v);
	err = register_netdevice_notifier(&v->netdev_nb);
	if (err)
		goto fail;
	v->netdev_registered = true;
	err = register_netevent_notifier(&v->neigh_nb);
	if (err)
		goto fail;
	v->neigh_registered = true;
	err = register_fib_notifier(&init_net, &v->fib_nb, NULL, NULL);
	if (err)
		goto fail;
	v->fib_registered = true;
	err = register_switchdev_notifier(&v->fdb_nb);
	if (err)
		goto fail;
	v->fdb_registered = true;
	debugfs_create_file("vxlan", 0444, ppe->debugfs_dir, ppe,
			    &airoha_vxlan_debug_fops);
	debugfs_create_file("vxlan_tables", 0400, ppe->debugfs_dir, ppe,
			    &airoha_vxlan_tables_fops);
	debugfs_create_file("vxlan_return", 0400, ppe->debugfs_dir, ppe,
			    &airoha_vxlan_return_fops);
	debugfs_create_file("vxlan_domains", 0400, ppe->debugfs_dir, ppe,
			    &airoha_vxlan_domains_fops);
	if (vxlan_decap_probe)
		debugfs_create_file("vxlan_decap", 0600, ppe->debugfs_dir, ppe,
				    &airoha_vxlan_decap_fops);
	schedule_work(&v->work);
	dev_warn(ppe->eth->dev, "experimental IPv4 VXLAN encapsulation enabled; decapsulation stays in software\n");
	return;
fail:
	airoha_vxlan_fini(ppe);
	ppe->vxlan = NULL;
	dev_warn(ppe->eth->dev, "VXLAN notification setup failed: %d\n", err);
}
