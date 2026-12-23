// DS Medic on the console - requests to the ARM7, the DS's second processor.
// The battery, the clock chip, the power LED and the firmware chip hang on it,
// so DS Medic has a small program of its own there (arm7/source/main.c).
// SPDX-License-Identifier: MIT
#include "ds.h"
#include "console.h"

#include <string.h>

#define DM_FIFO FIFO_USER_01 // the channel between the two processors

static dm_arm7_info g_a7buf __attribute__((aligned(32)));
static uint32_t g_seq;

bool ds_arm7_call(int cmd, uint32_t arg, const uint8_t *data, uint32_t n, dm_arm7_info *out)
{
    volatile dm_arm7_info *u = memUncached(&g_a7buf);
    DC_FlushRange(&g_a7buf, sizeof(g_a7buf));
    DC_InvalidateRange(&g_a7buf, (sizeof(g_a7buf) + 31) & ~31u);
    u->magic = 0;
    dm_a7_req r;
    memset(&r, 0, sizeof(r));
    r.magic = DM_ARM7_MAGIC;
    r.cmd = (uint32_t)cmd;
    r.arg = arg;
    r.addr = (uint32_t)(uintptr_t)&g_a7buf;
    r.seq = ++g_seq;
    if (data && n)
        memcpy(r.data, data, n > DM_A7_REQ_DATA ? DM_A7_REQ_DATA : n);
    while (fifoCheckValue32(DM_FIFO)) // drop stale replies
        fifoGetValue32(DM_FIFO);
    if (!fifoSendDatamsg(DM_FIFO, sizeof(r), (u8 *)&r))
        return false;
    uint64_t t0 = dm_time_us();
    while (!fifoCheckValue32(DM_FIFO))
    {
        if (dm_time_us() - t0 > 1500000)
            return false;
        swiDelay(1000);
    }
    uint32_t reply = fifoGetValue32(DM_FIFO);
    if (reply != r.seq || u->magic != DM_ARM7_MAGIC || u->seq != r.seq)
        return false;
    if (out)
        memcpy(out, (const void *)u, sizeof(*out));
    return true;
}

void ds_arm7_wipe(void)
{
    volatile uint8_t *u = (volatile uint8_t *)memUncached(&g_a7buf);
    for (uint32_t i = 0; i < sizeof(g_a7buf); i++)
        u[i] = 0;
}

bool plat_arm7(int cmd, uint32_t arg, dm_arm7_info *out)
{
    return ds_arm7_call(cmd, arg, NULL, 0, out);
}
