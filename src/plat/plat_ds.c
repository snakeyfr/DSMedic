// DS Medic - platform layer for the Nintendo DS / DSi (BlocksDS libnds).
// SPDX-License-Identifier: MIT
#include "plat.h"
#include "console.h"

#include <dirent.h>
#include <errno.h>
#include <fat.h>
#include <sys/statvfs.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include <nds.h>
#include <nds/arm9/dldi.h>
#include <nds/arm9/sdmmc.h>
#include <nds/cothread.h>

#include <dswifi9.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "dsinand.h"
#include "ui.h"

#define DM_FIFO FIFO_USER_01

// ---------------------------------------------------------------------------
// time

#define TICKS_PER_SEC 523655u // 33513982 Hz / 64

// A 32-bit tick counter: TIMER0 (system clock / 64) cascaded into TIMER1.
// DSWiFi's lwIP takes TIMER3 for itself, so timers 2-3 are left alone. If
// anything reprograms timers 0-1 anyway, the clock is re-armed and goes on
// from where it was instead of jumping.
#define CLK_LO 0
#define CLK_HI 1
#define CR_LO (TIMER_ENABLE | TIMER_DIV_64)
#define CR_HI (TIMER_ENABLE | TIMER_CASCADE)
#define CR_MASK 0xC7 // enable, IRQ, cascade, prescaler

static uint32_t t_last; // last raw counter value
static uint64_t t_base; // ticks counted before the current counter run

static void timer_arm(void)
{
    TIMER_CR(CLK_LO) = 0;
    TIMER_CR(CLK_HI) = 0;
    TIMER_DATA(CLK_LO) = 0;
    TIMER_DATA(CLK_HI) = 0;
    TIMER_CR(CLK_HI) = CR_HI;
    TIMER_CR(CLK_LO) = CR_LO;
}

static void timer_start(void)
{
    t_last = 0;
    t_base = 0;
    timer_arm();
}

static uint32_t timer_ticks(void)
{
    // read hi/lo/hi to avoid tearing at the carry
    uint16_t hi, lo, hi2;
    do
    {
        hi = TIMER_DATA(CLK_HI);
        lo = TIMER_DATA(CLK_LO);
        hi2 = TIMER_DATA(CLK_HI);
    } while (hi != hi2);
    return ((uint32_t)hi << 16) | lo;
}

uint64_t dm_time_us(void)
{
    int ime = enterCriticalSection();
    if ((TIMER_CR(CLK_LO) & CR_MASK) != CR_LO || (TIMER_CR(CLK_HI) & CR_MASK) != CR_HI)
    {
        // reprogrammed behind our back: keep the time counted so far
        t_base += t_last;
        t_last = 0;
        timer_arm();
    }
    uint32_t t = timer_ticks();
    if (t < t_last)
        t_base += 1ull << 32;
    t_last = t;
    uint64_t ticks = t_base + t;
    leaveCriticalSection(ime);
    return ticks * 1000000ull / TICKS_PER_SEC;
}

// ---------------------------------------------------------------------------
// lifecycle / video / input

static plat_input g_in;
static uint32_t g_frames;
static char g_argv0[96];
static int g_bg_main, g_bg_sub;
static bool g_fat_ok;
static char g_root[8];

static bool try_root(const char *drive)
{
    DIR *d = opendir(drive);
    if (!d)
        return false;
    closedir(d);
    dm_strlcpy(g_root, drive, sizeof(g_root));
    return true;
}

// Which card DS Medic keeps its files on: "sd:/" (the DSi's SD slot) or
// "fat:/" (a flashcart), "" when neither can be read. Never the NAND, also
// when DS Medic was started from there.
static void find_root(void)
{
    g_root[0] = '\0';
    if (!g_fat_ok)
        return;
#ifdef DM_EDITION_TWL
    if (!isDSiMode() || !try_root("sd:/"))
        try_root("fat:/");
#else
    // The builds for flashcarts always prefer the flashcart's card.
    if (!try_root("fat:/") && isDSiMode())
        try_root("sd:/");
#endif
}

void plat_init(int argc, char **argv)
{
    if (argc > 0 && argv && argv[0])
        dm_strlcpy(g_argv0, argv[0], sizeof(g_argv0));

    powerOn(POWER_ALL_2D);
    videoSetMode(MODE_5_2D);
    videoSetModeSub(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    g_bg_main = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    g_bg_sub = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    lcdMainOnTop();
    // clear both screens to the theme background before anything else
    ui_clear(SCR_TOP, C_BG);
    ui_clear(SCR_BOT, C_BG);

    timer_start();
    keysSetRepeat(20, 4);
    soundEnable();

    g_fat_ok = fatInitDefault();
    find_root();

    if (isDSiMode())
    {
        // Read-only access to the internal eMMC. Writes are blocked in the
        // driver as an extra safety net.
        nand_WriteProtect(true);
        const DISC_INTERFACE *nand = get_io_dsinand();
        if (nand)
            nand->startup();
    }
}

// Copies what was drawn to the screens. A few lines at a time, because this DMA keeps everything else off the bus, and
// the cameras lose their picture when nobody fetches it for 0.4 ms.
static void present(void)
{
    enum { LINES = 8 };
    for (int s = 0; s < 2; s++)
    {
        if (!ui_dirty(s))
            continue;
        uint16_t *src = ui_fb(s);
        uint16_t *dst = bgGetGfxPtr(s == SCR_TOP ? g_bg_main : g_bg_sub);
        DC_FlushRange(src, SCR_W * SCR_H * 2);
        for (int y = 0; y < SCR_H; y += LINES)
            dmaCopyWords(3, src + y * SCR_W, dst + y * SCR_W, SCR_W * LINES * 2);
        ui_clean(s);
    }
}

void plat_frame(void)
{
    swiWaitForVBlank();
    present();
    g_frames++;
    scanKeys();
    uint32_t held = keysHeld();
    g_in.down = keysDown();
    g_in.up = keysUp();
    g_in.repeat = keysDownRepeat();
    g_in.held = held;
    g_in.touching = (held & KEY_TOUCH) != 0;
    if (g_in.touching)
    {
        touchPosition tp;
        touchRead(&tp);
        g_in.px = (int16_t)tp.px;
        g_in.py = (int16_t)tp.py;
        g_in.rawx = tp.rawx;
        g_in.rawy = tp.rawy;
        g_in.z1 = tp.z1;
        g_in.z2 = tp.z2;
    }
}

const plat_input *plat_in(void)
{
    return &g_in;
}

uint32_t plat_frames(void)
{
    return g_frames;
}

int plat_keys_burst(uint16_t *state, uint32_t *t_us, int max)
{
    int n = 0;
    uint16_t last = (uint16_t)(g_in.held & 0x3FF);
    for (;;)
    {
        uint16_t vc = REG_VCOUNT;
        if (vc >= 188 && vc < 192)
            break;
        uint16_t k = (uint16_t)(~REG_KEYINPUT & 0x3FF);
        if (k != last)
        {
            if (n < max)
            {
                state[n] = k;
                t_us[n] = (uint32_t)dm_time_us();
                n++;
            }
            last = k;
        }
    }
    return n;
}

bool plat_quit_requested(void)
{
    return false; // the DSi power button is handled by the ARM7/libnds
}

void plat_exit(void)
{
    exit(0);
}

void plat_snapshot(const char *name)
{
    // Screen name on the no$gba debug port ("String Out, plus linefeed").
    // Emulators such as melonDS log it, which lets the emulator tests wait
    // for a screen; consoles ignore writes to this unused address. '%' is
    // a format character for the port, so it is replaced.
    static char buf[96];
    size_t n = 0;
    for (const char *p = "DMSNAP:"; *p; p++)
        buf[n++] = *p;
    for (; name && *name && n < sizeof(buf) - 1; name++)
        buf[n++] = (*name == '%') ? '_' : *name;
    buf[n] = '\0';
    DC_FlushRange(buf, sizeof(buf));
    *(vu32 *)0x04FFFA18 = (uint32_t)buf;
}

// ---------------------------------------------------------------------------
// ARM7 requests


static dm_arm7_info g_a7buf __attribute__((aligned(32)));
static uint32_t g_seq;

static bool arm7_call(int cmd, uint32_t arg, const uint8_t *data, uint32_t n, dm_arm7_info *out)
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

bool plat_arm7(int cmd, uint32_t arg, dm_arm7_info *out)
{
    return arm7_call(cmd, arg, NULL, 0, out);
}

// ---------------------------------------------------------------------------
// hardware info

#define R9_SCFG_ROM (*(vu8 *)0x04004000)
#define R9_SCFG_CLK (*(vu16 *)0x04004004)
#define R9_SCFG_EXT (*(vu32 *)0x04004008)
#define R9_SCFG_MC (*(vu16 *)0x04004010)

uint32_t plat_heap_free(void)
{
    struct mallinfo mi = mallinfo();
    uint8_t *brk = sbrk(0);
    uint32_t top = (uint32_t)(getHeapLimit() - brk);
    return top + (uint32_t)mi.fordblks;
}

static const DISC_INTERFACE *card_iface(void);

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
    dm_strlcpy(hw->argv0, g_argv0, sizeof(hw->argv0));
    dm_dldi_info d;
    plat_dldi(&d);
    hw->dldi_present = dm_dldi_patched(&d);
    dm_strlcpy(hw->dldi_name, d.name, sizeof(hw->dldi_name));
    memcpy(hw->dldi_iotype, d.io_type, 5);
    hw->dldi_features = d.features;
    hw->powcnt1 = REG_POWERCNT;
    hw->exmemcnt = REG_EXMEMCNT;
    (void)card_iface;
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

// ---------------------------------------------------------------------------
// storage

#define BOUNCE_SECTORS 64
static uint8_t g_bounce[BOUNCE_SECTORS * 512] __attribute__((aligned(32)));

typedef bool (*sector_reader)(sec_t sector, sec_t count, void *buf);

static bool bounce_read(sector_reader rd, uint32_t sector, uint32_t count, void *buf)
{
    uint8_t *dst = buf;
    while (count)
    {
        uint32_t n = count > BOUNCE_SECTORS ? BOUNCE_SECTORS : count;
        if (((uintptr_t)dst & 31) == 0 && memBufferIsInMainRam(dst, n * 512))
        {
            if (!rd(sector, n, dst))
                return false;
        }
        else
        {
            if (!rd(sector, n, g_bounce))
                return false;
            memcpy(dst, g_bounce, n * 512);
        }
        dst += n * 512;
        sector += n;
        count -= n;
    }
    return true;
}

static const DISC_INTERFACE *g_card_if;

static const DISC_INTERFACE *card_iface(void)
{
    if (g_card_if)
        return g_card_if;
    if (strncmp(g_root, "sd:", 3) == 0)
        g_card_if = get_io_dsisd();
    else if (strncmp(g_root, "fat:", 4) == 0)
        g_card_if = dldiGetInternal();
    return g_card_if;
}

static bool card_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    (void)ctx;
    const DISC_INTERFACE *io = card_iface();
    if (!io || !io->readSectors)
        return false;
    return bounce_read(io->readSectors, sector, count, buf);
}

static dm_blockdev g_bd_card;

const dm_blockdev *plat_bd_card(void)
{
    if (!card_iface())
        return NULL;
    g_bd_card.read = card_read;
    g_bd_card.ctx = NULL;
    g_bd_card.num_sectors = strncmp(g_root, "sd:", 3) == 0 ? sdmmc_GetSectors() : 0;
    return &g_bd_card;
}

const char *plat_root(void)
{
    return g_root;
}

bool plat_self_path(char *out, size_t len)
{
    size_t rl = strlen(g_root);
    if (!g_argv0[0] || rl < 2 || strncasecmp(g_argv0, g_root, rl) != 0)
        return false;
    int n = snprintf(out, len, "/%s", g_argv0 + rl);
    return n > 1 && (size_t)n < len;
}

const char *plat_root_name(void)
{
    if (strncmp(g_root, "sd:", 3) == 0)
        return "DSi SD card";
    if (strncmp(g_root, "fat:", 4) == 0)
    {
        static char name[64];
        snprintf(name, sizeof(name), "Flashcart (%.40s)", io_dldi_data ? io_dldi_data->friendlyName : "DLDI");
        return name;
    }
    return "none";
}

static bool nand_dec_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    (void)ctx;
    return bounce_read(nand_ReadSectorsCrypt, sector, count, buf);
}

static dm_blockdev g_bd_nand;

const dm_blockdev *plat_bd_nand(void)
{
    if (!isDSiMode() || nand_GetSectors() == 0)
        return NULL;
    g_bd_nand.read = nand_dec_read;
    g_bd_nand.ctx = NULL;
    g_bd_nand.num_sectors = nand_GetSectors();
    return &g_bd_nand;
}

bool plat_nand_raw(uint32_t sector, void *buf512)
{
    if (!isDSiMode())
        return false;
    return bounce_read(nand_ReadSectors, sector, 1, buf512);
}

// ---------------------------------------------------------------------------
// Repair Mode: writes
//
// Only the repair engine (repair.c) uses these, inside a journalled
// transaction that verifies every sector and rolls back on failure.

// BlocksDS 2.0.2 internals: writing through FatFs' disk_write() keeps the
// library's sector cache coherent, and f_mount() makes FatFs re-read a
// volume after its FAT or FSInfo was changed underneath it.
extern int libnds_disk_write(uint8_t pdrv, const uint8_t *buff, uint32_t sector, unsigned int count);
extern int libnds_f_getfree(const char *path, uint32_t *nclst, void **fatfs);
extern int libnds_f_mount(void *fs, const char *path, uint8_t opt);
extern void cache_sector_invalidate(uint8_t pdrv, uint32_t sector_from, uint32_t sector_to);

static int card_pdrv(void)
{
    if (strncmp(g_root, "sd:", 3) == 0)
        return 1; // DEV_SD
    if (strncmp(g_root, "fat:", 4) == 0)
        return 0; // DEV_DLDI
    return -1;
}

static bool card_write(void *ctx, uint32_t sector, uint32_t count, const void *buf)
{
    (void)ctx;
    int pdrv = card_pdrv();
    if (pdrv < 0)
        return false;
    const uint8_t *src = buf;
    while (count)
    {
        uint32_t n = count > BOUNCE_SECTORS ? BOUNCE_SECTORS : count;
        memcpy(g_bounce, src, n * 512);
        if (libnds_disk_write((uint8_t)pdrv, g_bounce, sector, n) != 0)
            return false;
        src += n * 512;
        sector += n;
        count -= n;
    }
    return true;
}

static dm_blockdev g_bd_card_rw;

const dm_blockdev *plat_bd_card_rw(void)
{
    const dm_blockdev *ro = plat_bd_card();
    if (!ro || card_pdrv() < 0)
        return NULL;
    g_bd_card_rw = *ro;
    g_bd_card_rw.write = card_write;
    return &g_bd_card_rw;
}

static void *g_card_fs;

bool plat_card_prepare(void)
{
    int pdrv = card_pdrv();
    if (pdrv < 0)
        return false;
    if (g_card_fs)
        return true;
    uint32_t ncl = 0;
    void *fs = NULL;
    if (libnds_f_getfree(pdrv == 1 ? "sd:" : "fat:", &ncl, &fs) != 0 || !fs)
        return false;
    g_card_fs = fs;
    return true;
}

void plat_card_sync(void)
{
    int pdrv = card_pdrv();
    if (pdrv < 0)
        return;
    cache_sector_invalidate((uint8_t)pdrv, 0, 0xFFFFFFFFu);
    if (g_card_fs)
        libnds_f_mount(g_card_fs, pdrv == 1 ? "sd:" : "fat:", 1);
}

bool plat_card_free(uint64_t *bytes)
{
    struct statvfs st;
    if (!g_root[0] || statvfs(g_root, &st) != 0)
        return false;
    *bytes = (uint64_t)st.f_bfree * (uint64_t)(st.f_frsize ? st.f_frsize : st.f_bsize);
    return true;
}

// The NAND may only be written inside the two FAT partitions, never at the
// partition table, the boot loader area or a partition boot sector.
static bool nand_write_allowed(uint32_t sector, uint32_t count)
{
    uint32_t end = sector + count;
    if (end < sector)
        return false;
    bool p0 = sector > DM_DSI_P0_LBA && end <= DM_DSI_P0_LBA + DM_DSI_P0_SIZE;
    bool p1 = sector > DM_DSI_P1_LBA && end <= DM_DSI_P1_LBA + DM_DSI_P1_SIZE;
    return p0 || p1;
}

static bool nand_dec_write(void *ctx, uint32_t sector, uint32_t count, const void *buf)
{
    (void)ctx;
    const DISC_INTERFACE *io = get_io_dsinand();
    if (!isDSiMode() || !io || !io->writeSectors || !nand_write_allowed(sector, count))
        return false;
    const uint8_t *src = buf;
    bool ok = true;
    nand_WriteProtect(false); // only for this call
    while (count && ok)
    {
        uint32_t n = count > BOUNCE_SECTORS ? BOUNCE_SECTORS : count;
        memcpy(g_bounce, src, n * 512);
        ok = io->writeSectors(sector, n, g_bounce);
        src += n * 512;
        sector += n;
        count -= n;
    }
    nand_WriteProtect(true);
    return ok;
}

static dm_blockdev g_bd_nand_rw;

const dm_blockdev *plat_bd_nand_rw(void)
{
    const dm_blockdev *ro = plat_bd_nand();
    if (!ro)
        return NULL;
    g_bd_nand_rw = *ro;
    g_bd_nand_rw.write = nand_dec_write;
    return &g_bd_nand_rw;
}

bool plat_nand_raw_read(uint32_t sector, uint32_t count, void *buf)
{
    if (!isDSiMode())
        return false;
    return bounce_read(nand_ReadSectors, sector, count, buf);
}

bool plat_nand_footer(uint8_t out[64])
{
    static dm_arm7_info a7;
    bool ok = isDSiMode() && arm7_call(DM_CMD_NAND_FOOTER, 0, NULL, 0, &a7) && a7.footer_ok;
    if (ok)
        memcpy(out, a7.footer, 64);
    // The footer holds the console ID: wipe every other copy right away.
    memset(&a7, 0, sizeof(a7));
    volatile uint8_t *u = (volatile uint8_t *)memUncached(&g_a7buf);
    for (uint32_t i = 0; i < sizeof(g_a7buf); i++)
        u[i] = 0;
    return ok;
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
    return arm7_call(DM_CMD_RTC_WRITE, reset_first ? 1 : 0, data, 9, out);
}

void plat_dldi(dm_dldi_info *d)
{
    memset(d, 0, sizeof(*d));
    const DLDI_INTERFACE *io = io_dldi_data;
    if (!io || !dldiIsValid(io))
        return;
    uint32_t t = (uint32_t)io->ioInterface.ioType;
    for (int i = 0; i < 4; i++)
    {
        char ch = (char)((t >> (i * 8)) & 0xFF);
        d->io_type[i] = (ch >= 0x20 && ch < 0x7F) ? ch : '?';
    }
    d->io_type[4] = 0;
    dm_strlcpy(d->name, io->friendlyName, sizeof(d->name));
    d->version = io->versionNumber;
    d->driver_size_log2 = io->driverSize;
    d->alloc_size_log2 = io->allocatedSize;
    d->features = (uint32_t)io->ioInterface.features;
    d->present = true;
}

bool plat_slot2_present(void)
{
    if (isDSiMode())
        return false;
    sysSetCartOwner(BUS_OWNER_ARM9);
    vu16 *rom = (vu16 *)0x08000000;
    uint16_t fixed = rom[0xB2 / 2];
    return (fixed & 0xFF) == 0x96;
}

bool plat_slot2_read(uint32_t off, void *buf, uint32_t len)
{
    if (isDSiMode())
        return false;
    sysSetCartOwner(BUS_OWNER_ARM9);
    vu16 *rom = (vu16 *)(0x08000000 + (off & ~1u));
    uint8_t *dst = buf;
    for (uint32_t i = 0; i < len; i += 2)
    {
        uint16_t v = rom[i / 2];
        dst[i] = (uint8_t)v;
        if (i + 1 < len)
            dst[i + 1] = (uint8_t)(v >> 8);
    }
    return true;
}

bool plat_slot1_status(uint16_t *scfg_mc, bool *inserted)
{
    if (!isDSiMode())
        return false;
    uint16_t mc = R9_SCFG_MC;
    if (scfg_mc)
        *scfg_mc = mc;
    if (inserted)
        *inserted = (mc & 1) == 0;
    return true;
}

// The game card test. libnds waits for the slot's power switch without a limit, so it must not be asked when the
// loader has locked the switch (SCFG_EXT7 bit 31).
static int g_slot1_was = -1; // power state before the test, 2 = on

bool plat_slot1_can(const dm_hwinfo *hw)
{
    return isDSiMode() && strncmp(g_root, "sd:", 3) == 0 && hw->a7.scfg_ok && (hw->a7.scfg_ext7 & (1u << 31));
}

void plat_slot1_restart(void)
{
    if (g_slot1_was < 0)
        g_slot1_was = (R9_SCFG_MC >> 2) & 3;
    disableSlot1();
    enableSlot1();
    for (int i = 0; i < 28; i++) // 150 ms until it is off, 10 ms for the reset, 270 ms for the slowest cards
        swiWaitForVBlank();
}

void plat_slot1_header(uint8_t header[512])
{
    static uint32_t buf[512 / 4];
    bool arm7 = REG_EXMEMCNT & ARM7_OWNS_CARD;
    sysSetCardOwner(BUS_OWNER_ARM9);
    memset(buf, 0xFF, sizeof(buf));
    cardReadHeader((u8 *)buf);
    if (arm7)
        sysSetCardOwner(BUS_OWNER_ARM7);
    memcpy(header, buf, 512);
}

void plat_slot1_end(void)
{
    if (g_slot1_was >= 0 && g_slot1_was != 2)
        disableSlot1();
    g_slot1_was = -1;
}

// ---------------------------------------------------------------------------
// VRAM test banks (A and C hold the screens)

typedef struct
{
    const char *name;
    vu8 *cr;
    uint32_t lcdc;
    uint32_t size;
} vbank;

static const vbank g_vbanks[] = {
    { "VRAM B (128 KB)", &VRAM_B_CR, 0x06820000, 128 * 1024 }, { "VRAM D (128 KB)", &VRAM_D_CR, 0x06860000, 128 * 1024 },
    { "VRAM E (64 KB)", &VRAM_E_CR, 0x06880000, 64 * 1024 },   { "VRAM F (16 KB)", &VRAM_F_CR, 0x06890000, 16 * 1024 },
    { "VRAM G (16 KB)", &VRAM_G_CR, 0x06894000, 16 * 1024 },   { "VRAM H (32 KB)", &VRAM_H_CR, 0x06898000, 32 * 1024 },
    { "VRAM I (16 KB)", &VRAM_I_CR, 0x068A0000, 16 * 1024 },
};
static uint8_t g_vsave[8];

int plat_vram_count(void)
{
    return (int)DM_ARRAY_LEN(g_vbanks);
}

const char *plat_vram_name(int i)
{
    return g_vbanks[i].name;
}

volatile uint32_t *plat_vram_map(int i, uint32_t *bytes)
{
    const vbank *b = &g_vbanks[i];
    g_vsave[i] = *b->cr;
    *b->cr = VRAM_ENABLE; // LCDC mode (MST 0)
    *bytes = b->size;
    return (volatile uint32_t *)b->lcdc;
}

void plat_vram_unmap(int i)
{
    *g_vbanks[i].cr = g_vsave[i];
}

// ---------------------------------------------------------------------------
// audio

static int g_tone_id = -1;

void plat_tone(int freq, int vol, int pan)
{
    if (freq <= 0)
    {
        if (g_tone_id >= 0)
            soundKill(g_tone_id);
        g_tone_id = -1;
        return;
    }
    if (g_tone_id < 0)
        g_tone_id = soundPlayPSG(DutyCycle_50, (u16)freq, (u8)vol, (u8)pan);
    else
    {
        soundSetFreq(g_tone_id, (u16)freq);
        soundSetVolume(g_tone_id, (u8)vol);
        soundSetPan(g_tone_id, (u8)pan);
    }
}

#define MIC_SAMPLES 1024 // per half buffer
static int16_t g_mic_buf[MIC_SAMPLES * 2] __attribute__((aligned(32)));
static volatile int g_mic_peak;
static volatile uint64_t g_mic_sumsq;
static volatile uint32_t g_mic_n;

static void mic_callback(void *completed, int length)
{
    DC_InvalidateRange(completed, (uint32_t)length);
    const int16_t *s = completed;
    int n = length / 2;
    int peak = g_mic_peak;
    uint64_t sum = 0;
    // remove DC offset of this block first
    int32_t mean = 0;
    for (int i = 0; i < n; i++)
        mean += s[i];
    mean /= (n ? n : 1);
    for (int i = 0; i < n; i++)
    {
        int v = s[i] - mean;
        if (v < 0)
            v = -v;
        if (v > peak)
            peak = v;
        sum += (uint64_t)((int64_t)v * v);
    }
    g_mic_peak = peak;
    g_mic_sumsq += sum;
    g_mic_n += (uint32_t)n;
}

bool plat_mic_start(void)
{
    g_mic_peak = 0;
    g_mic_sumsq = 0;
    g_mic_n = 0;
    DC_FlushRange(g_mic_buf, sizeof(g_mic_buf));
    return soundMicRecord(g_mic_buf, sizeof(g_mic_buf), MicFormat_12Bit, 16000, mic_callback) != 0;
}

bool plat_mic_level(int *peak, int *rms)
{
    int ime = enterCriticalSection();
    uint32_t n = g_mic_n;
    uint64_t ss = g_mic_sumsq;
    int pk = g_mic_peak;
    g_mic_peak = 0;
    g_mic_sumsq = 0;
    g_mic_n = 0;
    leaveCriticalSection(ime);
    if (n == 0)
        return false;
    uint64_t mean = ss / n;
    uint32_t r = 0;
    while ((uint64_t)(r + 1) * (r + 1) <= mean && r < 32768)
        r++;
    *peak = pk > 32767 ? 32767 : pk;
    *rms = (int)r;
    return true;
}

void plat_mic_stop(void)
{
    soundMicOff();
}

// ---------------------------------------------------------------------------
// cameras

#define CAM_NDMA 1
static uint16_t g_cam_buf[256 * 192] __attribute__((aligned(32)));
static bool g_cam_on, g_cam_busy;
static uint64_t g_cam_t0; // when the transfer that is running was started

// The camera interface only has room for a few lines of the picture. When the NDMA cannot fetch them in time (the
// screens' own DMA can hold the bus that long), it stops with an error, and the rest of the picture never comes.
static bool cam_stuck(void)
{
    return (REG_CAM_CNT & CAM_CNT_TRANSFER_ERROR) || dm_time_us() - g_cam_t0 > 1000000;
}

static void cam_end_transfer(void)
{
    REG_NDMA_CR(CAM_NDMA) = 0;
    cameraStopTransfer();
    g_cam_busy = false;
}

static void cam_wait(void)
{
    while (g_cam_busy && ndmaBusy(CAM_NDMA) && !cam_stuck())
        swiWaitForVBlank();
    cam_end_transfer();
}

bool plat_cam_init(void)
{
    if (!isDSiMode())
        return false;
    g_cam_on = cameraInit();
    g_cam_busy = false;
    return g_cam_on;
}

bool plat_cam_select(int which)
{
    if (!g_cam_on)
        return false;
    cam_wait();
    return cameraSelect(which ? CAMERA_OUTER : CAMERA_INNER);
}

bool plat_cam_poll(uint16_t *dst)
{
    if (!g_cam_on)
        return false;
    bool got = false;
    if (g_cam_busy && !ndmaBusy(CAM_NDMA))
    {
        cam_end_transfer();
        DC_InvalidateRange(g_cam_buf, sizeof(g_cam_buf));
        memcpy(dst, g_cam_buf, sizeof(g_cam_buf));
        got = true;
    }
    else if (g_cam_busy && cam_stuck())
        cam_end_transfer(); // this picture is lost, the next one is not
    if (!g_cam_busy)
    {
        g_cam_t0 = dm_time_us();
        DC_FlushRange(g_cam_buf, sizeof(g_cam_buf));
        DC_InvalidateRange(g_cam_buf, sizeof(g_cam_buf));
        g_cam_busy = cameraStartTransfer(g_cam_buf, MCUREG_APT_SEQ_CMD_PREVIEW, CAM_NDMA);
    }
    return got;
}

void plat_cam_stop(void)
{
    if (!g_cam_on)
        return;
    cam_wait();
    cameraDeinit();
    g_cam_on = false;
}

// ---------------------------------------------------------------------------
// Wi-Fi / network

static bool g_wifi_ok, g_wifi_dsi;
static uint64_t g_conn_t0;

#define JOIN_US 30000000ull    // for joining an access point and getting an address
#define ADDRESS_US 15000000ull // for the address alone, however long joining took
#define CONNECT_MS 10000u      // for a server to take a connection

// DS Medic only uses IPv4, so IPv6 stays off: the linker puts these in place
// of DSWiFi's and lwIP's own functions (ARM9_WRAP in the Makefile). With IPv6
// on, DSWiFi calls itself connected as soon as it has an address of that kind.
// It keeps one from connection to connection, so from the second one on it was
// "connected" before the router had given the console an IPv4 address, and
// nothing could be reached yet. DHCPv6 would also put its name servers in the
// place of the router's IPv4 ones.
bool __wrap_wifi_get_ip6(struct in6_addr *addr);
signed char __wrap_dhcp6_enable_stateless(void *netif);
void __wrap_netif_create_ip6_linklocal_address(void *netif, unsigned char from_mac);

bool __wrap_wifi_get_ip6(struct in6_addr *addr)
{
    (void)addr;
    return false;
}

signed char __wrap_dhcp6_enable_stateless(void *netif)
{
    (void)netif;
    return 0; // ERR_OK
}

void __wrap_netif_create_ip6_linklocal_address(void *netif, unsigned char from_mac)
{
    (void)netif;
    (void)from_mac;
}

// DSWiFi 2.0.2 gives received packets to lwIP, and runs lwIP's timers, from a
// thread of its own without taking lwIP's lock. Since libnds 2.0 any interrupt
// can bring that thread in, also while another one is in the middle of lwIP's
// lists. Now and then a packet was freed twice that way, and DS Medic crashed
// or the connection broke. These functions stand in for the ones DSWiFi calls:
// they take the lock first, unless the thread has it already, like lwIP's own
// thread when it runs the timers.
extern comutex_t lock_tcpip_core;
static volatile cothread_t g_lwip_thread; // the thread that has the lock

void __real_sys_mutex_lock(comutex_t *mutex);
void __wrap_sys_mutex_lock(comutex_t *mutex);
void __real_sys_mutex_unlock(comutex_t *mutex);
void __wrap_sys_mutex_unlock(comutex_t *mutex);
signed char __real_ethernet_input(void *packet, void *netif);
signed char __wrap_ethernet_input(void *packet, void *netif);
void __real_sys_check_timeouts(void);
void __wrap_sys_check_timeouts(void);

void __wrap_sys_mutex_lock(comutex_t *mutex)
{
    __real_sys_mutex_lock(mutex);
    if (mutex == &lock_tcpip_core)
        g_lwip_thread = cothread_get_current();
}

void __wrap_sys_mutex_unlock(comutex_t *mutex)
{
    if (mutex == &lock_tcpip_core)
        g_lwip_thread = 0;
    __real_sys_mutex_unlock(mutex);
}

signed char __wrap_ethernet_input(void *packet, void *netif)
{
    bool had = g_lwip_thread == cothread_get_current();
    if (!had)
        __wrap_sys_mutex_lock(&lock_tcpip_core);
    signed char err = __real_ethernet_input(packet, netif);
    if (!had)
        __wrap_sys_mutex_unlock(&lock_tcpip_core);
    return err;
}

void __wrap_sys_check_timeouts(void)
{
    bool had = g_lwip_thread == cothread_get_current();
    if (!had)
        __wrap_sys_mutex_lock(&lock_tcpip_core);
    __real_sys_check_timeouts();
    if (!had)
        __wrap_sys_mutex_unlock(&lock_tcpip_core);
}

bool plat_wifi_init(void)
{
    if (g_wifi_ok)
        return true;
    unsigned flags = INIT_ONLY | (isDSiMode() ? WIFI_ATTEMPT_DSI_MODE : WIFI_DS_MODE_ONLY);
    g_wifi_ok = Wifi_InitDefault(flags);
    // DSWiFi falls back to DS mode if the DSi driver cannot start
    g_wifi_dsi = g_wifi_ok && isDSiMode();
    return g_wifi_ok;
}

bool plat_wifi_dsi_mode(void)
{
    return g_wifi_dsi;
}

int plat_wifi_wfc_count(void)
{
    if (!g_wifi_ok)
        return 0;
    return Wifi_GetData(WIFIGETDATA_NUMWFCAPS, 0, NULL);
}

void plat_wifi_scan_start(void)
{
    if (!g_wifi_ok)
        return;
    Wifi_EnableWifi();
    Wifi_ScanModeFilter(WSCAN_LIST_AP_ALL);
}

// Turns the radio off and waits until it is: the ARM7 empties the list of
// access points then (arm7/source/wifi.c), so the next connection searches.
void plat_wifi_off(void)
{
    if (!g_wifi_ok)
        return;
    Wifi_DisableWifi();
    for (int f = 0; f < 60 && Wifi_GetNumAP() > 0; f++)
        swiWaitForVBlank();
}

void plat_wifi_scan_get(dm_scan *sc)
{
    memset(sc, 0, sizeof(*sc));
    sc->dsi_mode = g_wifi_dsi;
    if (!g_wifi_ok)
        return;
    int n = Wifi_GetNumAP();
    for (int i = 0; i < n && sc->n < DM_MAX_APS; i++)
    {
        Wifi_AccessPoint ap;
        if (Wifi_GetAPData(i, &ap) != WIFI_RETURN_OK)
            continue;
        dm_ap *o = &sc->ap[sc->n++];
        dm_strlcpy(o->ssid, ap.ssid, sizeof(o->ssid));
        memcpy(o->bssid, ap.bssid, 6);
        o->channel = ap.channel;
        o->rssi = ap.rssi;
        switch (ap.security_type)
        {
            case AP_SECURITY_OPEN:
                o->security = DM_SEC_OPEN;
                break;
            case AP_SECURITY_WEP:
                o->security = DM_SEC_WEP;
                break;
            case AP_SECURITY_WPA:
                o->security = DM_SEC_WPA;
                break;
            case AP_SECURITY_WPA2:
                o->security = DM_SEC_WPA2;
                break;
            default:
                o->security = DM_SEC_OTHER;
        }
        o->compatible = (ap.flags & WFLAG_APDATA_COMPATIBLE) != 0;
    }
}

int plat_net_connect_start(void)
{
    if (!g_wifi_ok)
        return -1;
    if (Wifi_GetData(WIFIGETDATA_NUMWFCAPS, 0, NULL) <= 0)
        return -1;
    Wifi_SetIP(0, 0, 0, 0, 0);
    Wifi_AutoConnect();
    g_conn_t0 = dm_time_us();
    return 0;
}

static void ip_to_bytes(uint32_t a, uint8_t o[4])
{
    // in_addr.s_addr is in network order: first octet in the low byte
    o[0] = (uint8_t)a;
    o[1] = (uint8_t)(a >> 8);
    o[2] = (uint8_t)(a >> 16);
    o[3] = (uint8_t)(a >> 24);
}

// Signal of the joined access point. The RSSI reads 0 until frames from the
// AP have been received; the signal then stays unknown (-1), not 0%.
static void conn_signal(dm_net_result *r)
{
    int rssi = Wifi_GetData(WIFIGETDATA_RSSI, 0, NULL);
    if (rssi == 0)
        return;
    dm_ap tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.rssi = (int16_t)rssi;
    r->ap_signal_pct = dm_signal_percent(&tmp, g_wifi_dsi);
}

int plat_net_connect_poll(dm_net_result *r)
{
    int st = Wifi_AssocStatus();
    if (st == ASSOCSTATUS_CANNOTCONNECT)
    {
        dm_strlcpy(r->error, "could not connect to any saved access point", sizeof(r->error));
        return -1;
    }
    if ((st == ASSOCSTATUS_ACQUIRINGDHCP || st == ASSOCSTATUS_ASSOCIATED) && !r->associated)
    {
        // joined (DHCP may still be running): this is the association time
        r->associated = true;
        r->assoc_ms = (uint32_t)((dm_time_us() - g_conn_t0) / 1000);
    }
    if (r->associated)
        conn_signal(r);
    struct in_addr gw, mask, dns1, dns2, ip = { 0 };
    if (st == ASSOCSTATUS_ASSOCIATED)
        ip = Wifi_GetIPInfo(&gw, &mask, &dns1, &dns2);
    if (ip.s_addr == 0 || ip.s_addr == INADDR_NONE)
    {
        // Whatever DSWiFi says: without an address nothing can be reached.
        uint64_t us = dm_time_us() - g_conn_t0;
        if (us > JOIN_US && (!r->associated || us > r->assoc_ms * 1000ull + ADDRESS_US))
        {
            dm_strlcpy(r->error, r->associated ? "DHCP timed out" : "connection timed out", sizeof(r->error));
            return -1;
        }
        return 0;
    }
    ip_to_bytes(ip.s_addr, r->ip);
    ip_to_bytes(gw.s_addr, r->gw);
    ip_to_bytes(mask.s_addr, r->mask);
    ip_to_bytes(dns1.s_addr, r->dns1);
    ip_to_bytes(dns2.s_addr, r->dns2);
    r->dhcp_ok = true;
    return 1;
}

void plat_net_disconnect(void)
{
    if (!g_wifi_ok)
        return;
    Wifi_DisconnectAP();
    plat_wifi_off();
}

bool plat_net_dns(const char *host, uint8_t ip[4], uint32_t *ms)
{
    uint64_t t0 = dm_time_us();
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    int rc = getaddrinfo(host, NULL, &hints, &res);
    *ms = (uint32_t)((dm_time_us() - t0) / 1000);
    if (rc != 0 || !res || !res->ai_addr)
    {
        if (res)
            freeaddrinfo(res);
        return false;
    }
    const struct sockaddr_in *sa = (const struct sockaddr_in *)(const void *)res->ai_addr;
    memcpy(ip, &sa->sin_addr.s_addr, 4);
    freeaddrinfo(res);
    return true;
}

// While the network is waited for, the screen goes on: sink gets (NULL, 0)
// ten times a second (plat_net_stream in plat.h).
typedef struct
{
    plat_sink_fn sink;
    void *ctx;
    uint64_t last;
} net_wait;

// Lets the network work. false: sink wants to stop.
static bool net_waiting(net_wait *w)
{
    cothread_yield();
    if (!w || dm_time_us() - w->last < 100000)
        return true;
    bool go = w->sink(w->ctx, NULL, 0);
    w->last = dm_time_us();
    return go;
}

static int tcp_connect(const uint8_t ip[4], uint16_t port, uint32_t timeout_ms, uint32_t *ms, bool *refused,
                       net_wait *w)
{
    *refused = false;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    ioctl(fd, FIONBIO, (char *)&one);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    memcpy(&sa.sin_addr.s_addr, ip, 4);
    uint64_t t0 = dm_time_us();
    int rc = connect(fd, (struct sockaddr *)&sa, sizeof(sa));
    if (rc != 0 && errno != EINPROGRESS && errno != EALREADY && errno != EWOULDBLOCK)
    {
        *refused = errno == ECONNREFUSED;
        *ms = (uint32_t)((dm_time_us() - t0) / 1000);
        closesocket(fd);
        return -1;
    }
    while (rc != 0)
    {
        fd_set wset;
        FD_ZERO(&wset);
        FD_SET(fd, &wset);
        struct timeval tv = { 0, 0 };
        int s = select(fd + 1, NULL, &wset, NULL, &tv);
        if (s > 0)
        {
            int err = 0;
            socklen_t len = sizeof(err);
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
            if (err != 0)
            {
                *refused = err == ECONNREFUSED;
                *ms = (uint32_t)((dm_time_us() - t0) / 1000);
                closesocket(fd);
                return -1;
            }
            break;
        }
        if (dm_time_us() - t0 > (uint64_t)timeout_ms * 1000 || !net_waiting(w))
        {
            closesocket(fd);
            return -1;
        }
    }
    *ms = (uint32_t)((dm_time_us() - t0) / 1000);
    return fd;
}

int plat_net_tcp(const uint8_t ip[4], uint16_t port, uint32_t timeout_ms, uint32_t *ms)
{
    bool refused;
    int fd = tcp_connect(ip, port, timeout_ms, ms, &refused, NULL);
    if (fd < 0)
        return refused ? 0 : -1;
    shutdown(fd, SHUT_RDWR);
    closesocket(fd);
    return 1;
}

static bool parse_ipv4(const char *s, uint8_t ip[4])
{
    for (int i = 0; i < 4; i++)
    {
        if (*s < '0' || *s > '9')
            return false;
        unsigned v = 0;
        int digits = 0;
        while (*s >= '0' && *s <= '9' && digits < 4)
        {
            v = v * 10 + (unsigned)(*s++ - '0');
            digits++;
        }
        if (v > 255 || (i < 3 && *s++ != '.'))
            return false;
        ip[i] = (uint8_t)v;
    }
    return *s == 0;
}

static bool send_all(int fd, const void *data, uint32_t len, uint64_t t0, uint32_t timeout_ms, net_wait *w)
{
    const char *p = data;
    uint32_t sent = 0;
    while (sent < len)
    {
        uint32_t part = len - sent > 1024 ? 1024 : len - sent;
        int n = send(fd, p + sent, part, 0);
        if (n > 0)
        {
            sent += (uint32_t)n;
            continue;
        }
        if (n < 0 && errno != EWOULDBLOCK && errno != EAGAIN && errno != EINPROGRESS && errno != ENOMEM &&
            errno != ENOBUFS)
            return false; // the connection is gone
        if (dm_time_us() - t0 > (uint64_t)timeout_ms * 1000 || !net_waiting(w))
            return false;
    }
    return true;
}

// Reads until the server closes the connection or the time runs out.
static int32_t recv_all(int fd, char *buf, uint32_t buflen, uint64_t t0, uint32_t timeout_ms, uint32_t *ms_first,
                        uint32_t *ms_total)
{
    uint32_t got = 0, stored = 0;
    bool first = false;
    static char chunk[1024];
    for (;;)
    {
        int n = recv(fd, chunk, sizeof(chunk), 0);
        if (n > 0)
        {
            if (!first)
            {
                first = true;
                if (ms_first)
                    *ms_first = (uint32_t)((dm_time_us() - t0) / 1000);
            }
            if (stored + 1 < buflen)
            {
                uint32_t c = (uint32_t)n;
                if (c > buflen - 1 - stored)
                    c = buflen - 1 - stored;
                memcpy(buf + stored, chunk, c);
                stored += c;
            }
            got += (uint32_t)n;
        }
        else if (n == 0)
            break; // closed
        else if (errno != EWOULDBLOCK && errno != EAGAIN)
            break;
        if (dm_time_us() - t0 > (uint64_t)timeout_ms * 1000)
            break;
        if (n <= 0)
            cothread_yield();
    }
    if (buflen)
        buf[stored] = 0;
    if (ms_total)
        *ms_total = (uint32_t)((dm_time_us() - t0) / 1000);
    return first ? (int32_t)got : -1;
}

int32_t plat_net_http(const char *host, const char *path, char *buf, uint32_t buflen, uint32_t timeout_ms,
                      uint32_t *ms_first, uint32_t *ms_total)
{
    uint8_t ip[4];
    uint32_t dns_ms, conn_ms;
    if (!plat_net_dns(host, ip, &dns_ms))
        return -1;
    uint64_t t0 = dm_time_us();
    bool refused;
    int fd = tcp_connect(ip, 80, timeout_ms, &conn_ms, &refused, NULL);
    if (fd < 0)
        return -1;
    char req[256];
    int len = snprintf(req, sizeof(req),
                       "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: DSMedic/" DM_VERSION_STR
                       " (Nintendo DS)\r\nAccept: */*\r\nConnection: close\r\n\r\n",
                       path, host);
    if (len < 0 || len >= (int)sizeof(req) || !send_all(fd, req, (uint32_t)len, t0, timeout_ms, NULL))
    {
        closesocket(fd);
        return -1;
    }
    int32_t got = recv_all(fd, buf, buflen, t0, timeout_ms, ms_first, ms_total);
    shutdown(fd, SHUT_RDWR);
    closesocket(fd);
    return got;
}

int32_t plat_net_stream(const char *host, uint16_t port, const char *head, const void *body, uint32_t body_len,
                        plat_sink_fn sink, void *ctx, uint32_t idle_ms)
{
    uint8_t ip[4];
    uint32_t dns_ms, conn_ms;
    if (!parse_ipv4(host, ip) && !plat_net_dns(host, ip, &dns_ms))
        return PLAT_NET_NO_NAME;
    net_wait w = { sink, ctx, 0 };
    bool refused;
    int fd = tcp_connect(ip, port, DM_MIN(idle_ms, CONNECT_MS), &conn_ms, &refused, &w);
    if (fd < 0)
        return PLAT_NET_NO_CONNECTION;
    int32_t got = PLAT_NET_NO_ANSWER;
    if (send_all(fd, head, (uint32_t)strlen(head), dm_time_us(), idle_ms, &w) &&
        (!body || !body_len || send_all(fd, body, body_len, dm_time_us(), idle_ms, &w)))
    {
        static char chunk[2048];
        uint64_t last = dm_time_us();
        uint32_t total = 0;
        bool any = false;
        for (;;)
        {
            int n = recv(fd, chunk, sizeof(chunk), 0);
            uint64_t now = dm_time_us();
            if (n > 0)
            {
                any = true;
                total += (uint32_t)n;
                last = now;
                if (!sink(ctx, chunk, (uint32_t)n))
                    break;
                continue;
            }
            if (n == 0 || (errno != EWOULDBLOCK && errno != EAGAIN))
                break; // closed, or an error
            if (now - last > (uint64_t)idle_ms * 1000 || !net_waiting(&w))
                break;
        }
        if (any)
            got = (int32_t)total;
    }
    shutdown(fd, SHUT_RDWR);
    closesocket(fd);
    return got;
}

// ---------------------------------------------------------------------------
// registers / CPU / misc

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

volatile uint32_t *plat_uncached(void *p, uint32_t len)
{
    DC_FlushRange(p, len);
    DC_InvalidateRange(p, len);
    return (volatile uint32_t *)memUncached(p);
}
