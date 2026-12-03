/* SPDX-License-Identifier: GPL-2.0-only */
#include <linux/delay.h>
#include "airoha_vxlan_reinject.h"
#include "airoha_vxlan_return_domain.h"

bool airoha_vxlan_reinject_quarantined(struct airoha_ppe *ppe)
{
	struct airoha_vxlan *v = ppe->vxlan;

	return v && READ_ONCE(v->probe.reinject) &&
	       READ_ONCE(v->probe.state.quarantine);
}

bool airoha_vxlan_reinject_tx_allowed(struct airoha_ppe *ppe)
{
	struct airoha_vxlan *v = ppe->vxlan;

	return vxlan_decap_probe && v && READ_ONCE(v->probe.reinject) &&
	       READ_ONCE(v->probe.isolated) &&
	       READ_ONCE(v->probe.state.quarantine) && !READ_ONCE(v->stopping);
}

/* Called under ppe_lock. Payload only selects records; ALL RX still drops. */
static void airoha_vxlan_reinject_record(struct airoha_ppe *ppe,
				       struct airoha_vxlan_decap_record *rec)
{
	struct airoha_vxlan_decap_probe *p = &ppe->vxlan->probe;
	struct airoha_foe_entry *hwe;
	unsigned int i, hash = rec->msg[1] & 0xffff;
	bool fixture = false;

	for (i = 0; i + 7 <= rec->captured; i++)
		if (!memcmp(rec->bytes + i, "PONRINJ", 7)) {
			fixture = true;
			break;
		}
	if (!fixture || p->records >= VXLAN_DECAP_RECORDS)
		return;
	rec->learned_error = -ERANGE;
	if (hash < airoha_ppe_get_total_num_entries(ppe)) {
		hwe = airoha_ppe_foe_get_entry_locked(ppe, hash);
		rec->learned_error = hwe ? 0 : -EIO;
		if (hwe)
			memcpy(rec->learned, hwe, sizeof(rec->learned));
	}
	p->ring[p->records++] = *rec;
}

static int airoha_vxlan_reinject_start(struct airoha_vxlan *v,
				       int ifindex, unsigned int ppe_id,
				       unsigned int profile)
{
	struct airoha_vxlan_decap_probe *p = &v->probe;
	struct airoha_eth *eth = v->ppe->eth;
	struct airoha_vxlan_reinject_gate gate = {};
	struct airoha_gdm_dev *owner = NULL;
	struct net_device *netdev;
	unsigned int i, j;
	int err;

	if (READ_ONCE(v->ret.enabled))
		return -EBUSY;
	p->stage = 10;
	if (profile > 1 || ppe_id > 1 || ppe_id >= eth->soc->num_ppe || !rtnl_trylock())
		return -EINVAL;
	netdev = __dev_get_by_index(&init_net, ifindex);
	/* Resolve by the eth-owned array before interpreting netdev_priv. */
	for (i = 0; i < ARRAY_SIZE(eth->ports); i++) {
		struct airoha_gdm_port *port = eth->ports[i];

		if (!port)
			continue;
		for (j = 0; j < ARRAY_SIZE(port->devs); j++) {
			struct airoha_gdm_dev *dev = port->devs[j];

			if (dev && netdev_from_priv(dev) == netdev)
				owner = dev;
		}
	}
	if (!owner || !netif_running(netdev) ||
	    test_bit(AIROHA_DEV_F_PON, &owner->flags) ||
	    rcu_access_pointer(eth->npu) ||
	    !list_empty(&v->ppe->wed_block_cb_list)) {
		err = -EOPNOTSUPP;
		goto out;
	}
	/* GDM3/4 TX gating is not independently established. The DUT-local
	 * harness must close these devices (including this board's GDM4 WAN).
	 */
	for (i = 2; i < ARRAY_SIZE(eth->ports); i++)
		if (eth->ports[i] && eth->ports[i]->users &&
		    !READ_ONCE(eth->vxlan_return_reserved)) {
			err = -EBUSY;
			goto out;
		}
	/* Serialize with WED publication and leave attachment blocked until the
	 * hardware reboot that also releases RX/TX quarantine.
	 */
	gate.wed_attach_blocked = airoha_wed_block_attach(eth);
	if (!gate.wed_attach_blocked) {
		err = -EOPNOTSUPP;
		goto out;
	}
	p->stage = 11;
	if (airoha_vxlan_reserved_inject_ready(
		    READ_ONCE(eth->vxlan_return_reserved), READ_ONCE(p->isolated),
		    READ_ONCE(p->state.quarantine),
		    READ_ONCE(p->state.mode) == VXLAN_DECAP_OBSERVE)) {
		/* Reservation has continuously excluded all BIND writers. */
		err = 0;
	} else {
		err = airoha_vxlan_decap_isolate(v);
	}
	if (err)
		goto out;
	spin_lock_bh(&ppe_lock);
	gate.initialized = v->ppe->hw_initialized;
	gate.enabled = airoha_ppe_is_enabled(eth, ppe_id);
	gate.miss = airoha_fe_get(eth, REG_PPE_TB_CFG(ppe_id),
				 PPE_TB_CFG_SEARCH_MISS_MASK);
	gate.cpus[0] = airoha_fe_rr(eth, REG_PPE_DFT_CPORT(ppe_id, 0));
	gate.cpus[1] = airoha_fe_rr(eth, REG_PPE_DFT_CPORT(ppe_id, 8));
	gate.tx_blocked = true; /* Validate configuration before changing TX. */
	if (!airoha_vxlan_reinject_admit(&gate)) {
		p->isolated = false;
		err = -EOPNOTSUPP;
		goto unlock;
	}
	/* From here no online release is allowed, even if gate readback fails. */
	p->reinject = true;
	p->reinject_ppe = ppe_id;
	p->reinject_profile = profile;
	p->records = 0;
	p->state.epoch = v->epoch;
	p->state.mode = VXLAN_DECAP_CAPTURE;
	airoha_vxlan_decap_latch(&p->state);
	for (i = 0; i < 4; i++) {
		p->tx_gate_before[i] = airoha_fe_rr(eth, REG_GDM_TXCHN_EN(i + 1));
		airoha_fe_wr(eth, REG_GDM_TXCHN_EN(i + 1), 0);
	}
	/* Complete all gate writes before checking readback and submitting TX. */
	wmb();
	for (i = 0; i < 4; i++) {
		p->tx_gate_after[i] = airoha_fe_rr(eth, REG_GDM_TXCHN_EN(i + 1));
		if (p->tx_gate_after[i])
			gate.tx_blocked = false;
	}
	err = airoha_vxlan_reinject_admit(&gate) ? 0 : -EIO;
	p->last_error = err;
	spin_unlock_bh(&ppe_lock);
	if (err)
		goto out;
	/* Finite synchronous TX. RTNL protects owner/QDMA; no sender survives. */
	for (i = 0; i < 6; i++) {
		u32 msgs[2] = {};

		err = airoha_vxlan_reinject_xmit(v->ppe, netdev, ppe_id, i / 2,
						 profile, msgs);
		spin_lock_bh(&ppe_lock);
		p->tx_error[i] = err;
		memcpy(p->tx_msgs[i], msgs, sizeof(msgs));
		if (err)
			p->tx_failed++;
		else
			p->tx_submitted++;
		spin_unlock_bh(&ppe_lock);
		if (err)
			break;
		msleep(20);
	}
	p->last_error = err;
	goto out;
unlock:
	spin_unlock_bh(&ppe_lock);
out:
	rtnl_unlock();
	return err;
}
