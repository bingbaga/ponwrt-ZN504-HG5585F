/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _AIROHA_VXLAN_TABLE_H
#define _AIROHA_VXLAN_TABLE_H

#include <linux/types.h>
#include <linux/string.h>
#include <linux/errno.h>

#define VXLAN_TABLE_CTRL 0x207c
#define VXLAN_TABLE_DATA(i) (0x208c - (i) * 4)

/* The caller owns the controller lock. wait_done must wait for bit31 SET,
 * not clear; readback and programming share this same FE command engine.
 */
struct airoha_vxlan_table_io {
	void *ctx;
	u32 (*read)(void *ctx, u32 reg);
	void (*write)(void *ctx, u32 reg, u32 value);
	int (*wait_done)(void *ctx);
};

static inline int
airoha_vxlan_table_bank_read(const struct airoha_vxlan_table_io *io,
			    bool *failed, unsigned int slot,
			    unsigned int bank, u32 data[4])
{
	u32 result[4] = {};
	unsigned int i;
	int err;

	if (slot >= 64 || bank > 4)
		return -EINVAL;
	if (*failed)
		return -EIO;
	io->write(io->ctx, VXLAN_TABLE_CTRL,
		  (slot << 8) | (bank << 16) | 0x01);
	err = io->wait_done(io->ctx);
	if (err) {
		*failed = true;
		return err;
	}
	if (bank == 4)
		result[3] = io->read(io->ctx, VXLAN_TABLE_DATA(3));
	else
		for (i = 0; i < 4; i++)
			result[i] = io->read(io->ctx, VXLAN_TABLE_DATA(i));
	memcpy(data, result, sizeof(result));
	return 0;
}
#endif
