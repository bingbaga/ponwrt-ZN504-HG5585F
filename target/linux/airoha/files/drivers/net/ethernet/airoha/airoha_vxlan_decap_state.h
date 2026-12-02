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
	bool quarantine;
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
	if (s->mode != VXLAN_DECAP_OBSERVE || s->quarantine)
		return -EBUSY;
	if (!observed)
		return -EAGAIN;
	s->epoch = epoch;
	s->mode = VXLAN_DECAP_ARMED;
	return 0;
}

/* No live FE/PSE/QDMA drain is verified. All RX remains quarantined until
 * hardware reset on reboot, including after successful FOE invalidation.
 */
static inline void airoha_vxlan_decap_latch(struct airoha_vxlan_decap_state *s)
{
	s->quarantine = true;
}

static inline bool
airoha_vxlan_decap_drop_dma(const struct airoha_vxlan_decap_state *s)
{
	return s->quarantine;
}

static inline void
airoha_vxlan_decap_stop(struct airoha_vxlan_decap_state *s, bool safe)
{
	if (s->mode == VXLAN_DECAP_FAULT)
		return;
	s->mode = safe ? VXLAN_DECAP_OBSERVE : VXLAN_DECAP_FAULT;
}
#endif
