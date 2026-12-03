/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_DECAP_H
#define _AIROHA_VXLAN_DECAP_H

#define VXLAN_DECAP_RECORDS 32
#define VXLAN_DECAP_BYTES 128
#include "airoha_vxlan_decap_state.h"
#include "airoha_vxlan_decap_format.h"

struct airoha_vxlan_decap_record {
	u64 seq;
	u32 msg[3], len, epoch;
	u16 captured;
	bool consistent;
	u8 bytes[VXLAN_DECAP_BYTES];
	u32 learned[20];
	int learned_error;
};

struct airoha_vxlan_decap_probe {
	u64 packets;
	u32 records;
	struct airoha_vxlan_decap_record ring[VXLAN_DECAP_RECORDS];
	struct airoha_vxlan_decap_state state;
	struct airoha_vxlan_decap_candidate candidate;
	struct delayed_work watchdog;
	struct net_device *dev;
	u32 words[17], written_foe[20], returned_foe[20];
	u32 hash, budget, dropped;
	u32 stage, software_flows, busy_hash;
	int last_error;
	bool isolated, programmed, reinject;
	u32 tx_gate_before[4], tx_gate_after[4];
	u32 reinject_ppe, tx_submitted, tx_failed, reinject_profile;
	u32 tx_msgs[6][2], peek_words[20], peek_hash;
	int peek_error;
	bool peek_valid;
	int tx_error[6];
	u32 return_hash, return_tx;
	int return_bind_error, return_remove_error;
 u32 gre_slot;
 int gre_template_error, gre_remove_error;
};
#endif
