// DS Medic on the console - reads what the console is made of, and controls
// the backlight, the power LED and sleeping. Also the two chips that Repair
// Mode can write to: the firmware chip and the clock.
// SPDX-License-Identifier: MIT
#include "ds.h"
#include "console.h"

#include <string.h>

#include <nds/arm9/dldi.h>
#include <nds/arm9/sdmmc.h>

void plat_hwinfo(dm_hwinfo *hw)
{
    memset(hw, 0, sizeof(*hw));
    hw->dsi_mode = isDSiMode();
    hw->arm7_ok = plat_arm7(DM_CMD_PROBE, 0, &hw->a7);
    if (hw->dsi_mode)
    {
        hw->scfg9_ok = true;
        hw->scfg_rom9 = R9_SCFG_ROM;
        hw->scfg_clk9 = R9_SCFG_CLK;
        hw->scfg_ext9 = R9_SCFG_EXT;
        hw->scfg_mc9 = R9_SCFG_MC;
    }
    uint32_t span = (uint32_t)(getHeapLimit() - (uint8_t *)0x02000000);
    uint32_t mb = 4;
    while (mb < 64 && (mb << 20) < span)
        mb <<= 1;
    hw->ram_bytes = mb << 20;
    hw->heap_total = (uint32_t)(getHeapLimit() - getHeapStart());
    hw->heap_free = plat_heap_free();
    int probe_local = 0;
    hw->stack_free = (uint32_t)(uintptr_t)&probe_local; // current SP (informational)

    // where emulators say who they are; a console has nothing there
    const vu8 *who = (const vu8 *)0x04FFFA00;
    uint8_t id[16];
    for (int i = 0; i < 16; i++)
        id[i] = who[i];
    dm_emulator_id(id, hw->emulator_id);

    if (hw->dsi_mode)
    {
        hw->nand_sectors = nand_GetSectors();
        static uint8_t sec0[512] __attribute__((aligned(32)));
        if (hw->nand_sectors && nand_ReadSectors(0, 1, sec0))
        {
            hw->nand_ok = true;
            hw->nand_ncsd = memcmp(sec0 + 0x100, "NCSD", 4) == 0;
        }
    }
    dm_strlcpy(hw->argv0, ds_argv0, sizeof(hw->argv0));
    dm_dldi_info d;
    plat_dldi(&d);
    hw->dldi_present = dm_dldi_patched(&d);
    dm_strlcpy(hw->dldi_name, d.name, sizeof(hw->dldi_name));
    memcpy(hw->dldi_iotype, d.io_type, 5);
    hw->dldi_features = d.features;
    hw->powcnt1 = REG_POWERCNT;
    hw->exmemcnt = REG_EXMEMCNT;
    (void)ds_card_iface;
}

bool plat_firmware_read(uint32_t off, void *buf, uint32_t len)
{
    // readFirmware needs a word-aligned buffer in main RAM
    static uint8_t bounce[4096] __attribute__((aligned(32)));
    uint8_t *dst = buf;
    while (len)
    {
        uint32_t n = len > sizeof(bounce) ? sizeof(bounce) : len;
        DC_FlushRange(bounce, sizeof(bounce));
        if (readFirmware(off, bounce, n) != 0)
            return false;
        DC_InvalidateRange(bounce, sizeof(bounce));
        memcpy(dst, bounce, n);
        dst += n;
        off += n;
        len -= n;
    }
    return true;
}

uint8_t plat_battery_raw(void)
{
    return (uint8_t)getBatteryLevel();
}

bool plat_backlight(int level)
{
    systemSetBacklightLevel((u32)level);
    return true;
}

int plat_backlight_get(void)
{
    dm_arm7_info a7;
    if (isDSiMode())
    {
        if (plat_arm7(DM_CMD_BPTWL, 0, &a7) && a7.bptwl_ok)
            for (int i = 0; i < DM_BPTWL_NREGS; i++)
                if (dm_bptwl_regs[i] == 0x41)
                    return (a7.bptwl[i] & 7) + 1;
        return -1;
    }
    if (plat_arm7(DM_CMD_PM, 0, &a7) && a7.pm_ok)
    {
        if (a7.pm[4] & 0xF0) // DS Lite style brightness register
            return (a7.pm[4] & 3) + 2;
        return 5;
    }
    return -1;
}

void plat_led(int mode)
{
    plat_arm7(DM_CMD_LED, (uint32_t)mode, NULL);
}

void plat_sleep_allowed(bool allow)
{
    if (allow)
        enableSleep();
    else
        disableSleep();
}

void plat_critical(bool on)
{
    if (on)
        plat_sleep_allowed(false);
    plat_arm7(DM_CMD_HOLD, on, NULL);
    if (!on)
        plat_sleep_allowed(true);
}

bool plat_firmware_write(uint32_t off, const void *buf, uint32_t len)
{
    static uint8_t page[256] __attribute__((aligned(32)));
    if ((off & 0xFF) || (len & 0xFF))
        return false;
    const uint8_t *src = buf;
    for (uint32_t done = 0; done < len; done += 256)
    {
        memcpy(page, src + done, 256);
        if (writeFirmware(off + done, page, 256) != 0) // the ARM7 verifies the page
            return false;
    }
    return true;
}

bool plat_rtc_write(const uint8_t data[9], bool reset_first, dm_arm7_info *out)
{
    return ds_arm7_call(DM_CMD_RTC_WRITE, reset_first ? 1 : 0, data, 9, out);
}
