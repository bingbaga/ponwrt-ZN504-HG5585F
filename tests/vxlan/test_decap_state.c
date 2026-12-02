/* Stop accepting output after expiry/epoch change; uncertain teardown is terminal. */
#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_decap_state.h"
int main(void)
{
 struct airoha_vxlan_decap_state s = {};
 assert(!airoha_vxlan_decap_active(&s,7));
 assert(airoha_vxlan_decap_arm(&s,7,false)==-EAGAIN);
 assert(!airoha_vxlan_decap_arm(&s,7,true));
 assert(s.mode==VXLAN_DECAP_ARMED && airoha_vxlan_decap_active(&s,7));
 assert(!airoha_vxlan_decap_active(&s,8));
 assert(airoha_vxlan_decap_arm(&s,7,true)==-EBUSY);
 s.mode=VXLAN_DECAP_CAPTURE;
 assert(airoha_vxlan_decap_active(&s,7));
 airoha_vxlan_decap_stop(&s,false);assert(s.mode==VXLAN_DECAP_FAULT);
 assert(airoha_vxlan_decap_arm(&s,7,true)==-EBUSY);
 airoha_vxlan_decap_stop(&s,true);assert(s.mode==VXLAN_DECAP_FAULT);
 s=(struct airoha_vxlan_decap_state){};
 assert(!airoha_vxlan_decap_arm(&s,9,true));
 airoha_vxlan_decap_stop(&s,true);assert(!airoha_vxlan_decap_active(&s,9));
 assert(!airoha_vxlan_decap_arm(&s,10,true));
 puts("VXLAN decap admission, epoch and terminal-fault state: PASS");
}
