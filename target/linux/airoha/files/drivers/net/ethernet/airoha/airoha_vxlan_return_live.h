/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_RETURN_LIVE_H
#define _AIROHA_VXLAN_RETURN_LIVE_H
#include "airoha_vxlan_rx.h"
struct airoha_vxlan_return_admission {
 bool reserved, enabled, confirmed, reply, seen_reply, flow_owned;
 bool dying, expired, snat, dnat;
 u16 zone;
 u8 proto;
};
struct airoha_vxlan_return_lease {
 u32 ifindex, vni, epoch;
 u64 cookie;
};
static inline bool airoha_vxlan_return_admit_live(const struct airoha_vxlan_return_admission *g)
{
 return g->reserved && g->enabled && g->confirmed && g->reply &&
        g->seen_reply && g->flow_owned && !g->dying && !g->expired &&
        g->snat && !g->dnat && !g->zone && g->proto == 17;
}
static inline bool airoha_vxlan_return_same_lease(const struct airoha_vxlan_return_lease *a,
                                                const struct airoha_vxlan_return_lease *b)
{
 return a->ifindex && a->cookie && a->ifindex == b->ifindex &&
        a->vni == b->vni && a->epoch == b->epoch && a->cookie == b->cookie;
}
static inline bool airoha_vxlan_return_packet_ok(const u8 *p, u32 available,
                                               u32 len, u32 src, u32 dst,
                                               u16 sport, u16 dport)
{
 return len <= 1500 && available >= 28 && p[8] > 1 &&
        airoha_vxlan_ipv4_match(p, available, len, src, dst, sport, dport, 17);
}
/* Learning mirrors can span RX descriptors. Only the captured header is
 * inspected here; the complete original was validated before copying, and
 * this discarded mirror can bind only its pending lease and exact UNB key.
 */
static inline bool airoha_vxlan_return_learning_ok(const u8 *p, u32 available,
                                                 u32 original_len, u32 src, u32 dst,
                                                 u16 sport, u16 dport)
{
 return available >= 28 && original_len == ((u32)p[2] << 8 | p[3]) &&
        original_len == 20 + ((u32)p[24] << 8 | p[25]) &&
        airoha_vxlan_return_packet_ok(p, available, original_len, src, dst, sport, dport);
}
enum airoha_vxlan_return_packet_action {
 AIROHA_RETURN_PASS, AIROHA_RETURN_LEARN, AIROHA_RETURN_SEND,
};
static inline enum airoha_vxlan_return_packet_action
airoha_vxlan_return_action(bool valid, bool observe, bool bound, bool pending)
{
 if (!valid || observe)
  return AIROHA_RETURN_PASS;
 if (bound)
  return AIROHA_RETURN_SEND;
 return pending ? AIROHA_RETURN_PASS : AIROHA_RETURN_LEARN;
}
static inline bool airoha_vxlan_return_route_profile(bool routed, bool encap,
                                                   bool vlan, u32 port_vlans)
{
 return routed && !encap && !vlan && !port_vlans;
}
static inline bool airoha_vxlan_return_neighbour_changed(u32 dep_ifindex, u32 dep_addr,
 u32 event_ifindex, u32 event_addr, bool valid, bool same_mac)
{
 return dep_ifindex == event_ifindex && dep_addr == event_addr &&
        (!valid || !same_mac);
}
static inline bool airoha_vxlan_return_related_orig(u32 a_src, u32 a_dst,
 u16 a_sport, u16 a_dport, u32 b_src, u32 b_dst, u16 b_sport, u16 b_dport)
{
 return a_src == b_src && a_dst == b_dst && a_sport == b_sport && a_dport == b_dport;
}
#endif
