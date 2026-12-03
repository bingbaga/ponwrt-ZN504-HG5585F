#include <assert.h>
#include <stdio.h>
#include "airoha_return_tunnel.h"
int main(void)
{
 struct airoha_return_tunnel a = {.kind=AIROHA_RETURN_GRE,.local=0xc0a86301,.remote=0xc0a863b4,.link=4,.id=237,.out_key=237,.options=3};
 struct airoha_return_tunnel b=a;
 unsigned char header[14], dst[6]={2,1,2,3,4,5}, src[6]={2,6,7,8,9,10};
 assert(airoha_return_ip_protocol_ok(true,47));
 assert(!airoha_return_ip_protocol_ok(true,0));
 assert(airoha_return_ip_protocol_ok(false,0));
 assert(airoha_return_ip_protocol_ok(false,4));
 assert(!airoha_return_ip_protocol_ok(false,41));
 assert(!airoha_return_ip_protocol_ok(false,47));
 assert(!airoha_return_ip_protocol_ok(false,137));
 assert(airoha_return_tunnel_valid(&a));
 assert(airoha_return_tunnel_equal(&a,&b));
 b.kind=AIROHA_RETURN_IPIP;assert(!airoha_return_tunnel_equal(&a,&b));assert(!airoha_return_tunnel_valid(&b));
 b=a;b.remote++;assert(!airoha_return_tunnel_equal(&a,&b));
 b=a;b.local++;assert(!airoha_return_tunnel_equal(&a,&b));
 b=a;b.link++;assert(!airoha_return_tunnel_equal(&a,&b));
 b=a;b.id++;assert(!airoha_return_tunnel_equal(&a,&b));
 b=a;b.out_key++;assert(!airoha_return_tunnel_equal(&a,&b));
 b=a;b.remote=0;assert(!airoha_return_tunnel_valid(&b));
 b=a;b.local=0xe0000001;assert(!airoha_return_tunnel_valid(&b));
 b=a;b.kind=AIROHA_RETURN_IPIP;b.id=b.out_key=b.options=0;assert(airoha_return_tunnel_valid(&b));
 b.kind=AIROHA_RETURN_VXLAN;b.id=0x1000000;assert(!airoha_return_tunnel_valid(&b));
 b.kind=0;assert(!airoha_return_tunnel_valid(&b));
 assert(!airoha_return_l3_header(header,dst,src));
 assert(header[0]==2 && header[5]==5 && header[6]==2 && header[11]==10 && header[12]==8 && header[13]==0);
 src[0]=1;assert(airoha_return_l3_header(header,dst,src));
 puts("GRE/IPIP exact tunnel identity and owned L3 Ethernet framing: PASS");
}
