/* SPDX-License-Identifier: GPL-2.0-only */
/* Included by the private VXLAN backend. Fixed configuration reads only. */
struct airoha_vxlan_domain_regs {
	u32 global, flow, table, hash, cpu[2];
};

static int airoha_vxlan_domains_show(struct seq_file *m, void *unused)
{
	struct airoha_ppe *ppe = m->private;
	struct airoha_eth *eth = ppe->eth;
	struct airoha_vxlan *v = ppe->vxlan;
	struct airoha_vxlan_domain_regs regs[2] = {};
	u32 gdm_fwd[4], gdm_ingress[4], cdm_fwd[2];
	u32 epoch, count, i, port;
	unsigned long captured;
	bool initialized, stopping, quarantine;

	if (!v)
		return -ENODEV;
	count = min_t(u32, eth->soc->num_ppe, ARRAY_SIZE(regs));
	/* Offload setup and QDMA migration use this mutex. MMIO reads below
	 * never issue SRAM commands, clear counters, or change routing.
	 * GDM open/stop may run under RTNL: this is a bounded observation,
	 * not an atomic snapshot of every forwarding register.
	 */
	mutex_lock(&flow_offload_mutex);
	spin_lock_bh(&ppe_lock);
	captured = jiffies;
	epoch = v->epoch;
	initialized = ppe->hw_initialized;
	stopping = v->stopping;
	quarantine = v->probe.state.quarantine;
	for (i = 0; i < count; i++) {
		regs[i].global = airoha_fe_rr(eth, REG_PPE_GLO_CFG(i));
		regs[i].flow = airoha_fe_rr(eth, REG_PPE_PPE_FLOW_CFG(i));
		regs[i].table = airoha_fe_rr(eth, REG_PPE_TB_CFG(i));
		regs[i].hash = airoha_fe_rr(eth, REG_PPE_TB_HASH_CFG(i));
		regs[i].cpu[0] = airoha_fe_rr(eth, REG_PPE_DFT_CPORT(i, 0));
		regs[i].cpu[1] = airoha_fe_rr(eth, REG_PPE_DFT_CPORT(i, 8));
	}
	for (i = 0; i < ARRAY_SIZE(gdm_fwd); i++) {
		gdm_fwd[i] = airoha_fe_rr(eth, REG_GDM_FWD_CFG(i + 1));
		gdm_ingress[i] = airoha_fe_rr(eth, REG_GDM_INGRESS_CFG(i + 1));
	}
	for (i = 0; i < ARRAY_SIZE(cdm_fwd); i++)
		cdm_fwd[i] = airoha_fe_rr(eth, REG_CDM_FWD_CFG(i + 1));
	spin_unlock_bh(&ppe_lock);
	mutex_unlock(&flow_offload_mutex);

	seq_printf(m, "version 1 jiffies %lu epoch %u initialized %u stopping %u quarantine %u ppes %u\n",
		   captured, epoch, initialized, stopping, quarantine, count);
	for (i = 0; i < count; i++) {
		seq_printf(m, "ppe %u global@%04x=%08x flow@%04x=%08x table@%04x=%08x hash@%04x=%08x\n",
			   i, REG_PPE_GLO_CFG(i), regs[i].global,
			   REG_PPE_PPE_FLOW_CFG(i), regs[i].flow,
			   REG_PPE_TB_CFG(i), regs[i].table,
			   REG_PPE_TB_HASH_CFG(i), regs[i].hash);
		seq_printf(m, "ppe %u cpu0@%04x=%08x cpu8@%04x=%08x\n",
			   i, REG_PPE_DFT_CPORT(i, 0), regs[i].cpu[0],
			   REG_PPE_DFT_CPORT(i, 8), regs[i].cpu[1]);
		for (port = 0; port < 16; port++)
			seq_printf(m, "ppe %u input_port %u default_cpu_port %u\n",
				   i, port, (regs[i].cpu[port / 8] >>
					     ((port % 8) * 4)) & 0xf);
	}
	for (i = 0; i < ARRAY_SIZE(gdm_fwd); i++)
		seq_printf(m, "gdm %u fwd@%04x=%08x ingress@%04x=%08x\n",
			   i + 1, REG_GDM_FWD_CFG(i + 1), gdm_fwd[i],
			   REG_GDM_INGRESS_CFG(i + 1), gdm_ingress[i]);
	for (i = 0; i < ARRAY_SIZE(cdm_fwd); i++)
		seq_printf(m, "cdm %u fwd@%04x=%08x\n", i + 1,
			   REG_CDM_FWD_CFG(i + 1), cdm_fwd[i]);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(airoha_vxlan_domains);
