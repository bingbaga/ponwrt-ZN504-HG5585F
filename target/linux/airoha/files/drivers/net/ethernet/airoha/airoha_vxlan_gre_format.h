/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_GRE_FORMAT_H
#define _AIROHA_VXLAN_GRE_FORMAT_H
#include "airoha_vxlan_format.h"

/* Recovered encoder: only the bounded gre_lan probe may program it;
 * not connected to automatic rule admission.
 * hw_nat.ko SHA25689c0abc88f666a3f..., FUN_00140d30 at0x140d30,
 * encap branch param2=0, layer3 branch param3=0. REA Evidence
 * ev_ba0a4751807cd67997c74e77535e315d5717ccecce80dd0f0fb047b27f9c92fa;
 * instruction cross-check ev_0d50d8f6927c9789a31b962dbbfdc33f5709cbc0be7f931230f58d145ccfb3e4.
 * Use the same bank ordering as the existing template writer. Firmware does
 * not establish GRE-key/sequence/checksum behavior or IPIP template encoding.
 */
struct airoha_gre_encap {
 u32 src_ip, dst_ip, key;
 u16 flags, ip_id;
 u8 ttl, tos, dest_mac[6], src_mac[6];
};
static inline int airoha_gre_encode(const struct airoha_gre_encap *c,
                                  u32 words[AIROHA_VXLAN_WORDS])
{
 u32 sum;

 if (c->flags || c->key || !c->ttl || c->tos)
  return -EOPNOTSUPP;
 if (!airoha_vxlan_unicast_ip(c->src_ip) ||
     !airoha_vxlan_unicast_ip(c->dst_ip) ||
     !airoha_vxlan_unicast_mac(c->dest_mac) ||
     !airoha_vxlan_unicast_mac(c->src_mac))
  return -EINVAL;
 memset(words, 0, sizeof(u32) * AIROHA_VXLAN_WORDS);
 words[0] = 0x02002600;
 words[1] = airoha_vxlan_mac_word(c->dest_mac);
 words[2] = (u32)c->dest_mac[4] << 24 | (u32)c->dest_mac[5] << 16 |
            (u32)c->src_mac[0] << 8 | c->src_mac[1];
 words[3] = airoha_vxlan_mac_word(c->src_mac + 2);
 sum = (c->src_ip >> 16) + (c->src_ip & 0xffff) +
       (c->dst_ip >> 16) + (c->dst_ip & 0xffff);
 while (sum >> 16)
  sum = (sum & 0xffff) + (sum >> 16);
 words[5] = (u32)c->ttl << 24 | sum;
 words[6] = (u32)c->ip_id << 16;
 words[7] = c->src_ip;
 words[8] = c->dst_ip;
 return 0;
}
#endif
