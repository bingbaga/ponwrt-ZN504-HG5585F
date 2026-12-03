/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_RETURN_TUNNEL_H
#define _AIROHA_RETURN_TUNNEL_H
#include "airoha_vxlan_format.h"
enum airoha_return_tunnel_kind {
 AIROHA_RETURN_VXLAN = 1, AIROHA_RETURN_GRE, AIROHA_RETURN_IPIP,
};
/* IPIP's default protocol0 admits multiple payload protocols in Linux.
 * The return packet validator still admits IPv4/UDP only, so0 and4 are
 * equivalent for this path; IPv6/MPLS skb protocols never enter it.
 */
static inline bool airoha_return_ip_protocol_ok(bool gre, u32 proto)
{
 return gre ? proto == 47 : proto == 0 || proto == 4;
}
struct airoha_return_tunnel {
 u32 kind, local, remote, id, out_key, link, options;
};
static inline bool airoha_return_tunnel_valid(const struct airoha_return_tunnel *t)
{
 if (!airoha_vxlan_unicast_ip(t->local) || !airoha_vxlan_unicast_ip(t->remote))
  return false;
 switch (t->kind) {
 case AIROHA_RETURN_VXLAN: return t->id <= 0xffffff;
 case AIROHA_RETURN_GRE: return !(t->options & ~3U) &&
  ((t->options & 1) || !t->id) && ((t->options & 2) || !t->out_key);
 case AIROHA_RETURN_IPIP: return !t->id && !t->out_key && !t->options;
 default: return false;
 }
}
static inline bool airoha_return_tunnel_equal(const struct airoha_return_tunnel *a,
                                             const struct airoha_return_tunnel *b)
{
 return a->kind == b->kind && a->local == b->local && a->remote == b->remote &&
  a->id == b->id && a->out_key == b->out_key && a->link == b->link &&
  a->options == b->options;
}
/* L3 tunnel skb has no Ethernet header. Only the private owned copy gets
 * this shim, using the resolved output identities, never outer packet data.
 */
static inline int airoha_return_l3_header(u8 *eth, const u8 *dst, const u8 *src)
{
 if (!airoha_vxlan_unicast_mac(dst) || !airoha_vxlan_unicast_mac(src))
  return -EINVAL;
 memcpy(eth, dst, 6); memcpy(eth + 6, src, 6);
 eth[12] = 8; eth[13] = 0;
 return 0;
}
#endif
