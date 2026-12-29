// DS Medic on the console - the start, and what happens in every frame: the
// pictures go to the screens, the buttons and the stylus are read.
// SPDX-License-Identifier: MIT
#include "ds.h"
#include "ui.h"

#include <dirent.h>
#include <stdlib.h>

#include <fat.h>
#include <nds/arm9/sdmmc.h>

static plat_input g_in;
static uint32_t g_frames;
char ds_argv0[96];
static int g_bg_main, g_bg_sub;
static bool g_fat_ok;
char ds_root[8];

static bool try_root(const char *drive)
{
    DIR *d = opendir(drive);
    if (!d)
        return false;
    closedir(d);
    dm_strlcpy(ds_root, drive, sizeof(ds_root));
    return true;
}

// Which card DS Medic keeps its files on: "sd:/" (the DSi's SD slot) or
// "fat:/" (a flashcart), "" when neither can be read. Never the NAND, also
// when DS Medic was started from there.
static void find_root(void)
{
    ds_root[0] = '\0';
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
        dm_strlcpy(ds_argv0, argv[0], sizeof(ds_argv0));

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

    ds_timer_start();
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
        int y0, y1; // only these lines are different
        if (!ui_changed(s, &y0, &y1))
            continue;
        uint16_t *src = ui_fb(s);
        uint16_t *dst = bgGetGfxPtr(s == SCR_TOP ? g_bg_main : g_bg_sub);
        DC_FlushRange(src + y0 * SCR_W, (uint32_t)(y1 - y0) * SCR_W * 2);
        for (int y = y0; y < y1; y += LINES)
            dmaCopyWords(3, src + y * SCR_W, dst + y * SCR_W, (uint32_t)DM_MIN(LINES, y1 - y) * SCR_W * 2);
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

bool plat_b_held(void)
{
    return !(REG_KEYINPUT & KEY_B);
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
