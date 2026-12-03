#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_gre_format.h"
int main(void)
{
 struct airoha_gre_encap c = {
  .src_ip=0xc0a86301, .dst_ip=0xc0a863fe, .ttl=64, .ip_id=0x1234,
  .dest_mac={2,0x11,0x22,0x33,0x44,0x55},
  .src_mac={2,0xaa,0xbb,0xcc,0xdd,0xee},
 };
 u32 words[AIROHA_VXLAN_WORDS];
 assert(!airoha_gre_encode(&c,words));
 assert(words[0]==0x02002600 && words[1]==0x02112233 &&
        words[2]==0x445502aa && words[3]==0xbbccddee);
 assert(words[4]==0 && words[5]==0x40004851 && words[6]==0x12340000);
 assert(words[7]==0xc0a86301 && words[8]==0xc0a863fe);
 for(unsigned int i=9;i<AIROHA_VXLAN_WORDS;i++)assert(words[i]==0);
 c.flags=0x2000;assert(airoha_gre_encode(&c,words)==-EOPNOTSUPP);c.flags=0;
 c.key=237;assert(airoha_gre_encode(&c,words)==-EOPNOTSUPP);c.key=0;
 c.ttl=0;assert(airoha_gre_encode(&c,words)==-EOPNOTSUPP);c.ttl=64;
 c.tos=1;assert(airoha_gre_encode(&c,words)==-EOPNOTSUPP);c.tos=0;
 c.src_ip=0;assert(airoha_gre_encode(&c,words)==-EINVAL);c.src_ip=0xc0a86301;
 c.dst_ip=0xe0000001;assert(airoha_gre_encode(&c,words)==-EINVAL);c.dst_ip=0xc0a863fe;
 c.dest_mac[0]=1;assert(airoha_gre_encode(&c,words)==-EINVAL);
 puts("REA-derived plain L3 GRE template bytes and unsupported-profile rejection: PASS");
}
