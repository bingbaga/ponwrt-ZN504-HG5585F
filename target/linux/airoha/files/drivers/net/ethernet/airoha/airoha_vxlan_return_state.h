/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_RETURN_STATE_H
#define _AIROHA_VXLAN_RETURN_STATE_H
#include <linux/netfilter.h>
#include <linux/netfilter_ipv4.h>
#include <linux/netfilter_netdev.h>
#include <net/netfilter/nf_flow_table.h>
#include <net/netfilter/nf_conntrack.h>
#include <net/netfilter/nf_conntrack_zones.h>
#include "airoha_vxlan_return_live.h"
#include "airoha_return_tunnel.h"
#define AIROHA_RETURN_MAX_FLOWS 8
#define AIROHA_RETURN_IDLE (5 * HZ)
enum airoha_return_counter {
 RETURN_CANDIDATE, RETURN_READY, RETURN_SENT, RETURN_LEARN, RETURN_BOUND,
 RETURN_FALLBACK, RETURN_INVALIDATED, RETURN_REJECT, RETURN_COLLISION,
 RETURN_HW_ERROR, RETURN_COUNTERS
};
struct airoha_return_flow {
 struct list_head node;
 struct nf_conn *ct;
 struct net_device *idev, *odev;
 struct airoha_vxlan_return_lease lease;
 struct airoha_return_tunnel tunnel;
 struct airoha_foe_ipv4_tuple key;
 struct airoha_flow_data data;
 struct airoha_foe_entry hwe;
 unsigned long seen, probe_at;
 u32 id, hash, flow_oif, pending_len;
 bool ready, stale, pending;
};
struct airoha_vxlan_return {
 struct list_head flows;
 struct delayed_work work;
 struct nf_hook_ops post, ingress;
 struct flow_offload_tuple_rhash *(*lookup)(struct nf_flowtable *, struct flow_offload_tuple *);
 void (*refresh)(struct nf_flowtable *, struct flow_offload *, bool);
 struct net_device *vdev;
 struct airoha_gdm_dev *owner;
 __be32 vni;
 struct airoha_return_tunnel tunnel;
 u32 next_id, epoch;
 u32 dma_count, dma_stage, dma_msg, dma_len;
 u8 dma_bytes[48];
 u32 post_count, post_stage, post_iif, post_status, flow_stage;
 bool enabled, observe, post_registered, ingress_registered;
 atomic64_t counters[RETURN_COUNTERS];
};
#endif
