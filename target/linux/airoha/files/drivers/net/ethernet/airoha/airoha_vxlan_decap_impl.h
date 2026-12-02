/* SPDX-License-Identifier: GPL-2.0-only */
/* Included after the private PPE and VXLAN helpers. */
bool airoha_vxlan_decap_receive(struct airoha_ppe *ppe, struct sk_buff *skb,
				const struct airoha_vxlan_decap_frame *f)
{
	struct airoha_vxlan_decap_rx_id id;
	struct airoha_vxlan_decap_record rec = {};
	struct airoha_vxlan *v = ppe->vxlan;
	u8 buffer[28];
	const u8 *p;
	bool marker, outer;

	if (!vxlan_decap_probe || !v || READ_ONCE(v->stopping) || !f->complete)
		return false;
	marker = airoha_vxlan_decap_rx_decode(f->msg[0], f->msg[2], &id);
	p = skb_header_pointer(skb, 0, sizeof(buffer), buffer);
	outer = p && p[0] == 0x45 && p[9] == IPPROTO_UDP &&
		p[20] == 0xd7 && p[21] == 0xc5 && p[22] == 0x12 && p[23] == 0xb5;
	/* Only the explicit lab source port55237 / VXLAN4789 or native marker.
	 * Observation never changes skb identity or drops ordinary packets.
	 */
	if (!marker && !outer)
		return false;
	memcpy(rec.msg, f->msg, sizeof(rec.msg));
	rec.len = skb->len;
	rec.consistent = f->consistent;
	rec.captured = min_t(u32, skb->len, sizeof(rec.bytes));
	if (skb_copy_bits(skb, 0, rec.bytes, rec.captured))
		rec.captured = 0;
	spin_lock_bh(&ppe_lock);
	if (!v->stopping) {
		rec.seq = ++v->probe.packets;
		rec.epoch = v->epoch;
		v->probe.ring[v->probe.records++ % VXLAN_DECAP_RECORDS] = rec;
	}
	spin_unlock_bh(&ppe_lock);
	return false;
}

static int airoha_vxlan_decap_show(struct seq_file *m, void *unused)
{
	struct airoha_ppe *ppe = m->private;
	struct airoha_vxlan *v = ppe->vxlan;
	struct airoha_vxlan_decap_probe *copy;
	u32 n, start, i, j;

	if (!v)
		return -ENODEV;
	copy = kmalloc(sizeof(*copy), GFP_KERNEL);
	if (!copy)
		return -ENOMEM;
	spin_lock_bh(&ppe_lock);
	memcpy(copy, &v->probe, sizeof(*copy));
	spin_unlock_bh(&ppe_lock);
	seq_printf(m, "mode observe packets %llu records %u\n",
		   copy->packets, copy->records);
	n = min_t(u32, copy->records, VXLAN_DECAP_RECORDS);
	start = copy->records - n;
	for (i = 0; i < n; i++) {
		struct airoha_vxlan_decap_record *r =
			&copy->ring[(start + i) % VXLAN_DECAP_RECORDS];

		seq_printf(m, "seq %llu epoch %u msg %08x %08x %08x len %u consistent %u data ",
			   r->seq, r->epoch, r->msg[0], r->msg[1], r->msg[2],
			   r->len, r->consistent);
		for (j = 0; j < r->captured; j++)
			seq_printf(m, "%02x", r->bytes[j]);
		seq_putc(m, '\n');
	}
	kfree(copy);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(airoha_vxlan_decap);
