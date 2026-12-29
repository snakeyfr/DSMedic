// DS Medic - ARM7 core.
//
// This is the BlocksDS default ARM7 core (sound, input, system, camera and
// DSWiFi FIFO services) plus a small probe service for the ARM9: power
// management registers, Wi-Fi chip ID, SCFG, firmware flash ID, RTC, the
// DSi power controller (BPTWL) and the eMMC/SD card IDs.
//
// Only two commands change something here: DM_CMD_RTC_WRITE, used by the
// Repair Mode to set the clock (the ARM9 checks the result and puts the old
// values back if it does not read back correctly), and DM_CMD_LED, the test
// of the power LED. NAND, SD and firmware writes go through the standard
// libnds services.
// SPDX-License-Identifier: Zlib
// SPDX-FileNotice: main loop structure follows the BlocksDS default ARM7 core.

#include <nds.h>
#include <dswifi7.h>

#include <string.h>

#include "hwinfo.h"

#define DM_FIFO FIFO_USER_01

static volatile bool exit_loop = false;
static volatile bool hold = false; // nothing may end DS Medic now
static volatile bool req_pending = false;
static dm_a7_req req;
static volatile uint32_t vblank_count;
static uint32_t fifo_errors;

static void power_button_callback(void)
{
    exit_loop = true;
}

// While a repair writes, a tap on the POWER button (which ends DS Medic) or
// holding it for a second (which turns the DSi off) waits: its interrupt stays
// pending and is served as soon as the writing is done. The button's chip
// waits five seconds for that, and then turns the console off by itself;
// a repair that is cut off like this is undone at the next start.
static void set_hold(bool on)
{
    hold = on;
    if (!isDSiMode())
        return; // on a DS the POWER button is a plain switch
    if (on)
        irqDisableAUX(IRQ_I2C);
    else
        irqEnableAUX(IRQ_I2C);
}

static void vblank_handler(void)
{
    vblank_count++;
    inputGetAndSend();
}

static void fifo_datamsg_handler(int bytes, void *userdata)
{
    (void)userdata;
    dm_a7_req r;
    if (bytes != (int)sizeof(r) || req_pending)
    {
        // drain and ignore
        uint8_t junk[64];
        fifoGetDatamsg(DM_FIFO, bytes > 64 ? 64 : bytes, junk);
        fifo_errors++;
        return;
    }
    fifoGetDatamsg(DM_FIFO, bytes, (u8 *)&r);
    req = r;
    req_pending = true;
}

// ---------------------------------------------------------------------------

#define REG_POWCNT2 (*(vu16 *)0x04000304)
#define REG_W_ID (*(vu16 *)0x04808000)

#define R_SCFG_ROM (*(vu16 *)0x04004000)
#define R_SCFG_CLK (*(vu16 *)0x04004004)
#define R_SCFG_JTAG (*(vu16 *)0x04004006)
#define R_SCFG_EXT (*(vu32 *)0x04004008)
#define R_SCFG_MC (*(vu16 *)0x04004010)
#define R_SCFG_CARD_INS (*(vu16 *)0x04004012)
#define R_SCFG_CARD_OFF (*(vu16 *)0x04004014)
#define R_SCFG_WL (*(vu16 *)0x04004020)
#define R_SCFG_OP (*(vu16 *)0x04004024)

static void read_pm(dm_arm7_info *o)
{
    for (int i = 0; i < 6; i++)
        o->pm[i] = (uint8_t)readPowerManagement(i);
    o->pm_ok = 1;
}

static uint8_t firmware_status(void)
{
    int ime = enterCriticalSection();
    spiWaitBusy();
    REG_SPICNT = SPI_ENABLE | SPI_TARGET_FIRMWARE | SPI_CONTINUOUS;
    spiWrite(FIRMWARE_RDSR);
    uint8_t st = spiRead();
    REG_SPICNT = 0;
    leaveCriticalSection(ime);
    return st;
}

// The clock chip's signs that it was without power, or nearly. Reading them
// clears them, so they are kept here until the clock is set.
static uint8_t rtc_lost;

// Before libnds looks at the clock: it reads the signs too, and resets the
// clock for either of them. After a loss of power the chip needs that reset.
// When the power was only low, the date is probably still right: it stays.
static void rtc_first_look(void)
{
    uint8_t cmd[2] = { READ_STATUS_REG1, 0 }, st = 0;
    rtcTransaction(cmd, 1, &st, 1);
    rtc_lost = st & (STATUS_POC | STATUS_BLD);
    if (st & STATUS_POC)
    {
        cmd[0] = WRITE_STATUS_REG1;
        cmd[1] = (uint8_t)(st | STATUS_RESET);
        rtcTransaction(cmd, 2, 0, 0);
    }
}

static void read_rtc(dm_arm7_info *o)
{
    uint8_t cmd;
    cmd = READ_STATUS_REG1;
    rtcTransaction(&cmd, 1, &o->rtc_stat1, 1);
    rtc_lost |= o->rtc_stat1 & (STATUS_POC | STATUS_BLD);
    o->rtc_stat1 |= rtc_lost;
    cmd = READ_STATUS_REG2;
    rtcTransaction(&cmd, 1, &o->rtc_stat2, 1);
    cmd = READ_TIME_AND_DATE;
    rtcTransaction(&cmd, 1, o->rtc_dt, 7);
    cmd = READ_INT_REG1;
    rtcTransaction(&cmd, 1, o->rtc_alarm1, 3);
    cmd = READ_INT_REG2;
    rtcTransaction(&cmd, 1, o->rtc_alarm2, 3);
    cmd = READ_CLOCK_ADJUST_REG;
    rtcTransaction(&cmd, 1, &o->rtc_adjust, 1);
    cmd = READ_FREE_REG;
    rtcTransaction(&cmd, 1, &o->rtc_free, 1);
    // A missing/dead RTC reads all ones or all zeros
    bool all_ff = true, all_00 = true;
    for (int i = 0; i < 7; i++)
    {
        if (o->rtc_dt[i] != 0xFF)
            all_ff = false;
        if (o->rtc_dt[i] != 0x00)
            all_00 = false;
    }
    o->rtc_ok = !(all_ff || (all_00 && o->rtc_stat1 == 0 && o->rtc_stat2 == 0));
}

// The date and time alone: one short transfer, so the clock's seconds can be
// timed closely (More Tests: Clock Accuracy).
static void read_rtc_time(dm_arm7_info *o)
{
    uint8_t cmd = READ_TIME_AND_DATE;
    rtcTransaction(&cmd, 1, o->rtc_dt, 7);
    bool all_ff = true, all_00 = true;
    for (int i = 0; i < 7; i++)
    {
        if (o->rtc_dt[i] != 0xFF)
            all_ff = false;
        if (o->rtc_dt[i] != 0x00)
            all_00 = false;
    }
    o->rtc_ok = !all_ff && !all_00;
}

static void read_bptwl(dm_arm7_info *o)
{
    if (!isDSiMode())
        return;
    for (int i = 0; i < DM_BPTWL_NREGS; i++)
    {
        uint8_t reg = dm_bptwl_regs[i];
        if (reg == 0x10) // IRQ flags: cleared on read, leave it to libnds
            continue;
        int ime = enterCriticalSection();
        o->bptwl[i] = i2cReadRegister(0x4A, reg);
        leaveCriticalSection(ime);
    }
    o->bptwl_ok = 1;
}

// A DSi's power LED cannot blink, but its power controller can choose the
// colour (register 63h: 0 = automatic, 1 = red, 2 = blue).
static void led(uint32_t mode)
{
    int ime = enterCriticalSection();
    if (isDSiMode())
        i2cWriteRegister(I2C_PM, 0x63, (u8)mode);
    else
        ledBlink(mode == 0 ? LED_ALWAYS_ON : mode == 1 ? LED_BLINK_SLOW : LED_BLINK_FAST);
    leaveCriticalSection(ime);
}

// The DSi's chip for touch and sound. Its "PLL P and R-Values" are 11h after a reset and A1h in use, so 00h and FFh mean
// that nothing answers (GBATEK: DSi TSC[0:05h]).
static void read_codec(dm_arm7_info *o)
{
    if (!cdcIsAvailable())
        return;
    int ime = enterCriticalSection();
    uint8_t v = cdcReadReg(CDC_CONTROL, CDC_CONTROL_PLL_PR);
    leaveCriticalSection(ime);
    o->cdc_ok = v != 0 && v != 0xFF;
}

static void read_temp(dm_arm7_info *o)
{
    if (isDSiMode())
        return; // the DSi codec has no TSC temperature channels
    int ime = enterCriticalSection();
    o->tsc_temp1 = tscRead(TSC_MEASURE_TEMP1 | TSC_POWER_ON);
    o->tsc_temp2 = tscRead(TSC_MEASURE_TEMP2 | TSC_POWER_AUTO);
    leaveCriticalSection(ime);
    o->tsc_temp = tscReadTemperature();
    o->tsc_ok = (o->tsc_temp1 != 0 && o->tsc_temp1 != 0xFFF) ? 1 : 0;
}

static void cid_to_be(const uint32_t w[4], uint8_t be[16])
{
    for (int i = 0; i < 4; i++)
    {
        be[i * 4 + 0] = (uint8_t)(w[i] >> 24);
        be[i * 4 + 1] = (uint8_t)(w[i] >> 16);
        be[i * 4 + 2] = (uint8_t)(w[i] >> 8);
        be[i * 4 + 3] = (uint8_t)w[i];
    }
}

static bool nonzero(const void *p, int n)
{
    const uint8_t *b = p;
    for (int i = 0; i < n; i++)
        if (b[i])
            return true;
    return false;
}

static void read_storage_ids(dm_arm7_info *o)
{
    if (!isDSiMode())
        return;
    uint32_t w[4];
    memset(w, 0, sizeof(w));
    if (SDMMC_getCidRaw(SDMMC_DEV_eMMC, w) == 0 && nonzero(w, 16))
    {
        memcpy(o->cid, w, 16);
        o->cid_ok = 1;
    }
    memset(w, 0, sizeof(w));
    if (SDMMC_getCid(SDMMC_DEV_eMMC, w) == 0 && nonzero(w, 16))
    {
        cid_to_be(w, o->cid_parsed);
        o->cid_parsed[15] = 0; // CRC byte
        o->cid_parsed_ok = 1;
    }
    o->emmc_sectors = SDMMC_getSectors(SDMMC_DEV_eMMC);
    o->emmc_status = SDMMC_getDiskStatus(SDMMC_DEV_eMMC);
    memset(w, 0, sizeof(w));
    if (SDMMC_getCid(SDMMC_DEV_CARD, w) == 0 && nonzero(w, 16))
    {
        cid_to_be(w, o->sd_cid);
        o->sd_cid[15] = 0;
        o->sd_cid_ok = 1;
    }
    o->sd_sectors = SDMMC_getSectors(SDMMC_DEV_CARD);
    o->sd_status = SDMMC_getDiskStatus(SDMMC_DEV_CARD);
    // The console ID is a secret of this console and never leaves the ARM7:
    // only whether it can be read, and which main chip it belongs to.
    u64 id = getConsoleID();
    o->consoleid_ok = id != 0;
    o->chip_version = dm_dsi_chip_version((uint32_t)(id >> 32));
}

// Repair Mode: sets the clock. d[0] status 1 (24-hour and scratch bits),
// d[1] status 2, d[2..8] BCD year, month, day, weekday, hour, minute, second.
static void rtc_write(dm_arm7_info *o, uint32_t arg, const uint8_t *d)
{
    uint8_t cmd[8];
    if (arg & 1)
    {
        uint8_t st = 0;
        cmd[0] = READ_STATUS_REG1;
        rtcTransaction(cmd, 1, &st, 1);
        cmd[0] = WRITE_STATUS_REG1;
        cmd[1] = (uint8_t)(st | STATUS_RESET);
        rtcTransaction(cmd, 2, 0, 0);
    }
    cmd[0] = WRITE_STATUS_REG1;
    cmd[1] = (uint8_t)(d[0] & (STATUS_24HRS | STATUS_SC0 | STATUS_SC1));
    rtcTransaction(cmd, 2, 0, 0);
    cmd[0] = WRITE_STATUS_REG2;
    cmd[1] = d[1];
    rtcTransaction(cmd, 2, 0, 0);
    cmd[0] = WRITE_TIME_AND_DATE;
    memcpy(cmd + 1, d + 2, 7);
    rtcTransaction(cmd, 8, 0, 0);
    resyncClock(); // keep libnds' time() in step
    rtc_lost = 0;
    read_rtc(o);
}

// no$gba-style NAND backup footer: "DSi eMMC CID/CPU", eMMC CID, console ID.
static void nand_footer(dm_arm7_info *o)
{
    if (!isDSiMode())
        return;
    uint32_t w[4];
    memset(w, 0, sizeof(w));
    if (SDMMC_getCidRaw(SDMMC_DEV_eMMC, w) != 0 || !nonzero(w, 16))
        return;
    u64 id = getConsoleID();
    if (id == 0)
        return;
    memset(o->footer, 0, sizeof(o->footer));
    memcpy(o->footer, "DSi eMMC CID/CPU", 16);
    memcpy(o->footer + 16, w, 16);
    memcpy(o->footer + 32, &id, 8);
    o->footer_ok = 1;
}

static void probe(dm_arm7_info *o)
{
    o->dsi_mode = isDSiMode();
    read_pm(o);

    // Wi-Fi chip ID (needs the Wi-Fi block powered for a moment)
    uint16_t pc = REG_POWCNT2;
    if (!(pc & 2))
    {
        REG_POWCNT2 = pc | 2;
        swiDelay(2000);
    }
    o->wifi_id = REG_W_ID;
    if (!(pc & 2))
        REG_POWCNT2 = pc;

    if (isDSiMode())
    {
        o->scfg_rom7 = R_SCFG_ROM;
        o->scfg_clk7 = R_SCFG_CLK;
        o->scfg_jtag = R_SCFG_JTAG;
        o->scfg_ext7 = R_SCFG_EXT;
        o->scfg_mc = R_SCFG_MC;
        o->scfg_card_insert_delay = R_SCFG_CARD_INS;
        o->scfg_card_pwroff_delay = R_SCFG_CARD_OFF;
        o->scfg_wl = R_SCFG_WL;
        o->scfg_op = R_SCFG_OP;
        o->scfg_ok = 1;
    }

    uint8_t id[3] = { 0, 0, 0 };
    if (readFirmwareJEDEC(id, 3) == 0)
    {
        o->jedec = ((uint32_t)id[0] << 16) | ((uint32_t)id[1] << 8) | id[2];
        o->fw_status = firmware_status();
        o->fw_ok = (o->jedec != 0 && o->jedec != 0xFFFFFF) ? 1 : 0;
    }

    read_rtc(o);
    read_bptwl(o);
    read_codec(o);
    read_temp(o);
    read_storage_ids(o);
}

// What the NAND chip said about the last read, for the check for bad blocks.
// When a read fails, the driver tells the chip to stop and keeps its answer.
// After a good read of several sectors the controller does that by itself,
// and the answer is still in its first response register.
static void nand_status(dm_arm7_info *o, bool failed)
{
    if (isDSiMode())
        o->nand_status = failed ? SDMMC_getLastR1error(SDMMC_DEV_eMMC) : getTmioRegs(0)->sd_resp[0];
}

static void handle_request(void)
{
    dm_a7_req r = req;
    uint32_t reply = r.seq;
    bool addr_ok = r.addr >= 0x02000000u && r.addr + sizeof(dm_arm7_info) <= 0x03000000u && (r.addr & 3) == 0;
    if (r.magic != DM_ARM7_MAGIC || !addr_ok)
    {
        fifo_errors++;
        fifoSendValue32(DM_FIFO, reply | 0x80000000u);
        req_pending = false;
        return;
    }
    dm_arm7_info *o = (dm_arm7_info *)r.addr;
    memset(o, 0, sizeof(*o));
    switch (r.cmd)
    {
        case DM_CMD_PROBE:
            probe(o);
            break;
        case DM_CMD_RTC:
            read_rtc(o);
            break;
        case DM_CMD_RTC_TIME:
            read_rtc_time(o);
            break;
        case DM_CMD_BPTWL:
            read_bptwl(o);
            break;
        case DM_CMD_LED:
            led(r.arg);
            break;
        case DM_CMD_TEMP:
            read_temp(o);
            break;
        case DM_CMD_PM:
            read_pm(o);
            break;
        case DM_CMD_RTC_WRITE:
            rtc_write(o, r.arg, r.data);
            break;
        case DM_CMD_NAND_FOOTER:
            nand_footer(o);
            break;
        case DM_CMD_HOLD:
            set_hold(r.arg != 0);
            break;
        case DM_CMD_NAND_STATUS:
            nand_status(o, r.arg != 0);
            break;
        default:
            fifo_errors++;
            break;
    }
    o->dsi_mode = isDSiMode();
    o->arm7_frames = vblank_count;
    o->fifo_errors = fifo_errors;
    o->last_cmd = r.cmd;
    o->seq = r.seq;
    o->magic = DM_ARM7_MAGIC; // written last: marks the record complete
    req_pending = false;
    fifoSendValue32(DM_FIFO, reply);
}

int main(void)
{
    enableSound();
    readUserSettings();
    ledBlink(LED_ALWAYS_ON);

    // Both backlights off: left so by the loader, or by an emulator that
    // boots the app directly. Switch them on, the app needs the screens.
    if (!isDSiMode())
    {
        int pm0 = readPowerManagement(PM_CONTROL_REG);
        if (pm0 >= 0 && !(pm0 & (PM_BACKLIGHT_BOTTOM | PM_BACKLIGHT_TOP)))
            writePowerManagement(PM_CONTROL_REG, pm0 | PM_BACKLIGHT_BOTTOM | PM_BACKLIGHT_TOP);
    }
    touchInit();

    irqInit();
    fifoInit();

    installWifiFIFO();
    installSoundFIFO();
    installSystemFIFO();
    if (isDSiMode())
        installCameraFIFO();

    fifoSetDatamsgHandler(DM_FIFO, fifo_datamsg_handler, NULL);

    setPowerButtonCB(power_button_callback);
    rtc_first_look();
#ifdef LIBNDS_DEFAULT_TIMER_RTC // libnds up to 2.0.2
    initClockIRQTimer(LIBNDS_DEFAULT_TIMER_RTC);
#else
    systemCounterSetup();
    initClockIRQSystemTask();
#endif

    irqSet(IRQ_VBLANK, vblank_handler);
    irqEnable(IRQ_VBLANK);

    while (!exit_loop)
    {
        if (req_pending)
            handle_request();

        const uint16_t key_mask = KEY_SELECT | KEY_START | KEY_L | KEY_R;
        uint16_t keys_pressed = ~REG_KEYINPUT;
        if ((keys_pressed & key_mask) == key_mask && !hold)
            exit_loop = true;

        // a request wakes the loop at once: answering only after the next
        // VBlank made every request take up to a frame
        cothread_yield_irq(IRQ_VBLANK | IRQ_RECV_FIFO);
    }
    return 0;
}
