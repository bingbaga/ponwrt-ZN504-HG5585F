/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_RETURN_PROBE_H
#define _AIROHA_VXLAN_RETURN_PROBE_H
#include <linux/types.h>
struct airoha_vxlan_return_probe_gate {
 bool reserved, isolated, quarantine, wed_fenced, routes_safe, tx_blocked;
 unsigned int external_users, hash;
};
static inline bool airoha_vxlan_return_probe_admit(const struct airoha_vxlan_return_probe_gate *g)
{
 return g->reserved && g->isolated && g->quarantine && g->wed_fenced &&
        g->routes_safe && g->tx_blocked && !g->external_users &&
        g->hash >= 0x2000 && g->hash < 0x4000;
}
static inline bool airoha_vxlan_return_tx_gate_allowed(bool reserved, bool lan,
                                                     unsigned int port, u32 gate)
{
 return !gate || (reserved && lan && port == 1 && gate == 0xffffffff);
}
#endif
