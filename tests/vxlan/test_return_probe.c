#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_return_probe.h"
int main(void)
{
 struct airoha_vxlan_return_probe_gate g = {
  .reserved = true, .isolated = true, .quarantine = true,
  .wed_fenced = true, .routes_safe = true, .tx_blocked = true,
  .hash = 0x2c84,
 };
 assert(airoha_vxlan_return_probe_admit(&g));
 g.external_users = 1; assert(!airoha_vxlan_return_probe_admit(&g)); g.external_users = 0;
 g.reserved = false; assert(!airoha_vxlan_return_probe_admit(&g)); g.reserved = true;
 g.isolated = false; assert(!airoha_vxlan_return_probe_admit(&g)); g.isolated = true;
 g.quarantine = false; assert(!airoha_vxlan_return_probe_admit(&g)); g.quarantine = true;
 g.wed_fenced = false; assert(!airoha_vxlan_return_probe_admit(&g)); g.wed_fenced = true;
 g.routes_safe = false; assert(!airoha_vxlan_return_probe_admit(&g)); g.routes_safe = true;
 g.tx_blocked = false; assert(!airoha_vxlan_return_probe_admit(&g)); g.tx_blocked = true;
 g.hash = 0x0c84; assert(!airoha_vxlan_return_probe_admit(&g));
 g.hash = 0x4000; assert(!airoha_vxlan_return_probe_admit(&g));
 assert(airoha_vxlan_return_tx_gate_allowed(false, false, 1, 0));
 assert(!airoha_vxlan_return_tx_gate_allowed(false, true, 1, 0xffffffff));
 assert(!airoha_vxlan_return_tx_gate_allowed(true, false, 1, 0xffffffff));
 assert(airoha_vxlan_return_tx_gate_allowed(true, true, 1, 0xffffffff));
 assert(!airoha_vxlan_return_tx_gate_allowed(true, true, 2, 0xffffffff));
 assert(!airoha_vxlan_return_tx_gate_allowed(true, true, 3, 0xffffffff));
 assert(!airoha_vxlan_return_tx_gate_allowed(true, true, 4, 0xffffffff));
 assert(!airoha_vxlan_return_tx_gate_allowed(true, true, 1, 1));
 puts("VXLAN reserved CPU-output probe admission: PASS");
}
