#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_return_domain.h"
int main(void)
{
 assert(airoha_vxlan_pon_parkable(false, false, 0, false));
 assert(!airoha_vxlan_pon_parkable(true, false, 0, false));
 assert(!airoha_vxlan_pon_parkable(false, true, 0, false));
 assert(!airoha_vxlan_pon_parkable(false, false, 1, false));
 assert(!airoha_vxlan_pon_parkable(false, false, 0, true));
 assert(airoha_vxlan_domain_port(false, 8) == 8);
 assert(airoha_vxlan_domain_port(true, 8) == 15);
 assert(airoha_vxlan_domain_port(true, 4) == 4);
 assert(airoha_vxlan_domain_port(true, 15) == 15);
 assert(airoha_vxlan_reserved_inject_ready(true, true, false, true));
 assert(!airoha_vxlan_reserved_inject_ready(false, true, false, true));
 assert(!airoha_vxlan_reserved_inject_ready(true, false, false, true));
 assert(!airoha_vxlan_reserved_inject_ready(true, true, true, true));
 assert(!airoha_vxlan_reserved_inject_ready(true, true, false, false));
 assert(airoha_vxlan_return_isolated(true, false));
 assert(airoha_vxlan_return_isolated(true, true));
 assert(airoha_vxlan_return_isolated(false, true));
 assert(!airoha_vxlan_return_isolated(false, false));
 puts("VXLAN parked PON admission and reserved physical forwarding: PASS");
}
