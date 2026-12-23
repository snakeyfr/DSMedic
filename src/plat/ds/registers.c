// DS Medic on the console - registers and other facts for System Info.
// SPDX-License-Identifier: MIT
#include "ds.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <dswifi9.h>

__attribute__((target("arm"), noinline)) static void cp15_read(uint32_t out[6])
{
    uint32_t v;
    asm volatile("mrc p15, 0, %0, c0, c0, 0" : "=r"(v));
    out[0] = v;
    asm volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(v));
    out[1] = v;
    asm volatile("mrc p15, 0, %0, c0, c0, 2" : "=r"(v));
    out[2] = v;
    asm volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(v));
    out[3] = v;
    asm volatile("mrc p15, 0, %0, c9, c1, 1" : "=r"(v));
    out[4] = v; // ITCM region
    asm volatile("mrc p15, 0, %0, c9, c1, 0" : "=r"(v));
    out[5] = v; // DTCM region
}

void plat_regs_read(plat_regs *r)
{
    memset(r, 0, sizeof(*r));
    r->valid = true;
    r->dispcnt_a = *(vu32 *)0x04000000;
    r->dispcnt_b = *(vu32 *)0x04001000;
    r->dispstat = *(vu16 *)0x04000004;
    r->vcount = *(vu16 *)0x04000006;
    r->keyinput = *(vu16 *)0x04000130;
    r->powcnt1 = REG_POWERCNT;
    r->exmemcnt = REG_EXMEMCNT;
    for (int i = 0; i < 7; i++)
        r->vramcnt[i] = *(vu8 *)(0x04000240 + i);
    r->vramcnt[7] = *(vu8 *)0x04000248;
    r->vramcnt[8] = *(vu8 *)0x04000249;
    r->wramcnt = *(vu8 *)0x04000247;
    r->ime = *(vu16 *)0x04000208;
    r->ie = *(vu32 *)0x04000210;
    r->iflags = *(vu32 *)0x04000214;
    uint32_t cp[6];
    cp15_read(cp);
    r->cp15_id = cp[0];
    r->cp15_cache = cp[1];
    r->cp15_tcm = cp[2];
    r->cp15_ctrl = cp[3];
    r->itcm_reg = cp[4];
    r->dtcm_reg = cp[5];
    int local = 0;
    r->sp = (uint32_t)(uintptr_t)&local;
}

bool plat_own_header(uint8_t h[0x200])
{
    memcpy(h, (const void *)0x02FFFE00, 0x200);
    return true;
}

int64_t plat_unix_time(void)
{
    return (int64_t)time(NULL);
}

const char *plat_wifi_lib_version(void)
{
    static char v[24];
    snprintf(v, sizeof(v), "DSWiFi %d.%d.%d", DSWIFI_MAJOR, DSWIFI_MINOR, DSWIFI_REVISION);
    return v;
}
