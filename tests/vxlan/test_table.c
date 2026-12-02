/* A wrong command, register order or partial timeout result corrupts evidence. */
#include <assert.h>
#include <stdio.h>
#include "airoha_vxlan_table.h"
struct bus { u32 cmd; unsigned int reads, writes; int error; };
static void wr(void *ctx, u32 reg, u32 value)
{
 struct bus *b = ctx;
 assert(reg == 0x207c); b->cmd = value; b->writes++;
}
static u32 rd(void *ctx, u32 reg)
{
 struct bus *b = ctx;
 static const u32 regs[] = {0x208c,0x2088,0x2084,0x2080};
 assert(reg == regs[b->reads++]); return 0x12340000 | reg;
}
static int wait_done(void *ctx) { return ((struct bus *)ctx)->error; }
int main(void)
{
 struct bus b = {};
 struct airoha_vxlan_table_io io = {&b, rd, wr, wait_done};
 u32 data[4] = {11,22,33,44}, saved[4];
 bool failed = false;
 assert(!airoha_vxlan_table_bank_read(&io, &failed, 37, 2, data));
 assert(b.cmd == 0x00022501 && b.writes == 1 && b.reads == 4);
 assert(data[0] == 0x1234208c && data[1] == 0x12342088 &&
        data[2] == 0x12342084 && data[3] == 0x12342080);
 b.reads = 3;
 assert(!airoha_vxlan_table_bank_read(&io, &failed, 63, 4, data));
 assert(b.cmd == 0x00043f01 && b.reads == 4);
 assert(!data[0] && !data[1] && !data[2] && data[3] == 0x12342080);
 assert(airoha_vxlan_table_bank_read(&io, &failed, 64, 0, data) == -EINVAL);
 assert(airoha_vxlan_table_bank_read(&io, &failed, 0, 5, data) == -EINVAL);
 assert(b.writes == 2);
 memcpy(saved,data,sizeof(saved)); b.error = -ETIMEDOUT;
 assert(airoha_vxlan_table_bank_read(&io, &failed, 37, 2, data) == -ETIMEDOUT);
 assert(failed && b.reads == 4 && !memcmp(data,saved,sizeof(data)));
 assert(airoha_vxlan_table_bank_read(&io, &failed, 37, 2, data) == -EIO);
 assert(b.writes == 3);
 puts("VXLAN table reads: command, bank order, bounds and timeout quarantine PASS");
}
