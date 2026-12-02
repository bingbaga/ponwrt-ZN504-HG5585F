/* Hand-derived wire-format fixtures catch endian/field errors, not source text. */
#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_format.h"

struct io {
 int calls, fail_at;
 unsigned int slots[180], banks[180];
 u32 data[180][4];
};
static int write_bank(void *opaque, unsigned int slot, unsigned int bank,
                      const u32 data[4])
{
 struct io *io = opaque;
 int n = io->calls++;
 assert(n < 180);
 io->slots[n] = slot;
 io->banks[n] = bank;
 memcpy(io->data[n], data, sizeof(io->data[n]));
 return io->calls == io->fail_at ? -110 : 0;
}
static struct airoha_vxlan_encap fixture(void)
{
 return (struct airoha_vxlan_encap){
  .src_ip = 0xc0000201, .dst_ip = 0xc6336402, .vni = 0x123456,
  .src_port = 49152, .dst_port = 4789, .ip_id = 0x1122,
  .tos = 0x2e, .ttl = 64,
  .dest_mac = {0,0x11,0x22,0x33,0x44,0x55},
  .src_mac = {2,0xaa,0xbb,0xcc,0xdd,0xee},
 };
}
int main(void)
{
 struct airoha_vxlan_encap cfg = fixture();
 struct airoha_vxlan_pool pool = {};
 struct io io = {};
 u32 words[17], other[17];
 static const u32 want[17] = {
  0x82101245, 0x00112233, 0x445502aa, 0xbbccddee, 0,
  0x402eec37, 0x11220000, 0xc0000201, 0xc6336402,
  0,0,0,0,0,0, 0x12345600, 0xc00012b5,
 };
 int i, slot;
 u32 foe[20] = {0};
 foe[8] = 0x12345678; foe[10] = 0xabcdef80;
 assert(!airoha_vxlan_foe_encode(foe, 37));
 assert(foe[8] == 0xc0045678 && foe[10] == 0xabcdefe5);
 foe[0] = 5U << 25;
 assert(airoha_vxlan_foe_encode(foe, 37) == -95);
 assert(!airoha_vxlan_encode(&cfg, words));
 assert(!memcmp(words, want, sizeof(want)));
 cfg.vni = 0x1000000;
 assert(airoha_vxlan_encode(&cfg, words) == -22);
 cfg = fixture(); cfg.dst_ip = 0xe0000001;
 assert(airoha_vxlan_encode(&cfg, words) == -22);
 cfg = fixture(); cfg.src_port = 0;
 assert(airoha_vxlan_encode(&cfg, words) == -22);
 cfg = fixture(); cfg.ttl = 0;
 assert(airoha_vxlan_encode(&cfg, words) == -22);
 cfg = fixture(); cfg.dest_mac[0] = 1;
 assert(airoha_vxlan_encode(&cfg, words) == -22);
 cfg = fixture(); assert(!airoha_vxlan_encode(&cfg, words));
 slot = airoha_vxlan_slot_get(&pool, words, write_bank, &io);
 assert(slot == 32 && io.calls == 5);
 assert(io.banks[0] == 4 && io.banks[1] == 0 && io.banks[2] == 1 &&
        io.banks[3] == 2 && io.banks[4] == 3);
 assert(io.data[0][3] == want[0] && io.data[0][0] == 0);
 assert(!memcmp(io.data[1], want + 1, 16));
 assert(!memcmp(io.data[4], want + 13, 16));
 assert(airoha_vxlan_slot_get(&pool, words, write_bank, &io) == 32);
 assert(io.calls == 5);
 assert(!airoha_vxlan_slot_put(&pool, 32, true, write_bank, &io));
 assert(io.calls == 5); /* Other owner still uses the hardware slot. */
 assert(!airoha_vxlan_slot_put(&pool, 32, true, write_bank, &io));
 assert(io.calls == 10);
 for (i = 5; i < 10; i++) {
  assert(io.slots[i] == 32);
  assert(!(io.data[i][0] | io.data[i][1] | io.data[i][2] | io.data[i][3]));
 }
 /* Uncertain programming/invalidation must never recycle that index. */
 io.fail_at = 11;
 assert(airoha_vxlan_slot_get(&pool, words, write_bank, &io) == -110);
 io.fail_at = 0;
 assert(airoha_vxlan_slot_get(&pool, words, write_bank, &io) == 33);
 assert(airoha_vxlan_slot_put(&pool, 33, false, write_bank, &io) < 0);
 assert(airoha_vxlan_slot_get(&pool, words, write_bank, &io) == 34);
 /* Distinct VNI cannot share a template; finite table exhaustion is safe. */
 for (i = 35; i < 64; i++) {
  memcpy(other, words, sizeof(words)); other[15] = (u32)i << 8;
  assert(airoha_vxlan_slot_get(&pool, other, write_bank, &io) == i);
 }
 memcpy(other, words, sizeof(words)); other[15] = 0xff000000;
 assert(airoha_vxlan_slot_get(&pool, other, write_bank, &io) == -28);
 puts("VXLAN format, bank order, sharing, quarantine and exhaustion: PASS");
}
