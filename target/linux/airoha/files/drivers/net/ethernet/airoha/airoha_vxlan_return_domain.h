/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_RETURN_DOMAIN_H
#define _AIROHA_VXLAN_RETURN_DOMAIN_H
#include <linux/types.h>

static inline bool airoha_vxlan_pon_parkable(bool running, bool carrier,
                                          unsigned int users, bool qos)
{
 return !running && !carrier && !users && !qos;
}

/* Hardware PPE2 (port8) is the zero-based second PPE table. */
static inline unsigned int airoha_vxlan_domain_port(bool reserved,
                                                  unsigned int port)
{
 return reserved && port == 8 ? 15 : port;
}
static inline bool airoha_vxlan_reserved_inject_ready(bool reserved, bool isolated,
                                                    bool quarantine, bool observing)
{
 return reserved && isolated && !quarantine && observing;
}
static inline bool airoha_vxlan_return_isolated(bool reserved, bool probe)
{
 return reserved || probe;
}
#endif
