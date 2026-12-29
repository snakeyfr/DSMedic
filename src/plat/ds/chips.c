// DS Medic on the console - the Chip Test: puts the questions of
// core/tests/chiptest.h to the units inside the main chip, and leaves them as
// they were.
//
// After GBATEK (https://problemkaputt.de/gbatek.htm): "DS Maths", "DS DMA
// Transfers", "DSi New DMA (NDMA)", "GBA Timers", "DS 3D Tests" and "DS Video
// Capture and Main Memory Display Mode".
// SPDX-License-Identifier: MIT
#include "ds.h"
#include "ui.h"

#include <malloc.h>
#include <stdlib.h>

#include <nds/arm9/postest.h>

// Waits until a unit is done, but not forever: one that is broken may never be.
#define WAIT_WHILE(busy)                                   \
    for (int turns = 0; (busy) && turns < 100000; turns++) \
        ;

// ---------------------------------------------------------------------------
// divisions and square roots

#define DIV_BY_ZERO BIT(14)

static bool fits32(int64_t v)
{
    return v == (int32_t)v;
}

static dm_quotient divide(dm_division d, int mode)
{
    const int ime = enterCriticalSection(); // an interrupt might divide too
    REG_DIVCNT = (uint16_t)mode;
    REG_DIV_NUMER = d.number;
    REG_DIV_DENOM = d.by;
    WAIT_WHILE(REG_DIVCNT & DIV_BUSY)
    const dm_quotient q = { REG_DIV_RESULT, REG_DIVREM_RESULT, (REG_DIVCNT & DIV_BY_ZERO) != 0 };
    leaveCriticalSection(ime);
    return q;
}

// Each division in every mode that is wide enough. With 32 bits, a division by zero has an answer of its own: left out.
static dm_answers divisions(void)
{
    dm_answers a = { 0, 0 };
    for (int i = 0; i < DM_SUMS; i++)
    {
        const dm_division d = dm_division_ask(i);
        const bool small = fits32(d.number) && fits32(d.by) && d.by && d.number != INT32_MIN;
        for (int mode = small ? DIV_32_32 : fits32(d.by) ? DIV_64_32 : DIV_64_64; mode <= DIV_64_64; mode++)
        {
            const dm_quotient q = divide(d, mode);
            a.asked++;
            a.right += dm_division_right(d, &q);
        }
    }
    return a;
}

static uint32_t root(uint64_t x, int mode)
{
    const int ime = enterCriticalSection();
    REG_SQRTCNT = (uint16_t)mode;
    if (mode == SQRT_64)
        REG_SQRT_PARAM = x;
    else
        REG_SQRT_PARAM_L = (uint32_t)x;
    WAIT_WHILE(REG_SQRTCNT & SQRT_BUSY)
    const uint32_t r = REG_SQRT_RESULT;
    leaveCriticalSection(ime);
    return r;
}

static dm_answers square_roots(void)
{
    dm_answers a = { 0, 0 };
    for (int i = 0; i < DM_SUMS; i++)
    {
        const uint64_t x = dm_root_ask(i);
        for (int mode = x <= UINT32_MAX ? SQRT_32 : SQRT_64; mode <= SQRT_64; mode++)
        {
            a.asked++;
            a.right += dm_root_right(x, root(x, mode));
        }
    }
    return a;
}

// ---------------------------------------------------------------------------
// copies

#define COPY_WORDS 1024

static void copy_new_dma(int channel, const void *from, void *to)
{
    REG_NDMA_SRC(channel) = (uint32_t)from;
    REG_NDMA_DEST(channel) = (uint32_t)to;
    REG_NDMA_BLENGTH(channel) = COPY_WORDS;
    REG_NDMA_BDELAY(channel) = 0;
    REG_NDMA_CR(channel) = NDMA_ENABLE | NDMA_START_NOW | NDMA_SRC_INC | NDMA_DST_INC;
    WAIT_WHILE(ndmaBusy((uint8_t)channel))
    REG_NDMA_CR(channel) = 0;
}

static bool copy_right(int channel, bool new_dma, volatile uint32_t *from, volatile uint32_t *to)
{
    const uint32_t seed = (uint32_t)channel * 77 + (new_dma ? 1000 : 1);
    uint32_t x = seed;
    for (int i = 0; i < COPY_WORDS; i++)
    {
        x = dm_next_random(x);
        from[i] = x;
        to[i] = ~x;
    }
    if (new_dma)
        copy_new_dma(channel, (const void *)from, (void *)to);
    else
        dmaCopyWords((uint8_t)channel, (const void *)from, (void *)to, COPY_WORDS * 4);
    x = seed;
    for (int i = 0; i < COPY_WORDS; i++)
    {
        x = dm_next_random(x);
        if (to[i] != x)
            return false;
    }
    return true;
}

// The four channels of every DS, and the four new ones of a DSi unless a loader has locked them. One that is at work for
// somebody else (the cameras) is left alone.
static dm_answers copies(void)
{
    dm_answers a = { 0, 0 };
    void *mem = aligned_alloc(32, COPY_WORDS * 8);
    if (!mem)
        return a;
    volatile uint32_t *from = plat_uncached(mem, COPY_WORDS * 8), *to = from + COPY_WORDS;
    const bool has_new = isDSiMode() && (R9_SCFG_EXT & BIT(16));
    for (int i = 0; i < (has_new ? 8 : 4); i++)
    {
        const uint8_t channel = (uint8_t)(i & 3);
        if (i < 4 ? dmaBusy(channel) : ndmaBusy(channel))
            continue;
        a.asked++;
        a.right += copy_right(channel, i >= 4, from, to);
    }
    free(mem);
    return a;
}

// ---------------------------------------------------------------------------
// timers. 0 and 1 are the clock (time.c) and 3 belongs to the Wi-Fi library.
// 2 is free, unless something in libnds has started its system counter.

#define FREE_TIMER 2
#define TIMER_IN_USE (TIMER_CR(FREE_TIMER) & TIMER_ENABLE)
#define TICKS_PER_MS 33514u // the system clock

// Lets the timer count for a while, and compares it with the clock.
static bool speed_right(uint32_t divider, uint32_t clocks_per_tick, uint32_t us)
{
    int ime = enterCriticalSection();
    TIMER_CR(FREE_TIMER) = 0;
    TIMER_DATA(FREE_TIMER) = 0;
    const uint64_t t0 = dm_time_us();
    TIMER_CR(FREE_TIMER) = (uint16_t)(TIMER_ENABLE | divider);
    leaveCriticalSection(ime);
    WAIT_WHILE(dm_time_us() - t0 < us)
    ime = enterCriticalSection();
    const uint32_t ticks = TIMER_DATA(FREE_TIMER);
    const uint32_t passed = (uint32_t)(dm_time_us() - t0);
    TIMER_CR(FREE_TIMER) = 0;
    leaveCriticalSection(ime);
    const uint32_t expected = (uint32_t)((uint64_t)passed * TICKS_PER_MS / 1000 / clocks_per_tick);
    const uint32_t off = ticks > expected ? ticks - expected : expected - ticks;
    return off <= expected / 50 + 2;
}

static dm_answers timer_speeds(void)
{
    static const struct
    {
        uint16_t divider, clocks;
        uint32_t us;
    } k_speeds[] = { { ClockDivider_1, 1, 1000 }, { ClockDivider_64, 64, 4000 }, { ClockDivider_256, 256, 16000 },
                     { ClockDivider_1024, 1024, 60000 } };
    dm_answers a = { DM_ARRAY_LEN(k_speeds), 0 };
    if (TIMER_IN_USE)
        return (dm_answers){ 0, 0 };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_speeds); i++)
    {
        bool ok = false;
        for (int again = 0; again < 3 && !ok; again++) // an interrupt may get in between
            ok = speed_right(k_speeds[i].divider, k_speeds[i].clocks, k_speeds[i].us);
        a.right += ok;
    }
    return a;
}

static volatile uint32_t g_interrupts;

static void on_timer(void)
{
    g_interrupts++;
}

// 50 interrupts, half a millisecond apart
static dm_answers interrupts(void)
{
    dm_answers a = { 50, 0 };
    if (TIMER_IN_USE)
        return (dm_answers){ 0, 0 };
    g_interrupts = 0;
    const uint64_t t0 = dm_time_us();
    timerStart(FREE_TIMER, ClockDivider_1, TIMER_FREQ(2000), on_timer);
    WAIT_WHILE(g_interrupts < a.asked && dm_time_us() - t0 < 100000)
    const uint32_t us = (uint32_t)(dm_time_us() - t0);
    timerStop(FREE_TIMER);
    irqClear(IRQ_TIMER(FREE_TIMER));
    a.right = DM_MIN(g_interrupts, a.asked);
    if (a.right == a.asked && us < 24000) // too early: some of them had no reason
        a.right = 0;
    return a;
}

uint32_t plat_frame_ns(void)
{
    enum { FRAMES = 60 };
    swiWaitForVBlank();
    const uint64_t t0 = dm_time_us();
    for (int i = 0; i < FRAMES; i++)
        swiWaitForVBlank();
    return (uint32_t)((dm_time_us() - t0) * 1000 / FRAMES);
}

// ---------------------------------------------------------------------------
// the second processor

static dm_answers second_processor(void)
{
    dm_answers a = { 50, 0 };
    dm_arm7_info i;
    // The first answer that does not come ends it: waiting for one takes more than a second.
    for (uint32_t n = 0; n < a.asked && plat_arm7(DM_CMD_PM, 0, &i); n++)
        a.right += i.last_cmd == DM_CMD_PM && i.pm_ok;
    return a;
}

// ---------------------------------------------------------------------------
// 3D: matrices

#define GFX_AT_WORK (GFX_STATUS_BUSY | GFX_STATUS_MATRIX_STACK_BUSY | GFX_STATUS_TEST_BUSY)

static bool start_3d(void)
{
    powerOn(POWER_3D_CORE | POWER_MATRIX);
    if (!glInit())
        return false;
    glResetMatrixStack();
    glClearColor(0, 0, 0, 31);
    glClearPolyID(0);
    glClearDepth(GL_MAX_DEPTH);
    glDisable(GL_TEXTURE_2D | GL_ANTIALIAS | GL_BLEND | GL_FOG | GL_OUTLINE);
    glViewport(0, 0, 255, 191);
    return true;
}

static void end_3d(void)
{
    glResetMatrixStack();
    WAIT_WHILE(GFX_STATUS & GFX_AT_WORK)
    powerOff(POWER_3D_CORE | POWER_MATRIX);
}

static void load_matrix(GL_MATRIX_MODE_ENUM which, const int32_t m[16])
{
    glMatrixMode(which);
    for (int i = 0; i < 16; i++)
        MATRIX_LOAD4x4 = m[i];
}

static void read_clip(int32_t out[16])
{
    WAIT_WHILE(GFX_STATUS & GFX_AT_WORK)
    for (int i = 0; i < 16; i++)
        out[i] = MATRIX_READ_CLIP[i];
}

// Whether a cube of half the view's size is in sight when it stands at x.
static bool in_sight(v16 x)
{
    BoxTest_Asynch(x, inttov16(0), inttov16(0), floattov16(0.5), floattov16(0.5), floattov16(0.5));
    WAIT_WHILE(GFX_STATUS & GFX_AT_WORK)
    return (GFX_STATUS & GFX_STATUS_TEST_INSIDE) != 0;
}

static dm_matrix_answer ask_matrices(const dm_matrices *m)
{
    dm_matrix_answer a;
    load_matrix(GL_PROJECTION, m->projection);
    load_matrix(GL_MODELVIEW, m->position);
    read_clip(a.clip);
    PosTest_Asynch(m->point[0], m->point[1], m->point[2]);
    WAIT_WHILE(GFX_STATUS & GFX_AT_WORK)
    for (int i = 0; i < 4; i++)
        a.point[i] = GFX_POS_RESULT[i];
    glPushMatrix();
    glLoadIdentity();
    glPopMatrix(1);
    read_clip(a.restored);
    glLoadIdentity();
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    a.inside = in_sight(inttov16(0));
    a.outside = in_sight(inttov16(4));
    return a;
}

static dm_answers matrices(void)
{
    dm_answers a = { DM_MATRICES, 0 };
    if (!start_3d())
        return a;
    for (int i = 0; i < DM_MATRICES; i++)
    {
        const dm_matrices m = dm_matrices_ask(i);
        const dm_matrix_answer r = ask_matrices(&m);
        a.right += dm_matrices_right(&m, &r);
    }
    end_3d();
    return a;
}

// ---------------------------------------------------------------------------
// pictures. The main display unit can write what it shows into video memory.

// Its next picture, or only the 3D part of it, in video memory B. NULL: it never came.
static const uint16_t *capture(int source)
{
    VRAM_B_CR = VRAM_ENABLE | VRAM_B_LCD;
    for (int i = 0; i < SCR_W * SCR_H; i++)
        VRAM_B[i] = 0;
    swiWaitForVBlank();
    REG_DISPCAPCNT = DCAP_ENABLE | DCAP_MODE(DCAP_MODE_A) | DCAP_SRC_A(source) | DCAP_SIZE(DCAP_SIZE_256x192) |
                     DCAP_BANK(DCAP_BANK_VRAM_B) | DCAP_A(16);
    for (int i = 0; i < 3 && (REG_DISPCAPCNT & DCAP_ENABLE); i++)
        swiWaitForVBlank();
    return REG_DISPCAPCNT & DCAP_ENABLE ? NULL : VRAM_B;
}

static void draw_3d(const dm_quad *quads)
{
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE);
    glBegin(GL_QUADS);
    for (int i = 0; i < DM_QUADS; i++)
    {
        const dm_quad *q = &quads[i];
        glColor(q->color);
        glVertex3v16(q->x0, q->y0, q->z);
        glVertex3v16(q->x0, q->y1, q->z);
        glVertex3v16(q->x1, q->y1, q->z);
        glVertex3v16(q->x1, q->y0, q->z);
    }
    glEnd();
    glFlush(0);
    swiWaitForVBlank(); // from here on the next frame has it
}

// Nobody sees this picture: it is drawn behind the one on the screen.
static dm_answers picture_3d(void)
{
    dm_answers a = { DM_3D_DOTS, 0 };
    dm_quad *quads = malloc(DM_QUADS * sizeof(dm_quad));
    if (!quads)
        return (dm_answers){ 0, 0 };
    const uint8_t vram_b = VRAM_B_CR;
    if (start_3d())
    {
        const uint32_t mode = REG_DISPCNT;
        const uint16_t front = REG_BG3CNT, back = REG_BG0CNT;
        dm_3d_scene(quads);
        swiWaitForVBlank();
        REG_BG3CNT = (uint16_t)((front & ~3) | BG_PRIORITY(0));
        REG_BG0CNT = BG_PRIORITY(3);
        REG_DISPCNT = mode | DISPLAY_BG0_ACTIVE | ENABLE_3D;
        draw_3d(quads);
        const uint16_t *picture = capture(DCAP_SRC_A_3DONLY);
        if (picture)
            a.right = DM_3D_DOTS - (uint32_t)dm_3d_wrong_dots(picture);
        REG_DISPCNT = mode;
        REG_BG3CNT = front;
        REG_BG0CNT = back;
        end_3d();
    }
    VRAM_B_CR = vram_b;
    free(quads);
    return a;
}

// The upper screen as the display unit makes it, dot by dot against what was drawn.
static dm_answers picture_2d(void)
{
    dm_answers a = { SCR_W * SCR_H, 0 };
    const uint8_t vram_b = VRAM_B_CR;
    plat_frame();
    const uint16_t *picture = capture(DCAP_SRC_A_COMPOSITED), *drawn = ui_fb(SCR_TOP);
    for (uint32_t i = 0; picture && i < a.asked; i++)
        a.right += ((picture[i] ^ drawn[i]) & 0x7FFF) == 0;
    VRAM_B_CR = vram_b;
    return a;
}

// ---------------------------------------------------------------------------

dm_answers plat_chip_ask(dm_unit unit)
{
    static dm_answers (*const k_ask[DM_UNITS])(void) = {
        [DM_UNIT_LINK] = second_processor,
        [DM_UNIT_DIVIDER] = divisions,
        [DM_UNIT_ROOTS] = square_roots,
        [DM_UNIT_DMA] = copies,
        [DM_UNIT_TIMERS] = timer_speeds,
        [DM_UNIT_INTERRUPTS] = interrupts,
        [DM_UNIT_MATRICES] = matrices,
        [DM_UNIT_3D] = picture_3d,
        [DM_UNIT_2D] = picture_2d,
    };
    return k_ask[unit]();
}
