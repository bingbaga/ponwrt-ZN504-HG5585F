/* SPDX-License-Identifier: GPL-2.0-only */
/* Task1 observe-only hook: every real packet remains in software. */
static unsigned int airoha_vxlan_return_rx(void *priv, struct sk_buff *skb,
                                         const struct nf_hook_state *state)
{
 return NF_ACCEPT;
}
