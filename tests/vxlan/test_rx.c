/* The original lan4->eth0 failure is an observable ingress identity fixture. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "airoha_vxlan_rx.h"

int main(void)
{
 struct airoha_vxlan_ingress ingress = {
  .logical_ifindex=7, .conduit_ifindex=2, .port=4, .dsa=true,
 };
 struct airoha_vxlan_rx_context rx = {
  .ifindex=2, .port=4, .hw_port_mux=true, .metadata_owned=true,
  .skb_protocol=ETH_P_XDSA, .frame_protocol=ETH_P_IP,
 };
 u8 packet[64] = {
  0x45,0,0,40, 0,0,0x40,0, 64,6,0,0,
  192,168,99,179, 198,18,237,2, 0xd6,0xd8,0x14,0x75,
 };
 assert(airoha_vxlan_ingress_match(&ingress,&rx));
 rx.port=3; assert(!airoha_vxlan_ingress_match(&ingress,&rx)); rx.port=4;
 rx.metadata_owned=false; assert(!airoha_vxlan_ingress_match(&ingress,&rx)); rx.metadata_owned=true;
 rx.hw_port_mux=false; assert(!airoha_vxlan_ingress_match(&ingress,&rx)); rx.hw_port_mux=true;
 rx.ifindex=3; assert(!airoha_vxlan_ingress_match(&ingress,&rx)); rx.ifindex=2;
 rx.frame_protocol=ETH_P_8021Q; assert(!airoha_vxlan_ingress_match(&ingress,&rx)); rx.frame_protocol=ETH_P_IP;
 rx.skb_protocol=ETH_P_IP; assert(!airoha_vxlan_ingress_match(&ingress,&rx));
 ingress=(struct airoha_vxlan_ingress){.logical_ifindex=4,.conduit_ifindex=4};
 rx=(struct airoha_vxlan_rx_context){.ifindex=4,.skb_protocol=ETH_P_IP,.frame_protocol=ETH_P_IP};
 assert(airoha_vxlan_ingress_match(&ingress,&rx));
 rx.hw_port_mux=true; assert(!airoha_vxlan_ingress_match(&ingress,&rx));
 packet[32]=0x50;
 assert(airoha_vxlan_ipv4_match(packet,40,40,0xc0a863b3,0xc612ed02,55000,5237,6));
 assert(!airoha_vxlan_ipv4_match(packet,23,40,0xc0a863b3,0xc612ed02,55000,5237,6));
 assert(!airoha_vxlan_ipv4_match(packet,24,39,0xc0a863b3,0xc612ed02,55000,5237,6));
 assert(!airoha_vxlan_ipv4_match(packet,24,40,0xc0a863b3,0xc612ed02,55001,5237,6));
 assert(!airoha_vxlan_ipv4_match(packet,24,40,0xc0a863b3,0xc612ed02,55000,5237,17));
 packet[32]=0; assert(!airoha_vxlan_ipv4_match(packet,40,40,0xc0a863b3,0xc612ed02,55000,5237,6)); packet[32]=0x50;
 packet[0]=0x46; assert(!airoha_vxlan_ipv4_match(packet,24,40,0xc0a863b3,0xc612ed02,55000,5237,6)); packet[0]=0x45;
 packet[1]=3; assert(!airoha_vxlan_ipv4_match(packet,24,40,0xc0a863b3,0xc612ed02,55000,5237,6)); packet[1]=0;
 packet[6]=0x20; assert(!airoha_vxlan_ipv4_match(packet,24,40,0xc0a863b3,0xc612ed02,55000,5237,6)); packet[6]=0;
 packet[7]=1; assert(!airoha_vxlan_ipv4_match(packet,24,40,0xc0a863b3,0xc612ed02,55000,5237,6)); packet[7]=0;
 packet[9]=17; packet[3]=28; packet[24]=0; packet[25]=8;
 assert(airoha_vxlan_ipv4_match(packet,28,28,0xc0a863b3,0xc612ed02,55000,5237,17));
 packet[25]=0; assert(!airoha_vxlan_ipv4_match(packet,28,28,0xc0a863b3,0xc612ed02,55000,5237,17)); packet[25]=8;
 packet[3]=24; assert(!airoha_vxlan_ipv4_match(packet,28,28,0xc0a863b3,0xc612ed02,55000,5237,17));
 puts("VXLAN DSA identity/isolation and bounded IPv4 parsing: PASS");
}
