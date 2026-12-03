#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_return_live.h"
int main(void)
{
 struct airoha_vxlan_return_admission g = {
  .reserved=true, .enabled=true, .confirmed=true, .reply=true,
  .seen_reply=true, .flow_owned=true, .snat=true, .proto=17,
 };
 struct airoha_vxlan_return_lease a={.ifindex=31,.vni=237,.epoch=7,.cookie=0x1000};
 struct airoha_vxlan_return_lease b=a;
 unsigned char p[28]={0x45,0,0,28,0,0,0x40,0,64,17,0,0,10,10,0,1,10,0,0,2,0x9c,0x42,0x9c,0x41,0,8,0x12,0x34};
 assert(airoha_vxlan_return_admit_live(&g));
 g.flow_owned=false;assert(!airoha_vxlan_return_admit_live(&g));g.flow_owned=true;
 g.dying=true;assert(!airoha_vxlan_return_admit_live(&g));g.dying=false;
 g.expired=true;assert(!airoha_vxlan_return_admit_live(&g));g.expired=false;
 g.reserved=false;assert(!airoha_vxlan_return_admit_live(&g));g.reserved=true;
 g.confirmed=false;assert(!airoha_vxlan_return_admit_live(&g));g.confirmed=true;
 g.reply=false;assert(!airoha_vxlan_return_admit_live(&g));g.reply=true;
 g.snat=false;assert(!airoha_vxlan_return_admit_live(&g));g.snat=true;
 g.dnat=true;assert(!airoha_vxlan_return_admit_live(&g));g.dnat=false;
 g.zone=1;assert(!airoha_vxlan_return_admit_live(&g));g.zone=0;
 g.proto=6;assert(!airoha_vxlan_return_admit_live(&g));g.proto=17;
 assert(airoha_vxlan_return_same_lease(&a,&b));
 b.vni++;assert(!airoha_vxlan_return_same_lease(&a,&b));b=a;
 b.ifindex++;assert(!airoha_vxlan_return_same_lease(&a,&b));b=a;
 b.epoch++;assert(!airoha_vxlan_return_same_lease(&a,&b));b=a;
 b.cookie++;assert(!airoha_vxlan_return_same_lease(&a,&b));
 assert(airoha_vxlan_return_packet_ok(p,28,28,0x0a0a0001,0x0a000002,40002,40001));
 p[8]=1;assert(!airoha_vxlan_return_packet_ok(p,28,28,0x0a0a0001,0x0a000002,40002,40001));p[8]=64;
 p[7]=1;assert(!airoha_vxlan_return_packet_ok(p,28,28,0x0a0a0001,0x0a000002,40002,40001));p[7]=0;
 assert(!airoha_vxlan_return_packet_ok(p,28,1600,0x0a0a0001,0x0a000002,40002,40001));
 assert(airoha_vxlan_return_action(false,false,true,false)==AIROHA_RETURN_PASS);
 assert(airoha_vxlan_return_action(true,true,true,false)==AIROHA_RETURN_PASS);
 assert(airoha_vxlan_return_action(true,false,false,false)==AIROHA_RETURN_LEARN);
 assert(airoha_vxlan_return_action(true,false,false,true)==AIROHA_RETURN_PASS);
 assert(airoha_vxlan_return_action(true,false,true,false)==AIROHA_RETURN_SEND);
 assert(airoha_vxlan_return_route_profile(true,false,false,0));
 assert(!airoha_vxlan_return_route_profile(false,false,false,0));
 assert(!airoha_vxlan_return_route_profile(true,true,false,0));
 assert(!airoha_vxlan_return_route_profile(true,false,true,0));
 assert(!airoha_vxlan_return_route_profile(true,false,false,1));
 assert(!airoha_vxlan_return_neighbour_changed(31,0x0a000001,31,0x0a000002,true,false));
 assert(!airoha_vxlan_return_neighbour_changed(31,0x0a000001,32,0x0a000001,false,true));
 assert(!airoha_vxlan_return_neighbour_changed(31,0x0a000001,31,0x0a000001,true,true));
 assert(airoha_vxlan_return_neighbour_changed(31,0x0a000001,31,0x0a000001,false,true));
 assert(airoha_vxlan_return_neighbour_changed(31,0x0a000001,31,0x0a000001,true,false));
 assert(airoha_vxlan_return_related_orig(0xc0a863b3,0x0a0a0001,40001,40002,0xc0a863b3,0x0a0a0001,40001,40002));
 assert(!airoha_vxlan_return_related_orig(0xc0a863b3,0x0a0a0001,40001,40002,0xc0a863b3,0x0a0a0001,40003,40002));
 /* A 1228-byte validated IP packet returns as 1024+218-byte DMA chunks.
  * Learning uses the owned original length, while real RX stays strict.
  */
 p[2]=4;p[3]=0xcc;p[24]=4;p[25]=0xb8;
 assert(!airoha_vxlan_return_packet_ok(p,28,1010,0x0a0a0001,0x0a000002,40002,40001));
 assert(airoha_vxlan_return_learning_ok(p,1010,1228,0x0a0a0001,0x0a000002,40002,40001));
 assert(!airoha_vxlan_return_learning_ok(p,27,1228,0x0a0a0001,0x0a000002,40002,40001));
 assert(!airoha_vxlan_return_learning_ok(p,1010,1229,0x0a0a0001,0x0a000002,40002,40001));
 assert(!airoha_vxlan_return_learning_ok(p,1010,1228,0x0a0a0001,0x0a000002,40002,40003));
 p[25]--;assert(!airoha_vxlan_return_learning_ok(p,1010,1228,0x0a0a0001,0x0a000002,40002,40001));p[25]++;
 p[7]=1;assert(!airoha_vxlan_return_learning_ok(p,1010,1228,0x0a0a0001,0x0a000002,40002,40001));p[7]=0;
 puts("VXLAN live return flow/conntrack/VNI lease and packet fallback: PASS");
}
