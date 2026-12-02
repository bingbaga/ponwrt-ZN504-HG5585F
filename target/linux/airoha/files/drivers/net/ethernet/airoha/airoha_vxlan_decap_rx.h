/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_DECAP_RX_H
#define _AIROHA_VXLAN_DECAP_RX_H
#include <linux/types.h>

struct airoha_vxlan_decap_rx_id {
	u16 marker;
	u8 virtual_if;
};

struct airoha_vxlan_decap_frame {
	u32 msg[3];
	bool seen, complete, consistent;
};

/* Native qdma_lan.ko: qdma_bm_receive_packets(), HIR 0x0e branch.
 * This decodes a candidate identity. It does NOT authorize delivery.
 */
static inline bool
airoha_vxlan_decap_rx_decode(u32 msg0, u32 msg2,
			     struct airoha_vxlan_decap_rx_id *id)
{
	id->marker = (msg0 >> 14) & 0xffff;
	id->virtual_if = msg2 >> 24;
	return id->marker == 0x7298 &&
	       id->virtual_if >= 0xe2 && id->virtual_if <= 0xf5;
}

static inline void
airoha_vxlan_decap_frame_add(struct airoha_vxlan_decap_frame *f,
			     bool first, bool more, u32 msg0, u32 msg1, u32 msg2)
{
	if (first) {
		f->msg[0] = msg0;
		f->msg[1] = msg1;
		f->msg[2] = msg2;
		f->seen = true;
		f->consistent = true;
	} else if (!f->seen || ((f->msg[0] ^ msg0) & 0x3fffc000) ||
		   ((f->msg[1] ^ msg1) & 0x001fffff) ||
		   ((f->msg[2] ^ msg2) & 0xff000000)) {
		f->consistent = false;
	}
	f->complete = !more;
}
#endif
