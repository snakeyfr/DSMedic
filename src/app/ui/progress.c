// DS Medic - what is shown while a check, a download or a repair is running. B
// stops it, except during a repair.
//
// Drawing it and waiting for the screen takes about 20 ms, and nothing else is
// done in that time. So it is drawn ten times a second at most, and in between
// only the B button is looked at.
//
// A health check runs many checks one after the other: the top screen then has
// the list of them (work_plan), each with its result once it is done, and the
// drawn console gets the colours of the results.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "catalog.h"
#include "lang.h"
#include "plain.h"

#include <stdio.h>
#include <string.h>

#define WAIT_US 100000    // between two pictures
#define WAIT_NET_US 50000 // the same while the network is in use: its own work is done while a frame is waited for

static struct
{
    char title[40];
    char what[64];
    int pct;
    uint64_t next_us; // when to draw again
    uint64_t start_us;
    bool cancelled;
    bool locked;   // repair in progress: B does nothing
    bool net;      // the network is in use
    bool own_top;  // the check draws the top screen itself
    void (*draw)(void); // with this, or NULL: only at its start
    bool b_was_up; // B was let go since the start: a press counts
    int beat;
    // what is on the screen
    int shown_pct;
    char shown_what[64];
    uint32_t shown_secs;
} W;

static struct
{
    uint8_t ids[SEC_COUNT];
    int n;
} g_plan;

// ---------------------------------------------------------------------------
// the bottom screen

#define RING_X (SCR_W / 2)
#define RING_Y 78
#define RING_R 36

// A line that beats like the one on a heart monitor runs along below the ring.
static void beat_draw(void)
{
    static const int8_t k_wave[] = { 0, 0, -2, 3, -11, 13, -5, 0, 2, 0 };
    enum { X = 48, Y = 128, W_ = 160, STEP = 4 };
    ui_page_part(SCR_BOT, Y - 14, 28);
    ui_hline(SCR_BOT, X, Y, W_, C_LINE);
    const int at = W.beat * STEP % (W_ - STEP * (int)sizeof(k_wave));
    for (int i = 1; i < (int)sizeof(k_wave); i++)
        ui_line(SCR_BOT, X + at + (i - 1) * STEP, Y + k_wave[i - 1], X + at + i * STEP, Y + k_wave[i], C_ACC);
}

static void ring_draw(void)
{
    char p[8];
    ui_page_part(SCR_BOT, RING_Y - RING_R - 2, 2 * RING_R + 4);
    if (W.pct < 0)
    {
        ui_ring(SCR_BOT, RING_X, RING_Y, RING_R, 7, 100, C_PANEL2, C_PANEL2);
        ui_icon(SCR_BOT, W.net ? ICO_WIFI : ICO_HEART, UI_BIG, RING_X - 12, RING_Y - 12, C_ACC_L);
        return;
    }
    ui_ring(SCR_BOT, RING_X, RING_Y, RING_R, 7, W.pct, C_ACC, C_PANEL2);
    snprintf(p, sizeof(p), "%d%%", W.pct);
    ui_text_center(SCR_BOT, &font_big, RING_X, ui_middle(&font_big, RING_Y - 10, 20), C_TEXT, p);
}

static void work_draw(void)
{
    if (W.pct != W.shown_pct)
        ring_draw();
    if (strcmp(W.what, W.shown_what))
    {
        ui_page_part(SCR_BOT, 20, 20);
        ui_text_fit(SCR_BOT, &font_small, DM_MAX((SCR_W - ui_width(&font_small, W.what)) / 2, 8), 23, SCR_W - 16, C_DIM,
                    W.what);
    }
    beat_draw();
    const uint32_t secs = (uint32_t)((dm_time_us() - W.start_us) / 1000000);
    if (secs != W.shown_secs)
    {
        char t[24];
        ui_page_part(SCR_BOT, 145, 14);
        phrase(t, sizeof(t), "%lu:%02lu elapsed", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
        ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 146, C_DIMMER, t);
    }
    W.shown_pct = W.pct;
    W.shown_secs = secs;
    dm_strlcpy(W.shown_what, W.what, sizeof(W.shown_what));
}

// ---------------------------------------------------------------------------
// the top screen

static void message_top(ui_icon_id icon, uint16_t c, const char *heading, const char *sub)
{
    top_page(NULL);
    ui_card(SCR_TOP, 20, 42, SCR_W - 40, 108);
    ui_disc(SCR_TOP, SCR_W / 2, 74, 22, ui_mix(C_PANEL, c, ui_is_light() ? 40 : 70));
    ui_icon(SCR_TOP, icon, UI_BIG, SCR_W / 2 - 12, 62, c);
    ui_text_fit(SCR_TOP, &font_bold, DM_MAX((SCR_W - ui_width(&font_bold, heading)) / 2, 28), 102, SCR_W - 56, C_TEXT,
                heading);
    ui_para_center(SCR_TOP, &font_small, SCR_W / 2, 119, SCR_W - 56, 2, C_DIM, sub);
}

static void plan_row(int i, int y, bool running)
{
    const dm_section *s = &A.sec[g_plan.ids[i]];
    const check_info *info = catalog_find(s->id);
    const dm_status st = s->skipped ? ST_SKIP : s->status;
    if (running)
        ui_round(SCR_TOP, 122, y - 1, 129, 16, 5, C_SEL);
    if (s->ran)
        ui_icon(SCR_TOP, ui_status_icon(st), UI_SMALL, 126, y + 1, ui_status_color(st));
    else
        ui_icon(SCR_TOP, info ? info->icon : ICO_INFO, UI_SMALL, 126, y + 1, running ? C_ACC_L : C_DIMMER);
    ui_text_fit(SCR_TOP, running ? &font_bold : &font_text, 142, y, 107, running || s->ran ? C_TEXT : C_DIM,
                dm_plain_name(s->id, s->title));
}

static void plan_top(void)
{
    top_page("Health check");
    art_look a = art_results();
    art_console(SCR_TOP, 7, 34, 106, &a, NULL, NULL);
    int now = 0;
    while (now < g_plan.n && A.sec[g_plan.ids[now]].ran)
        now++;
    ui_card(SCR_TOP, 119, 24, 134, DM_MIN(g_plan.n, 10) * 16 + 6);
    const int first = DM_MAX(DM_MIN(now - 6, g_plan.n - 10), 0);
    for (int i = first; i < g_plan.n && i < first + 10; i++)
        plan_row(i, 28 + (i - first) * 16, i == now);
}

void work_plan(const int *ids, int n)
{
    g_plan.n = DM_MIN(n, SEC_COUNT);
    for (int i = 0; i < g_plan.n; i++)
    {
        g_plan.ids[i] = (uint8_t)ids[i];
        A.sec[ids[i]].ran = false;
    }
}

// ---------------------------------------------------------------------------

static void work_reset(const char *title, const char *what)
{
    memset(&W, 0, sizeof(W));
    dm_strlcpy(W.title, title, sizeof(W.title));
    dm_strlcpy(W.what, what ? what : "", sizeof(W.what));
    W.pct = -1;
    W.shown_pct = -2;
    W.shown_secs = UINT32_MAX;
    W.start_us = dm_time_us();
}

// The bottom screen for the first time.
static void work_show(const char *stop)
{
    bot_page();
    ui_text_fit(SCR_BOT, &font_bold, DM_MAX((SCR_W - ui_width(&font_bold, W.title)) / 2, 8), 7, SCR_W - 16, C_TEXT,
                W.title);
    if (stop)
        buttons_draw(&(page_button){ K_B, stop, false }, 1);
    else
        ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, FOOT_Y + 6, C_DIM, "Please wait...");
    work_draw();
    plat_snapshot(W.locked ? "work repair" : W.own_top ? "work part" : "work");
    plat_frame();
    W.next_us = dm_time_us() + (W.net ? WAIT_NET_US : WAIT_US);
}

void work_begin(const char *title, const char *what)
{
    work_reset(title, what);
    if (g_plan.n)
        plan_top();
    else
        message_top(ICO_HEART, C_ACC_L, "Checking...", "Please keep the console powered on.");
    work_show("Cancel");
}

void work_begin_net(const char *title, const char *what)
{
    work_reset(title, what);
    W.net = true;
    message_top(ICO_WIFI, C_ACC_L, "Using the network...", "Keep the console near your access point.");
    work_show("Cancel");
}

void work_begin_repair(const char *title, const char *what)
{
    work_reset(title, what);
    W.locked = true;
    message_top(ICO_BANDAGE, C_WARN, "Repair in progress", "Do not turn the console off\nor take out the SD card.");
    work_show(NULL);
}

void work_begin_part(const char *title, const char *what, const char *stop, void (*draw)(void))
{
    work_reset(title, what);
    W.own_top = true;
    W.draw = draw;
    work_show(stop);
}

static void look_at_b(bool held)
{
    if (held && W.b_was_up && !W.locked)
        W.cancelled = true;
    W.b_was_up |= !held;
}

bool work_tick(int pct, const char *what)
{
    if (pct >= 0)
        W.pct = DM_CLAMP(pct, 0, 100);
    if (what && what[0])
        dm_strlcpy(W.what, what, sizeof(W.what));
    look_at_b(plat_b_held());
    const uint64_t now = dm_time_us();
    if (now < W.next_us)
        return !W.cancelled;
    W.beat++;
    work_draw();
    if (W.draw)
        W.draw();
    if (!W.locked && !W.net) // a repair and the network have the console to themselves
        top_refresh();
    plat_frame();
    look_at_b(plat_in()->held & K_B);
    if (!W.locked && hit(0, FOOT_Y, SCR_W, FOOT_H))
        W.cancelled = true;
    W.next_us = W.net ? now + WAIT_NET_US : dm_time_us() + WAIT_US;
    return !W.cancelled;
}

const char *work_what(void)
{
    return W.what;
}

void work_cancel(void)
{
    if (!W.locked)
        W.cancelled = true;
}

bool work_progress_cb(void *ctx, int pct, const char *what)
{
    (void)ctx;
    return work_tick(pct, what);
}

void work_end(void)
{
    wait_release();
    // The result may be a message on the bottom screen: "Checking..." and "Do
    // not turn the console off" must not stay above it.
    if (!g_plan.n)
        top_console();
}
