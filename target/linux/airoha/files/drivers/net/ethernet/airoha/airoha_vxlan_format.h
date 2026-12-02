/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_FORMAT_H
#define _AIROHA_VXLAN_FORMAT_H

#include <linux/types.h>
#include <linux/string.h>
#include <linux/errno.h>

#define AIROHA_VXLAN_FIRST_SLOT 32
#define AIROHA_VXLAN_SLOTS 32
#define AIROHA_VXLAN_WORDS 17

/* Host byte order. Restricted to untagged IPv4/UDP VXLAN encapsulation. */
struct airoha_vxlan_encap {
	u32 src_ip, dst_ip, vni;
	u16 src_port, dst_port, ip_id;
	u8 tos, ttl;
	u8 dest_mac[6], src_mac[6];
};

static inline bool airoha_vxlan_unicast_ip(u32 ip)
{
	return ip && (ip >> 24) && (ip >> 24) != 127 && (ip >> 28) < 14;
}

static inline bool airoha_vxlan_unicast_mac(const u8 *mac)
{
	return !(mac[0] & 1) &&
	       (mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]);
}

static inline u32 airoha_vxlan_mac_word(const u8 *mac)
{
	return (u32)mac[0] << 24 | (u32)mac[1] << 16 |
	       (u32)mac[2] << 8 | mac[3];
}

/* Reconstructed from hw_nat.ko SHA256 89c0abc8... PpeSetTunnel_table_ToHW
 * and FUN_00142240 (0x142240). word[0] is bank 4's final data register;
 * words[1..16] are banks 0..3. The FE synthesizes lengths/checksums.
 */
static inline int airoha_vxlan_encode(const struct airoha_vxlan_encap *c,
				    u32 words[AIROHA_VXLAN_WORDS])
{
	u32 sum;

	if (!airoha_vxlan_unicast_ip(c->src_ip) ||
	    !airoha_vxlan_unicast_ip(c->dst_ip) || c->vni > 0xffffff ||
	    !c->src_port || c->dst_port != 4789 || !c->ttl ||
	    !airoha_vxlan_unicast_mac(c->dest_mac) ||
	    !airoha_vxlan_unicast_mac(c->src_mac))
		return -EINVAL;

	memset(words, 0, sizeof(u32) * AIROHA_VXLAN_WORDS);
	words[0] = 0x82101245;
	words[1] = airoha_vxlan_mac_word(c->dest_mac);
	words[2] = (u32)c->dest_mac[4] << 24 | (u32)c->dest_mac[5] << 16 |
		   (u32)c->src_mac[0] << 8 | c->src_mac[1];
	words[3] = airoha_vxlan_mac_word(c->src_mac + 2);
	sum = (c->src_ip >> 16) + (c->src_ip & 0xffff) +
	      (c->dst_ip >> 16) + (c->dst_ip & 0xffff);
	while (sum >> 16)
		sum = (sum & 0xffff) + (sum >> 16);
	words[5] = (u32)c->ttl << 24 | (u32)c->tos << 16 | sum;
	words[6] = (u32)c->ip_id << 16;
	words[7] = c->src_ip;
	words[8] = c->dst_ip;
	words[15] = c->vni << 8;
	words[16] = (u32)c->src_port << 16 | c->dst_port;
	return 0;
}

/* PpeSetTunnel_Info: IPv4 types 0/1, action 6 at byte 0x22,
 * enable/index in byte 0x28. Preserve shaper/QoS and reserved low nibble.
 */
static inline int airoha_vxlan_foe_encode(u32 *entry, unsigned int slot)
{
	if (((entry[0] >> 25) & 7) > 1)
		return -EOPNOTSUPP;
	if (slot < 32 || slot > 63)
		return -EINVAL;
	entry[8] = (entry[8] & 0x000fffff) | 0xc0000000;
	entry[10] = (entry[10] & ~0x7fU) | 0x40 | slot;
	return 0;
}

struct airoha_vxlan_slot {
	u32 words[AIROHA_VXLAN_WORDS];
	u32 refs;
	bool poisoned;
};

struct airoha_vxlan_pool {
	struct airoha_vxlan_slot slots[AIROHA_VXLAN_SLOTS];
};

typedef int (*airoha_vxlan_bank_write)(void *ctx, unsigned int slot,
				      unsigned int bank, const u32 data[4]);

/* Caller serializes every pool operation, including notifier invalidation. */
static inline int
airoha_vxlan_slot_program(unsigned int slot, const u32 *words,
			 airoha_vxlan_bank_write write, void *ctx)
{
	u32 control[4] = { 0, 0, 0, words[0] };
	unsigned int bank;
	int err;

	err = write(ctx, slot, 4, control);
	if (err)
		return err;
	for (bank = 0; bank < 4; bank++) {
		err = write(ctx, slot, bank, words + 1 + bank * 4);
		if (err)
			return err;
	}
	return 0;
}

static inline int
airoha_vxlan_slot_get(struct airoha_vxlan_pool *pool, const u32 *words,
		      airoha_vxlan_bank_write write, void *ctx)
{
	struct airoha_vxlan_slot *s;
	int i, err;

	for (i = 0; i < AIROHA_VXLAN_SLOTS; i++) {
		s = &pool->slots[i];
		if (s->poisoned || !s->refs ||
		    memcmp(s->words, words, sizeof(s->words)))
			continue;
		if (s->refs == (u32)~0U)
			return -EOVERFLOW;
		s->refs++;
		return i + AIROHA_VXLAN_FIRST_SLOT;
	}
	for (i = 0; i < AIROHA_VXLAN_SLOTS; i++) {
		s = &pool->slots[i];
		if (s->poisoned || s->refs)
			continue;
		err = airoha_vxlan_slot_program(i + AIROHA_VXLAN_FIRST_SLOT,
					      words, write, ctx);
		if (err) {
			/* Completion is uncertain. Never overwrite this index. */
			s->poisoned = true;
			return err;
		}
		memcpy(s->words, words, sizeof(s->words));
		s->refs = 1;
		return i + AIROHA_VXLAN_FIRST_SLOT;
	}
	return -ENOSPC;
}

/* safe means ALL hardware references of this owner were invalidated. */
static inline int
airoha_vxlan_slot_put(struct airoha_vxlan_pool *pool, unsigned int slot,
		      bool safe, airoha_vxlan_bank_write write, void *ctx)
{
	u32 zero[AIROHA_VXLAN_WORDS] = {};
	struct airoha_vxlan_slot *s;
	int err;

	if (slot < AIROHA_VXLAN_FIRST_SLOT ||
	    slot >= AIROHA_VXLAN_FIRST_SLOT + AIROHA_VXLAN_SLOTS)
		return -EINVAL;
	s = &pool->slots[slot - AIROHA_VXLAN_FIRST_SLOT];
	if (!s->refs)
		return -EINVAL;
	if (!safe)
		s->poisoned = true;
	if (--s->refs)
		return safe ? 0 : -EIO;
	if (s->poisoned)
		return -EIO;
	err = airoha_vxlan_slot_program(slot, zero, write, ctx);
	if (err)
		s->poisoned = true;
	else
		memset(s->words, 0, sizeof(s->words));
	return err;
}
#endif
