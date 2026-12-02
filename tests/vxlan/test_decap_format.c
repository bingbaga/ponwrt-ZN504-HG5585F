/* An experiment must preserve the learned outer key and forbid physical TX. */
#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_decap_format.h"
int main(void)
{
 struct airoha_vxlan_decap_candidate c = {
  .src_ip=0xc0000201,.dst_ip=0xc6336402,.vni=237,.slot=37,
  .virtual_if=0xe2,.pse_port=0,
 };
 u32 words[17], foe[20] = {}, orig[20];
 foe[0]=0x50000000;foe[1]=c.src_ip;foe[2]=c.dst_ip;foe[3]=0xd7c512b5;
 foe[4]=0x12340000;foe[8]=0xabcde;foe[10]=0x007f7800;foe[11]=0xabcd1234;
 memcpy(orig,foe,sizeof(orig));
 assert(!airoha_vxlan_decap_candidate_encode(&c,words,foe));
 assert(words[0]==0x80001245 && words[7]==0xc6336402 && words[8]==0xc0000201);
 assert(words[15]==0x0000ed00 && !words[16] && !words[1] && !words[6]);
 assert(!memcmp(foe+1,orig+1,12));
 assert(foe[8]==0xe00abcde && foe[10]==0xe27f7865 && foe[11]==0x72981234);
 assert((foe[4]&0x1e0)==0 && !(foe[0]&(1U<<23)));
 assert(!memcmp(foe+5,orig+5,12));
 c.pse_port=4; assert(!airoha_vxlan_decap_candidate_encode(&c,words,foe));
 assert((foe[4]&0x1e0)==0x80);
 for (int p=1;p<16;p++) {if(p==4)continue;c.pse_port=p;
  assert(airoha_vxlan_decap_candidate_encode(&c,words,foe)==-EINVAL);}
 c.pse_port=0;c.slot=1;assert(airoha_vxlan_decap_candidate_encode(&c,words,foe)==-EINVAL);
 c.slot=32;c.vni=0x1000000;assert(airoha_vxlan_decap_candidate_encode(&c,words,foe)==-EINVAL);
 c.vni=237;foe[0]=0x54000000;assert(airoha_vxlan_decap_candidate_encode(&c,words,foe)==-EOPNOTSUPP);
 memcpy(orig,foe,sizeof(orig));
 assert(airoha_vxlan_decap_foe_equal(orig,foe));
 orig[0]^=0x7fff;assert(airoha_vxlan_decap_foe_equal(orig,foe));
 orig[0]^=1U<<23;assert(!airoha_vxlan_decap_foe_equal(orig,foe));
 memcpy(orig,foe,sizeof(orig));orig[0]^=1U<<24;
 assert(!airoha_vxlan_decap_foe_equal(orig,foe));
 memcpy(orig,foe,sizeof(orig));orig[8]^=1U<<29;
 assert(!airoha_vxlan_decap_foe_equal(orig,foe));
 puts("VXLAN decap candidate wire fields, preserved key and physical-port rejection: PASS");
}
