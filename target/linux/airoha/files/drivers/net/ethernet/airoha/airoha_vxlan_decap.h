/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_DECAP_H
#define _AIROHA_VXLAN_DECAP_H

#define VXLAN_DECAP_RECORDS 32
#define VXLAN_DECAP_BYTES 128

struct airoha_vxlan_decap_record {
	u64 seq;
	u32 msg[3], len, epoch;
	u16 captured;
	bool consistent;
	u8 bytes[VXLAN_DECAP_BYTES];
};

struct airoha_vxlan_decap_probe {
	u64 packets;
	u32 records;
	struct airoha_vxlan_decap_record ring[VXLAN_DECAP_RECORDS];
};
#endif
