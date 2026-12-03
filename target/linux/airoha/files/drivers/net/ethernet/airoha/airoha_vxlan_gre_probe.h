/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_GRE_PROBE_H
#define _AIROHA_VXLAN_GRE_PROBE_H
#include "airoha_vxlan_gre_format.h"
/* Fixed fixture only. No caller-selected tuples, protocol or tunnel flags. */
static inline int airoha_gre_probe_encode(u32 *e, unsigned int slot)
{
 int err;
 if (((e[0] >> 25) & 7) || !(e[0] & 0x40000000) ||
     e[1] != 0xc0a8c701 || e[2] != 0xc0a8c764 || e[3] != 0xd7c512b5 ||
     e[6] != e[2] || e[7] != e[3])
  return -EINVAL;
 err = airoha_vxlan_foe_encode(e, slot);
 if (!err)
  e[5] = 0x0a1e0002;
 return err;
}
static inline int airoha_gre_probe_template(u32 *words, const u8 *dm, const u8 *sm)
{
 struct airoha_gre_encap c = {
  .src_ip = 0xc0a86301, .dst_ip = 0xc0a863b3, .ttl = 64,
 };
 memcpy(c.dest_mac, dm, 6); memcpy(c.src_mac, sm, 6);
 return airoha_gre_encode(&c, words);
}
#endif
