/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_DECAP_STATE_H
#define _AIROHA_VXLAN_DECAP_STATE_H
#include <linux/types.h>
#include <linux/errno.h>

enum airoha_vxlan_decap_mode {
	VXLAN_DECAP_OBSERVE, VXLAN_DECAP_ARMED, VXLAN_DECAP_CAPTURE,
	VXLAN_DECAP_QUIESCING, VXLAN_DECAP_FAULT,
};
struct airoha_vxlan_decap_state {
	u32 epoch;
	enum airoha_vxlan_decap_mode mode;
};

static inline bool
airoha_vxlan_decap_active(const struct airoha_vxlan_decap_state *s, u32 epoch)
{
	return s->epoch == epoch &&
	       (s->mode == VXLAN_DECAP_ARMED || s->mode == VXLAN_DECAP_CAPTURE);
}

static inline int
airoha_vxlan_decap_arm(struct airoha_vxlan_decap_state *s, u32 epoch, bool observed)
{
	if (s->mode != VXLAN_DECAP_OBSERVE)
		return -EBUSY;
	if (!observed)
		return -EAGAIN;
	s->epoch = epoch;
	s->mode = VXLAN_DECAP_ARMED;
	return 0;
}

static inline void
airoha_vxlan_decap_stop(struct airoha_vxlan_decap_state *s, bool safe)
{
	if (s->mode == VXLAN_DECAP_FAULT)
		return;
	s->mode = safe ? VXLAN_DECAP_OBSERVE : VXLAN_DECAP_FAULT;
}
#endif
