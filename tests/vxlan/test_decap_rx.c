/* Catch descriptor bit mistakes and mixed-fragment identity acceptance. */
#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_decap_rx.h"
int main(void)
{
 struct airoha_vxlan_decap_rx_id id;
 struct airoha_vxlan_decap_frame f = {};
 const u32 msg0 = 0x1ca60000, msg1 = 0x000f1234, msg2 = 0xe2000000;
 assert(airoha_vxlan_decap_rx_decode(msg0 | 3, msg2 | 17, &id));
 assert(id.marker == 0x7298 && id.virtual_if == 0xe2);
 assert(airoha_vxlan_decap_rx_decode(msg0, 0xf5000000, &id));
 assert(!airoha_vxlan_decap_rx_decode(msg0, 0xf6000000, &id));
 assert(!airoha_vxlan_decap_rx_decode(msg0, 0xe1000000, &id));
 assert(!airoha_vxlan_decap_rx_decode(0x1ca5c000, msg2, &id));
 /* No packet bytes can grant identity to an ordinary descriptor. */
 assert(!airoha_vxlan_decap_rx_decode(0, 0, &id));
 airoha_vxlan_decap_frame_add(&f, true, true, msg0, msg1, msg2);
 assert(!f.complete && f.consistent);
 airoha_vxlan_decap_frame_add(&f, false, false, msg0, msg1, msg2);
 assert(f.complete && f.consistent && f.msg[0] == msg0 && f.msg[1] == msg1);
 airoha_vxlan_decap_frame_add(&f, true, true, msg0, msg1, msg2);
 airoha_vxlan_decap_frame_add(&f, false, false, msg0, msg1, 0xe3000000);
 assert(f.complete && !f.consistent);
 airoha_vxlan_decap_frame_add(&f, true, true, msg0, msg1, msg2);
 airoha_vxlan_decap_frame_add(&f, false, false, msg0, 0x000f1235, msg2);
 assert(!f.consistent);
 airoha_vxlan_decap_frame_add(&f, true, true, msg0, msg1, msg2);
 airoha_vxlan_decap_frame_add(&f, false, false, 0, msg1, msg2);
 assert(!f.consistent);
 airoha_vxlan_decap_frame_add(&f, true, false, 0, 0, 0);
 assert(f.complete && f.consistent && !f.msg[0]);
 puts("VXLAN decap descriptor extraction and complete-frame identity: PASS");
}
