/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_H
#define _AIROHA_VXLAN_H

#include "airoha_vxlan_format.h"
#include "airoha_vxlan_rx.h"
#include "airoha_vxlan_neigh.h"

struct airoha_vxlan_decap_record;

struct airoha_vxlan_ticket {
	struct net_device *dev;
	struct airoha_vxlan_neigh_key neigh;
	int inner_ifindex;
	u8 inner_mac[ETH_ALEN];
	u32 words[AIROHA_VXLAN_WORDS];
	u32 epoch;
	struct airoha_vxlan_ingress ingress;
};

static void airoha_vxlan_init(struct airoha_ppe *ppe);
static void airoha_vxlan_fini(struct airoha_ppe *ppe);
static void airoha_vxlan_bind_failed(struct airoha_ppe *ppe);
static bool airoha_vxlan_rx_match(struct airoha_ppe *ppe,
				 struct airoha_flow_table_entry *e,
				 struct sk_buff *skb, bool rx_wlan);
static bool airoha_vxlan_faulted(struct airoha_ppe *ppe);
static bool airoha_vxlan_probe_isolated(struct airoha_ppe *ppe);
static int airoha_vxlan_reinject_start(struct airoha_vxlan *v,
				       int ifindex, unsigned int ppe_id,
				       unsigned int profile);
static void airoha_vxlan_reinject_record(struct airoha_ppe *ppe,
				        struct airoha_vxlan_decap_record *rec);
static int airoha_vxlan_return_probe_start(struct airoha_vxlan *v, int ifindex,
                                           bool lan, bool gre);
static bool airoha_vxlan_return_dma(struct airoha_ppe *ppe, u32 msg1,
                                  const void *data, unsigned int len);
static bool airoha_vxlan_return_command_allowed(struct airoha_ppe *ppe, void *data);
static bool airoha_vxlan_return_allow_learning(struct airoha_ppe *ppe, u32 hash);
static void airoha_vxlan_return_init(struct airoha_vxlan *v);
static void airoha_vxlan_return_fini(struct airoha_vxlan *v);
static void airoha_vxlan_return_flush_locked(struct airoha_vxlan *v);
static int airoha_vxlan_return_start(struct airoha_vxlan *v, bool observe);
static void airoha_vxlan_return_stop(struct airoha_vxlan *v);
static void airoha_vxlan_decap_init(struct airoha_vxlan *v);
static void airoha_vxlan_decap_fini(struct airoha_vxlan *v);
static bool airoha_vxlan_live(struct airoha_ppe *ppe,
			      struct airoha_flow_table_entry *e);
static void airoha_vxlan_release(struct airoha_ppe *ppe,
			       struct airoha_flow_table_entry *e);
static int airoha_vxlan_prepare(struct airoha_ppe *ppe, struct flow_rule *rule,
			       struct net_device *odev,
			       struct airoha_flow_data *data,
			       struct airoha_vxlan_ticket *ticket);
static int airoha_vxlan_attach(struct airoha_ppe *ppe,
			      struct airoha_flow_table_entry *e,
			      const struct airoha_vxlan_ticket *ticket);
/* Implementation is included after the PPE's private lock/FOE helpers.
 * This keeps the extension out of the upstream driver's public API.
 */
#endif
