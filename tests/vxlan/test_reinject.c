#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "airoha_vxlan_reinject.h"
int main(void)
{
 const u8 mac[6]={0x02,0,0,0,0,1};
 struct airoha_vxlan_reinject_frame f;
 struct airoha_vxlan_reinject_gate g = {
  .initialized = true, .enabled = true, .miss = 3,
  .cpus = { 0x500, 0 }, .tx_blocked = true,
  .wed_attach_blocked = true,
 };
 assert(airoha_vxlan_reinject_admit(&g));
 g.initialized=false;assert(!airoha_vxlan_reinject_admit(&g));g.initialized=true;
 g.cpus[1]=1;assert(!airoha_vxlan_reinject_admit(&g));g.cpus[1]=0;
 g.tx_blocked=false;assert(!airoha_vxlan_reinject_admit(&g));g.tx_blocked=true;
 g.npu=true;assert(!airoha_vxlan_reinject_admit(&g));g.npu=false;
 g.wed_attach_blocked = false;
 assert(!airoha_vxlan_reinject_admit(&g));
 g.wed_attach_blocked = true;
 g.busy=true;assert(!airoha_vxlan_reinject_admit(&g));g.busy=false;
 g.miss=2;assert(!airoha_vxlan_reinject_admit(&g));g.miss=3;
 for(unsigned i=0;i<3;i++) {
  assert(!airoha_vxlan_reinject_build(&f,mac,i));
  unsigned off=i?18:14;unsigned sum=0;
  assert(f.len==64 && !memcmp(f.bytes,mac,6));
  assert(f.bytes[off]==0x45 && f.bytes[off+9]==17);
  assert(f.bytes[off+12]==198 && f.bytes[off+14]==238);
  for(unsigned j=0;j<20;j+=2)sum+=((unsigned)f.bytes[off+j]<<8)|f.bytes[off+j+1];
  while(sum>>16)sum=(sum&0xffff)+(sum>>16);
  assert(sum==0xffff);
  assert(f.bytes[off+20]==0xa0 && f.bytes[off+21]==0x33);
  if(i)assert(f.bytes[12]==0x81 && f.bytes[15]==225+i);
  else assert(f.bytes[12]==8 && !f.bytes[13]);
 }
 assert(airoha_vxlan_reinject_build(&f,mac,3)==-EINVAL);
 for (unsigned int variant = 0; variant < 3; variant++) {
  unsigned int off = variant ? 18 : 14;
  unsigned int sum = 0;
  assert(!airoha_vxlan_reinject_build_profile(&f, mac, variant, 1));
  const unsigned char tuple[] = {192,168,199,1,192,168,199,100,0xd7,0xc5,0x12,0xb5};
  assert(!memcmp(f.bytes + off + 12, tuple, sizeof(tuple)));
  for (unsigned int i = 0; i < 20; i += 2)
   sum += ((unsigned int)f.bytes[off+i] << 8) | f.bytes[off+i+1];
  while (sum >> 16) sum = (sum & 0xffff) + (sum >> 16);
  assert(sum == 0xffff);
  assert(f.len == 64 && f.bytes[63] == 0);
 }
 assert(airoha_vxlan_reinject_build_profile(&f, mac, 0, 2) == -EINVAL);
 assert(airoha_vxlan_reinject_build_profile(&f, mac, 3, 1) == -EINVAL);
 puts("VXLAN reinjection fixed frames/checksum and fail-closed admission: PASS");
}
