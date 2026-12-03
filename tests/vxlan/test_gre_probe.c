#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_gre_probe.h"
int main(void)
{
 u32 e[20]={},words[AIROHA_VXLAN_WORDS];
 u8 dm[6]={2,1,2,3,4,5},sm[6]={2,6,7,8,9,10};
 e[0]=0x61000000;e[1]=0xc0a8c701;e[2]=0xc0a8c764;e[3]=0xd7c512b5;
 e[4]=0x12345678;e[5]=e[1];e[6]=e[2];e[7]=e[3];e[8]=0x000abcde;e[10]=0x007f0000;
 assert(!airoha_gre_probe_encode(e,32));
 assert(e[5]==0x0a1e0002 && e[6]==0xc0a8c764 && e[7]==0xd7c512b5);
 assert(e[1]==0xc0a8c701 && e[4]==0x12345678 && e[8]==0xc00abcde && e[10]==0x007f0060);
 e[1]++;assert(airoha_gre_probe_encode(e,32)==-EINVAL);e[1]--;
 e[3]++;assert(airoha_gre_probe_encode(e,32)==-EINVAL);e[3]--;
 e[0]&=~0x40000000;assert(airoha_gre_probe_encode(e,32)==-EINVAL);e[0]|=0x40000000;
 assert(airoha_gre_probe_encode(e,31)==-EINVAL);
 assert(!airoha_gre_probe_template(words,dm,sm));
 assert(words[0]==0x02002600 && words[7]==0xc0a86301 && words[8]==0xc0a863b3);
 for(unsigned int i=9;i<AIROHA_VXLAN_WORDS;i++)assert(!words[i]);
 puts("Fixed GRE probe preserves learning key and only applies owned SNAT/template: PASS");
}
