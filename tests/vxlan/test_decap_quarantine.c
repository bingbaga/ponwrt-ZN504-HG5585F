#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_decap_state.h"
int main(void)
{
 struct airoha_vxlan_decap_state s = {};
 assert(!airoha_vxlan_decap_drop_dma(&s));
 assert(!airoha_vxlan_decap_arm(&s,1,true));
 airoha_vxlan_decap_latch(&s);
 assert(airoha_vxlan_decap_drop_dma(&s));
 airoha_vxlan_decap_stop(&s,true);
 assert(airoha_vxlan_decap_drop_dma(&s));
 assert(airoha_vxlan_decap_arm(&s,2,true)==-EBUSY);
 s=(struct airoha_vxlan_decap_state){};
 assert(!airoha_vxlan_decap_arm(&s,1,true));
 airoha_vxlan_decap_latch(&s);
 airoha_vxlan_decap_stop(&s,false);
 assert(airoha_vxlan_decap_drop_dma(&s));
 puts("VXLAN all-DMA quarantine stays latched through stop/fault until reboot: PASS");
}
