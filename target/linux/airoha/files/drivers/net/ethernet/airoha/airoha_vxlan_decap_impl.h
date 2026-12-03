/* SPDX-License-Identifier: GPL-2.0-only */
/* Included after the private PPE and VXLAN helpers. */
#include <linux/uaccess.h>
#include <linux/unaligned.h>

/* Runs before GDM/PON dispatch and before scattered-frame assembly. During
 * an armed experiment NO descriptor identity or packet bytes authorize RX.
 * Capture raw DMA fragments and drop all of them until the hardware resets.
 */
bool airoha_vxlan_decap_dma(struct airoha_ppe *ppe, u32 msg0, u32 msg1,
			  u32 msg2, const void *data, unsigned int len)
{
	struct airoha_vxlan *v = ppe->vxlan;
	struct airoha_vxlan_decap_record rec = {};

	if (airoha_vxlan_return_dma(ppe, msg1, data, len))
		return true;
	if (!v || !READ_ONCE(v->probe.state.quarantine))
		return false;
	rec.msg[0] = msg0;
	rec.msg[1] = msg1;
	rec.msg[2] = msg2;
	rec.len = len;
	rec.captured = min_t(u32, len, sizeof(rec.bytes));
	memcpy(rec.bytes, data, rec.captured);
	spin_lock_bh(&ppe_lock);
	rec.seq = ++v->probe.packets;
	rec.epoch = v->epoch;
	/* Keep the earliest fragments, including unrecognized action7 output. */
	if (v->probe.reinject) {
		airoha_vxlan_reinject_record(ppe, &rec);
	} else if (v->probe.records < VXLAN_DECAP_RECORDS) {
		v->probe.ring[v->probe.records++] = rec;
	}
	v->probe.dropped++;
	if (v->probe.programmed && v->probe.budget && !--v->probe.budget)
		mod_delayed_work(system_wq, &v->probe.watchdog, 0);
	spin_unlock_bh(&ppe_lock);
	return true;
}
bool airoha_vxlan_decap_receive(struct airoha_ppe *ppe, struct sk_buff *skb,
				const struct airoha_vxlan_decap_frame *f)
{
	struct airoha_vxlan_decap_rx_id id;
	struct airoha_vxlan_decap_record rec = {};
	struct airoha_vxlan *v = ppe->vxlan;
	u8 buffer[28];
	const u8 *p;
	bool marker, outer, drop = false;

	if (!vxlan_decap_probe || !v || READ_ONCE(v->stopping) || !f->complete)
		return false;
	marker = airoha_vxlan_decap_rx_decode(f->msg[0], f->msg[2], &id);
	p = skb_header_pointer(skb, 0, sizeof(buffer), buffer);
	outer = p && p[0] == 0x45 && p[9] == IPPROTO_UDP &&
		p[20] == 0xd7 && p[21] == 0xc5 && p[22] == 0x12 && p[23] == 0xb5;
	/* Only the explicit lab source port55237 / VXLAN4789 or native marker.
	 * Observation never changes skb identity or drops ordinary packets.
	 */
	if (!marker && !outer &&
	    !(READ_ONCE(v->probe.programmed) &&
	      (f->msg[1] & 0xffff) == READ_ONCE(v->probe.hash)))
		return false;
	memcpy(rec.msg, f->msg, sizeof(rec.msg));
	rec.len = skb->len + ETH_HLEN;
	rec.consistent = f->consistent;
	rec.captured = min_t(u32, skb->len + ETH_HLEN, sizeof(rec.bytes));
	if (skb_copy_bits(skb, -ETH_HLEN, rec.bytes, rec.captured))
		rec.captured = 0;
	spin_lock_bh(&ppe_lock);
	if (!v->stopping) {
		rec.seq = ++v->probe.packets;
		rec.epoch = v->epoch;
		v->probe.ring[v->probe.records++ % VXLAN_DECAP_RECORDS] = rec;
		if (v->probe.programmed &&
		    (marker || outer || (f->msg[1] & 0xffff) == v->probe.hash)) {
			drop = true;
			v->probe.dropped++;
			if (v->probe.budget && !--v->probe.budget)
				mod_delayed_work(system_wq, &v->probe.watchdog, 0);
			if (!airoha_vxlan_decap_active(&v->probe.state, v->epoch))
				mod_delayed_work(system_wq, &v->probe.watchdog, 0);
		}

	}
	spin_unlock_bh(&ppe_lock);
	return drop;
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
	seq_printf(m, "mode %u isolated %u quarantine %u packets %llu records %u dropped %u error %d hash %x slot %u\n",
		   copy->state.mode, copy->isolated, copy->state.quarantine, copy->packets, copy->records,
		   copy->dropped, copy->last_error, copy->hash, copy->candidate.slot);
	seq_printf(m, "stage %u software_flows %u busy_hash %x initialized %u epoch %u\n",
		   copy->stage, copy->software_flows, copy->busy_hash,
		   READ_ONCE(ppe->hw_initialized), READ_ONCE(v->epoch));
	seq_printf(m, "reinject %u ppe %u submitted %u failed %u errors",
		   copy->reinject, copy->reinject_ppe, copy->tx_submitted,
		   copy->tx_failed);
	for (i = 0; i < 6; i++)
		seq_printf(m, " %d", copy->tx_error[i]);
	seq_putc(m, '\n');
	seq_printf(m, "profile %u wed_blocked %u wed_active %u %u\n",
		   copy->reinject_profile,
		   READ_ONCE(ppe->eth->vxlan_reinject_wed_blocked),
		   airoha_wed_is_active(ppe->eth, 0),
		   airoha_wed_is_active(ppe->eth, 1));
	for (i = 0; i < 6; i++)
		seq_printf(m, "tx %u msgs %08x %08x error %d\n", i,
			   copy->tx_msgs[i][0], copy->tx_msgs[i][1], copy->tx_error[i]);
	seq_printf(m, "return_probe hash %x tx %u bind_error %d remove_error %d\n",
		   copy->return_hash, copy->return_tx, copy->return_bind_error,
		   copy->return_remove_error);
	seq_printf(m, "gre_probe slot %u template_error %d remove_error %d\n",
		   copy->gre_slot, copy->gre_template_error, copy->gre_remove_error);
	if (copy->peek_valid) {
		seq_printf(m, "peek hash %x error %d words", copy->peek_hash,
			   copy->peek_error);
		for (i = 0; i < 20; i++)
			seq_printf(m, " %08x", copy->peek_words[i]);
		seq_putc(m, '\n');
	}
	for (i = 0; i < 4; i++)
		seq_printf(m, "gdm %u tx_gate_before %08x after %08x\n",
			   i + 1, copy->tx_gate_before[i], copy->tx_gate_after[i]);
	seq_puts(m, "template");
	for (i = 0; i < 17; i++)
		seq_printf(m, " %08x", copy->words[i]);
	seq_puts(m, "\nwritten_foe");
	for (i = 0; i < 20; i++)
		seq_printf(m, " %08x", copy->written_foe[i]);
	seq_puts(m, "\nreadback_foe");
	for (i = 0; i < 20; i++)
		seq_printf(m, " %08x", copy->returned_foe[i]);
	seq_putc(m, '\n');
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
		if (copy->reinject) {
			seq_printf(m, "learned hash %x error %d words",
				   r->msg[1] & 0xffff, r->learned_error);
			for (j = 0; j < 20; j++)
				seq_printf(m, " %08x", r->learned[j]);
			seq_putc(m, '\n');
		}
	}
	kfree(copy);
	return 0;
}


/* All active rule writes deliberately bypass NPU accounting redirection:
 * the normal !rx_wlan commit would replace our CPU/PPE output with NPU6.
 * This does not mark the packet as WLAN, it selects the raw FOE commit path.
 */
static int airoha_vxlan_decap_stop_locked(struct airoha_vxlan *v)
{
 struct airoha_vxlan_decap_probe *p = &v->probe;
 struct airoha_foe_entry entry = {}, *hwe;
 bool safe = true;
 int err = 0;

 lockdep_assert_held(&ppe_lock);
 if (p->state.mode == VXLAN_DECAP_FAULT)
  return -EIO;
 if (!p->isolated)
  return p->state.mode == VXLAN_DECAP_FAULT ? -EIO : 0;
 p->state.mode = VXLAN_DECAP_QUIESCING;
 if (p->programmed) {
  err = airoha_ppe_foe_commit_entry(v->ppe, &entry, p->hash, true);
  hwe = err ? NULL : airoha_ppe_foe_get_entry_locked(v->ppe, p->hash);
  safe = hwe && !(hwe->ib1 & AIROHA_FOE_IB1_BIND_STATE);
  if (!safe)
   airoha_vxlan_fail_closed(v);
  err = airoha_vxlan_slot_put(&v->pool, p->candidate.slot, safe,
                             airoha_vxlan_write, v);
  if (err) {
   safe = false;
   airoha_vxlan_fail_closed(v);
  }
  /* Quarantine cannot be drained online; never reuse this slot this boot. */
  v->pool.slots[p->candidate.slot - 32].poisoned = true;
 }
 p->programmed = false;
 p->isolated = airoha_vxlan_return_isolated(
     READ_ONCE(v->ppe->eth->vxlan_return_reserved), p->state.quarantine);
 if (p->dev) {
  dev_put(p->dev);
  p->dev = NULL;
 }
 airoha_vxlan_decap_stop(&p->state, safe);
 p->last_error = safe ? 0 : -EIO;
 return p->last_error;
}

static void airoha_vxlan_decap_watchdog(struct work_struct *work)
{
 struct airoha_vxlan_decap_probe *p = container_of(to_delayed_work(work),
                                  struct airoha_vxlan_decap_probe, watchdog);
 struct airoha_vxlan *v = container_of(p, struct airoha_vxlan, probe);

 mutex_lock(&flow_offload_mutex);
 spin_lock_bh(&ppe_lock);
 airoha_vxlan_decap_stop_locked(v);
 spin_unlock_bh(&ppe_lock);
 mutex_unlock(&flow_offload_mutex);
}

static void airoha_vxlan_decap_init(struct airoha_vxlan *v)
{
 INIT_DELAYED_WORK(&v->probe.watchdog, airoha_vxlan_decap_watchdog);
}

static void airoha_vxlan_decap_fini(struct airoha_vxlan *v)
{
 cancel_delayed_work_sync(&v->probe.watchdog);
 mutex_lock(&flow_offload_mutex);
 spin_lock_bh(&ppe_lock);
 airoha_vxlan_decap_stop_locked(v);
 spin_unlock_bh(&ppe_lock);
 mutex_unlock(&flow_offload_mutex);
}

/* Called with flow_offload_mutex held. Scan one SRAM entry per lock hold;
 * no automatic rules can be installed while isolated is set.
 */
static int airoha_vxlan_decap_isolate(struct airoha_vxlan *v)
{
 struct airoha_ppe *ppe = v->ppe;
 unsigned int i, total = airoha_ppe_get_total_num_entries(ppe);
 int err = 0;

 spin_lock_bh(&ppe_lock);
 v->probe.stage = 2;
 v->probe.software_flows = atomic_read(&ppe->eth->flow_table.nelems);
 if (!ppe->hw_initialized || v->stopping || v->fatal || v->controller_failed ||
     v->probe.isolated || v->probe.state.quarantine ||
     v->probe.state.mode != VXLAN_DECAP_OBSERVE ||
     !list_empty(&v->flows) || atomic_read(&ppe->eth->flow_table.nelems)) {
  spin_unlock_bh(&ppe_lock);
  return -EBUSY;
 }
 v->probe.isolated = true;
 spin_unlock_bh(&ppe_lock);
 for (i = 0; i < total; i++) {
  struct airoha_foe_entry *hwe;

  spin_lock_bh(&ppe_lock);
  hwe = airoha_ppe_foe_get_entry_locked(ppe, i);
  if (!hwe)
   err = -EIO;
  else if (FIELD_GET(AIROHA_FOE_IB1_BIND_STATE, hwe->ib1) == AIROHA_FOE_STATE_BIND)
   err = -EBUSY;
  if (err)
   v->probe.busy_hash = i;
  spin_unlock_bh(&ppe_lock);
  if (err)
   break;
  cond_resched();
 }
 if (err) {
  spin_lock_bh(&ppe_lock);
  v->probe.isolated = false;
  spin_unlock_bh(&ppe_lock);
 }
 if (!err)
  v->probe.stage = 3;
 return err;
}

static int airoha_vxlan_decap_slot(struct airoha_vxlan *v)
{
 u32 data[4];
 unsigned int slot, bank, j;
 int err;

 lockdep_assert_held(&ppe_lock);
 for (slot = 32; slot < 64; slot++) {
  bool empty = true;
  struct airoha_vxlan_slot *s = &v->pool.slots[slot - 32];

  if (s->refs || s->poisoned)
   continue;
  for (bank = 0; bank < 5; bank++) {
   err = airoha_vxlan_table_read(v, slot, bank, data);
   if (err)
    return err;
   for (j = 0; j < 4; j++)
    empty &= !data[j];
  }
  if (empty)
   return slot;
 }
 return -ENOSPC;
}

static int airoha_vxlan_decap_start(struct airoha_vxlan *v, int ifindex,
                                   u32 src, u32 dst, u32 vni, u32 port)
{
 struct airoha_vxlan_decap_probe *p = &v->probe;
 struct airoha_vxlan_decap_candidate c = {
  .src_ip = src, .dst_ip = dst, .vni = vni, .virtual_if = 0xe2, .pse_port = port,
 };
 struct airoha_foe_entry entry, *hwe;
 struct net_device *dev;
 u32 data[4], observed_hash = ~0U;
 unsigned int i, bank;
 int err, slot;

 p->stage = 1;

 /* Native PPE1 recirculation requires independent egress containment.
  * Only CPU0 output is allowed in the first stripping experiment.
  */
 if (port != 0 || vni > 0xffffff)
  return -EINVAL;
 /* RTNL is acquired by trylock because normal offload may use the inverse
  * order with trylock. A retry is preferable to blocking a netdev teardown.
  */
 if (!rtnl_trylock())
  return -EAGAIN;
 dev = __dev_get_by_index(&init_net, ifindex);
 if (!dev || !netif_is_vxlan(dev) || !(dev->flags & IFF_UP) ||
     be32_to_cpu(((struct vxlan_dev *)netdev_priv(dev))->cfg.vni) != vni) {
  err = -EINVAL;
  goto out_rtnl;
 }
 dev_hold(dev);
 /* Keep RTNL throughout isolation and publication: the device config/UP
  * state cannot change between validation and the FOE commit.
  */
 err = airoha_vxlan_decap_isolate(v);
 if (err)
  goto put_dev;
 spin_lock_bh(&ppe_lock);
 for (i = 0; i < min_t(u32, p->records, VXLAN_DECAP_RECORDS); i++) {
  struct airoha_vxlan_decap_record *r = &p->ring[(p->records - 1 - i) % VXLAN_DECAP_RECORDS];
  const u8 *ip = r->bytes + ETH_HLEN;

  if (!r->consistent || r->captured < ETH_HLEN + 36 || r->epoch != v->epoch ||
      ip[0] != 0x45 || ip[9] != IPPROTO_UDP ||
      get_unaligned_be32(ip + 12) != src || get_unaligned_be32(ip + 16) != dst ||
      get_unaligned_be16(ip + 20) != 55237 || get_unaligned_be16(ip + 22) != 4789 ||
      ip[28] != 8 || get_unaligned_be32(ip + 32) != vni << 8)
   continue;
  observed_hash = r->msg[1] & 0xffff;
  break;
 }
 if (observed_hash >= airoha_ppe_get_total_num_entries(v->ppe)) {
  err = -EAGAIN;
  goto abort;
 }
 hwe = airoha_ppe_foe_get_entry_locked(v->ppe, observed_hash);
 if (!hwe || FIELD_GET(AIROHA_FOE_IB1_BIND_STATE, hwe->ib1) != AIROHA_FOE_STATE_UNBIND ||
     FIELD_GET(AIROHA_FOE_IB1_BIND_PACKET_TYPE, hwe->ib1) != PPE_PKT_TYPE_IPV4_HNAPT ||
     !(hwe->ib1 & AIROHA_FOE_IB1_BIND_UDP) ||
     hwe->ipv4.orig_tuple.src_ip != src || hwe->ipv4.orig_tuple.dest_ip != dst ||
     hwe->ipv4.orig_tuple.src_port != 55237 || hwe->ipv4.orig_tuple.dest_port != 4789) {
  err = -ESTALE;
  goto abort;
 }
 memcpy(&entry, hwe, sizeof(entry));
 slot = airoha_vxlan_decap_slot(v);
 if (slot < 0) {
  err = slot;
  goto abort;
 }
 c.slot = slot;
 p->stage = 4;
 err = airoha_vxlan_decap_candidate_encode(&c, p->words, (u32 *)&entry);
 if (err)
  goto abort;
 err = airoha_vxlan_decap_arm(&p->state, v->epoch, true);
 if (err)
  goto abort;
 p->candidate = c;
 p->hash = observed_hash;
 p->dev = dev;
 p->budget = 64;
 p->dropped = 0;
 p->programmed = true;
 v->pool.slots[slot - 32].refs = 1;
 memcpy(v->pool.slots[slot - 32].words, p->words, sizeof(p->words));
 /* Start the watchdog before programming any hardware reference. */
 mod_delayed_work(system_wq, &p->watchdog, 2 * HZ);
 err = airoha_vxlan_slot_program(slot, p->words, airoha_vxlan_write, v);
 for (bank = 0; !err && bank < 5; bank++) {
  err = airoha_vxlan_table_read(v, slot, bank, data);
  if (!err && (bank == 4 ? data[3] != p->words[0] :
              memcmp(data, p->words + 1 + bank * 4, sizeof(data))))
   err = -EIO;
 }
 if (err)
  goto stop;
 hwe = airoha_ppe_foe_get_entry_locked(v->ppe, p->hash);
 if (!hwe || p->state.epoch != v->epoch ||
     FIELD_GET(AIROHA_FOE_IB1_BIND_STATE, hwe->ib1) != AIROHA_FOE_STATE_UNBIND ||
     memcmp(&hwe->ipv4.orig_tuple, &entry.ipv4.orig_tuple,
            sizeof(entry.ipv4.orig_tuple))) {
  err = -ESTALE;
  goto stop;
 }
 entry.ib1 &= ~(AIROHA_FOE_IB1_BIND_STATE | AIROHA_FOE_IB1_BIND_TUNNEL_DECAP |
                AIROHA_FOE_IB1_BIND_TTL);
 entry.ib1 |= FIELD_PREP(AIROHA_FOE_IB1_BIND_STATE, AIROHA_FOE_STATE_BIND);
 /* Keep the outer tuple as the rewrite tuple for this stripping-only probe.
  * No inner-flow action is attached to the outer-only lookup key.
  */
 entry.ipv4.new_tuple = entry.ipv4.orig_tuple;
 entry.ipv4.ib2 &= ~(AIROHA_FOE_IB2_NBQ | AIROHA_FOE_IB2_PSE_QOS |
                     AIROHA_FOE_IB2_FAST_PATH);
 entry.ipv4.data &= ~(AIROHA_FOE_CHANNEL | AIROHA_FOE_QID | AIROHA_FOE_SHAPER_ID);
 entry.ipv4.data |= FIELD_PREP(AIROHA_FOE_SHAPER_ID, 0x7f);
 memcpy(p->written_foe, &entry, sizeof(entry));
 p->records = 0;
 p->stage = 5;
 airoha_vxlan_decap_latch(&p->state);
 err = airoha_ppe_foe_commit_entry(v->ppe, &entry, p->hash, true);
 hwe = err ? NULL : airoha_ppe_foe_get_entry_locked(v->ppe, p->hash);
 if (!hwe) {
  err = -EIO;
  goto stop;
 }
 memcpy(p->returned_foe, hwe, sizeof(*hwe));
 if (!airoha_vxlan_decap_foe_equal((u32 *)&entry, (u32 *)hwe)) {
  err = -EIO;
  goto stop;
 }
 p->state.mode = VXLAN_DECAP_CAPTURE;
 p->stage = 6;
 p->last_error = 0;
 spin_unlock_bh(&ppe_lock);
 rtnl_unlock();
 return 0;
stop:
 airoha_vxlan_decap_stop_locked(v);
 p->last_error = err;
 spin_unlock_bh(&ppe_lock);
 rtnl_unlock();
 return err;
abort:
 p->isolated = false;
 p->last_error = err;
 spin_unlock_bh(&ppe_lock);
put_dev:
 dev_put(dev);
 rtnl_unlock();
 return err;
out_rtnl:
 rtnl_unlock();
 return err;
}

static int airoha_vxlan_decap_open(struct inode *inode, struct file *file)
{
 return single_open(file, airoha_vxlan_decap_show, inode->i_private);
}

static ssize_t airoha_vxlan_decap_write(struct file *file, const char __user *buf,
                                       size_t len, loff_t *ppos)
{
 struct airoha_ppe *ppe = file_inode(file)->i_private;
 struct airoha_vxlan *v = ppe->vxlan;
 char command[128], extra;
 unsigned int ifindex, src, dst, vni, port;
 int err;

 if (!capable(CAP_NET_ADMIN) || !v || !vxlan_decap_probe)
  return -EPERM;
 if (!len || len >= sizeof(command))
  return -EINVAL;
 if (copy_from_user(command, buf, len))
  return -EFAULT;
 command[len] = 0;
 if (sysfs_streq(command, "stop")) {
  cancel_delayed_work_sync(&v->probe.watchdog);
  mutex_lock(&flow_offload_mutex);
  if (v->ret.enabled)
   airoha_vxlan_return_stop(v);
  spin_lock_bh(&ppe_lock);
  err = airoha_vxlan_decap_stop_locked(v);
  spin_unlock_bh(&ppe_lock);
 } else if (sscanf(command, "inject %u %u %c", &ifindex, &port, &extra) == 2) {
  mutex_lock(&flow_offload_mutex);
  err = airoha_vxlan_reinject_start(v, ifindex, port, 0);
 } else if (sscanf(command, "inject_wan %u %u %c", &ifindex, &port, &extra) == 2) {
  mutex_lock(&flow_offload_mutex);
  err = airoha_vxlan_reinject_start(v, ifindex, port, 1);
 } else if (sscanf(command, "bind_cpu %u %c", &ifindex, &extra) == 1) {
  mutex_lock(&flow_offload_mutex);
  err = airoha_vxlan_return_probe_start(v, ifindex, false, false);
 } else if (sscanf(command, "nat_lan %u %c", &ifindex, &extra) == 1) {
  mutex_lock(&flow_offload_mutex);
  err = airoha_vxlan_return_probe_start(v, ifindex, true, false);
 } else if (sscanf(command, "gre_lan %u %c", &ifindex, &extra) == 1) {
  mutex_lock(&flow_offload_mutex);
  err = airoha_vxlan_return_probe_start(v, ifindex, true, true);
 } else if (sysfs_streq(command, "return_observe") ||
            sysfs_streq(command, "start_return")) {
  mutex_lock(&flow_offload_mutex);
  err = airoha_vxlan_return_start(v, sysfs_streq(command, "return_observe"));
 } else if (sysfs_streq(command, "stop_return")) {
  mutex_lock(&flow_offload_mutex);
  airoha_vxlan_return_stop(v);
  err = 0;
 } else if (sysfs_streq(command, "park_pon") ||
            sysfs_streq(command, "reserve_return")) {
  mutex_lock(&flow_offload_mutex);
  err = -EBUSY;
  if (rtnl_trylock()) {
   if (sysfs_streq(command, "park_pon")) {
    err = airoha_vxlan_park_pon(ppe->eth);
   } else if (!rcu_access_pointer(ppe->eth->npu) &&
              list_empty(&ppe->wed_block_cb_list) &&
              airoha_wed_block_attach(ppe->eth)) {
    err = airoha_vxlan_decap_isolate(v);
    if (!err) {
     err = airoha_vxlan_reserve_ports(ppe->eth);
     /* No automatic BIND in this acceptance stage, even on errors. */
     if (err && !READ_ONCE(ppe->eth->vxlan_return_reserved))
      v->probe.isolated = false;
    }
   }
   rtnl_unlock();
  }
 } else if (sysfs_streq(command, "fence_wed")) {
  mutex_lock(&flow_offload_mutex);
  err = airoha_wed_block_attach(ppe->eth) ? 0 : -EBUSY;
 } else if (sscanf(command, "peek %x %c", &src, &extra) == 1) {
  struct airoha_foe_entry *hwe;

  mutex_lock(&flow_offload_mutex);
  spin_lock_bh(&ppe_lock);
  err = -ERANGE;
  memset(v->probe.peek_words, 0, sizeof(v->probe.peek_words));
  if (ppe->hw_initialized && src < airoha_ppe_get_total_num_entries(ppe)) {
   hwe = airoha_ppe_foe_get_entry_locked(ppe, src);
   err = hwe ? 0 : -EIO;
   if (hwe)
    memcpy(v->probe.peek_words, hwe, sizeof(v->probe.peek_words));
  }
  v->probe.peek_hash = src;
  v->probe.peek_error = err;
  v->probe.peek_valid = true;
  spin_unlock_bh(&ppe_lock);
 } else {
  if (sscanf(command, "arm %u %x %x %u %u %c", &ifindex, &src, &dst, &vni, &port, &extra) != 5)
   return -EINVAL;
  mutex_lock(&flow_offload_mutex);
  err = airoha_vxlan_decap_start(v, ifindex, src, dst, vni, port);
 }
 mutex_unlock(&flow_offload_mutex);
 if (err)
  WRITE_ONCE(v->probe.last_error, err);
 return err ? err : len;
}

static const struct file_operations airoha_vxlan_decap_fops = {
 .owner = THIS_MODULE, .open = airoha_vxlan_decap_open,
 .read = seq_read, .write = airoha_vxlan_decap_write,
 .llseek = seq_lseek, .release = single_release,
};
