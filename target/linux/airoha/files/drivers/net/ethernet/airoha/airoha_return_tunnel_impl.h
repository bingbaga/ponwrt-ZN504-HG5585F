/* SPDX-License-Identifier: GPL-2.0-only */
#include <linux/if_arp.h>
#include <net/ip_tunnels.h>
#include <net/rtnetlink.h>
#include "airoha_return_tunnel.h"

static bool airoha_return_l3_tunnel(struct net_device *dev)
{
 const struct rtnl_link_ops *ops = dev ? dev->rtnl_link_ops : NULL;

 return ops && ((dev->type == ARPHRD_IPGRE && !strcmp(ops->kind, "gre")) ||
                (dev->type == ARPHRD_TUNNEL && !strcmp(ops->kind, "ipip")));
}

static bool airoha_return_tunnel_read(struct net_device *dev,
                                      struct airoha_return_tunnel *id)
{
 struct ip_tunnel *t;
 struct vxlan_config *cfg;
 IP_TUNNEL_DECLARE_FLAGS(allowed) = {};
 bool gre;

 if (!dev || !net_eq(dev_net(dev), &init_net) ||
     READ_ONCE(dev->reg_state) != NETREG_REGISTERED || !netif_running(dev) ||
     netif_is_bridge_port(dev))
  return false;
 memset(id, 0, sizeof(*id));
 if (netif_is_vxlan(dev)) {
  cfg = &((struct vxlan_dev *)netdev_priv(dev))->cfg;
  if (cfg->saddr.sa.sa_family != AF_INET || cfg->remote_ip.sa.sa_family != AF_INET ||
      (READ_ONCE(cfg->flags) & ~(VXLAN_F_UDP_ZERO_CSUM_TX | VXLAN_F_LOCALBYPASS)) ||
      !(READ_ONCE(cfg->flags) & VXLAN_F_UDP_ZERO_CSUM_TX) ||
      READ_ONCE(cfg->tos) || !READ_ONCE(cfg->ttl) ||
      cfg->df != VXLAN_DF_UNSET || ntohs(cfg->dst_port) != 4789 ||
      !airoha_vxlan_fixed_port(cfg->port_min, cfg->port_max))
   return false;
  id->kind = AIROHA_RETURN_VXLAN;
  id->id = ntohl(READ_ONCE(cfg->vni));
  id->local = ntohl(READ_ONCE(cfg->saddr.sin.sin_addr.s_addr));
  id->remote = ntohl(READ_ONCE(cfg->remote_ip.sin.sin_addr.s_addr));
  id->link = READ_ONCE(cfg->remote_ifindex);
  id->options = READ_ONCE(cfg->flags);
 } else {
  /* Verify both netdev type and link kind before interpreting private data. */
  if (!airoha_return_l3_tunnel(dev))
   return false;
  t = netdev_priv(dev);
  gre = dev->type == ARPHRD_IPGRE;
  if (gre)
   __set_bit(IP_TUNNEL_KEY_BIT, allowed);
  if (!net_eq(t->net, &init_net) || READ_ONCE(t->collect_md) ||
      READ_ONCE(t->fwmark) || READ_ONCE(t->encap.type) != TUNNEL_ENCAP_NONE ||
      !ip_tunnel_flags_subset(t->parms.i_flags, allowed) ||
      !ip_tunnel_flags_subset(t->parms.o_flags, allowed) ||
      t->parms.iph.protocol != (gre ? IPPROTO_GRE : IPPROTO_IPIP) ||
      t->parms.link < 0)
   return false;
  id->kind = gre ? AIROHA_RETURN_GRE : AIROHA_RETURN_IPIP;
  id->local = ntohl(READ_ONCE(t->parms.iph.saddr));
  id->remote = ntohl(READ_ONCE(t->parms.iph.daddr));
  id->link = READ_ONCE(t->parms.link);
  id->id = ntohl(READ_ONCE(t->parms.i_key));
  id->out_key = ntohl(READ_ONCE(t->parms.o_key));
  id->options = test_bit(IP_TUNNEL_KEY_BIT, t->parms.i_flags) |
                (test_bit(IP_TUNNEL_KEY_BIT, t->parms.o_flags) << 1);
 }
 return airoha_return_tunnel_valid(id);
}

static bool airoha_return_tunnel_matches(struct net_device *dev,
                                        const struct airoha_return_tunnel *expected)
{
 struct airoha_return_tunnel observed;

 return airoha_return_tunnel_read(dev, &observed) &&
        airoha_return_tunnel_equal(expected, &observed);
}
