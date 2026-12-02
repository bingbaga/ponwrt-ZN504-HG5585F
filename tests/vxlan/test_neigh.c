/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define current get_current() /* Kernel task macro must not collide with helpers. */
#include "airoha_vxlan_neigh.h"

int main(void)
{
 const struct airoha_vxlan_neigh_key underlay = {
  .ifindex = 3, .addr = 0xc0a8c701, .mac = {0x48,0xa9,0x8a,0x61,0xf5,0x1d},
 };
 const u8 inner[6] = {0xe6,7,0xee,0x0c,9,0x51};
 struct airoha_vxlan_neigh_key event = underlay;
 /* A NUD refresh retaining the programmed MAC must preserve BIND. */
 assert(!airoha_vxlan_neigh_changed(&underlay, 19, inner, &event, true));
 /* An unrelated LAN neighbour, including a failed one, cannot retire it. */
 event.ifindex = 12;
 event.addr = 0xc0a863fa;
 assert(!airoha_vxlan_neigh_changed(&underlay, 19, inner, &event, false));
 /* Another host on the underlay is unrelated to the selected next hop. */
 event.ifindex = 3;
 assert(!airoha_vxlan_neigh_changed(&underlay, 19, inner, &event, false));
 event = underlay;
 assert(airoha_vxlan_neigh_changed(&underlay, 19, inner, &event, false));
 event.mac[5] ^= 1;
 assert(airoha_vxlan_neigh_changed(&underlay, 19, inner, &event, true));
 /* The VXLAN inner L2 neighbour is another dependency, even via a gateway. */
 event.ifindex = 19;
 memcpy(event.mac, inner, 6);
 assert(!airoha_vxlan_neigh_changed(&underlay, 19, inner, &event, true));
 assert(airoha_vxlan_neigh_changed(&underlay, 19, inner, &event, false));
 event.mac[5] ^= 1;
 assert(airoha_vxlan_neigh_changed(&underlay, 19, inner, &event, true));
 /* Reject a stale pre-notifier rule MAC and IPv4 via an IPv6 next hop. */
 assert(airoha_vxlan_neigh_usable(inner, inner, true, true));
 assert(!airoha_vxlan_neigh_usable(inner, inner, true, false));
 assert(!airoha_vxlan_neigh_usable(inner, inner, false, true));
 memcpy(event.mac, inner, 6);
 event.mac[5] ^= 1;
 assert(!airoha_vxlan_neigh_usable(inner, event.mac, true, true));
 puts("VXLAN neighbour invalidation tests: PASS");
 return 0;
}
