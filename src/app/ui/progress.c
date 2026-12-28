// DS Medic - the progress screen while a check, a download or a repair is
// running. B stops it, except during a repair.
//
// Drawing it and waiting for the screen takes about 20 ms, and nothing else is
// done in that time. So it is drawn ten times a second at most, and in between
// only the B button is looked at.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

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
    bool locked;  // repair in progress: B does nothing
    bool net;     // the network is in use
    bool own_top; // the check draws the top screen itself
    bool b_was_up; // B was let go since the start: a press counts
    int spin;
} W;

static void work_draw(void)
{
    ui_rect(SCR_BOT, 0, 18, SCR_W, SCR_H - 31, C_BG);
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 50, C_TEXT, W.title);
    char lines[3][64];
    int n = ui_wrap(W.what, 40, lines, 3);
    for (int i = 0; i < n; i++)
        ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 72 + i * 11, C_DIM, lines[i]);
    if (W.pct >= 0)
    {
        ui_bar(SCR_BOT, 28, 112, 200, 12, W.pct, C_ACC, C_PANEL2);
        char p[8];
        snprintf(p, sizeof(p), "%d%%", W.pct);
        ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 128, C_ACC_L, p);
    }
    else
    {
        // indeterminate: moving block
        ui_rect(SCR_BOT, 28, 112, 200, 12, C_PANEL2);
        int x = (W.spin * 6) % 170;
        ui_rect(SCR_BOT, 29 + x, 113, 30, 10, C_ACC);
    }
    uint32_t secs = (uint32_t)((dm_time_us() - W.start_us) / 1000000);
    char t[24];
    phrase(t, sizeof(t), "%lu:%02lu elapsed", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 150, C_DIMMER, t);
    if (W.own_top)
        return;
    // heartbeat on the top screen
    ui_rect(SCR_TOP, 100, 150, 56, 20, C_BG);
    for (int i = 0; i < 3; i++)
        ui_circle(SCR_TOP, 112 + i * 16, 160, i == W.spin / 2 % 3 ? 5 : 3, i == W.spin / 2 % 3 ? C_ACC : C_ACC_D, true);
}

static void work_top(const char *heading, const char *sub)
{
    top_header();
    top_identity(62);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 110, C_ACC_L, heading);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 126, C_DIM, sub);
}

static void work_reset(const char *title, const char *what)
{
    memset(&W, 0, sizeof(W));
    dm_strlcpy(W.title, title, sizeof(W.title));
    dm_strlcpy(W.what, what ? what : "", sizeof(W.what));
    W.pct = -1;
    W.start_us = dm_time_us();
}

// The bottom screen for the first time.
static void work_show(const char *hint)
{
    ui_clear(SCR_BOT, C_BG);
    bot_title(W.title, "");
    bot_footer(hint);
    work_draw();
    plat_snapshot(W.locked ? "work repair" : W.own_top ? "work part" : "work");
    plat_frame();
    W.next_us = dm_time_us() + (W.net ? WAIT_NET_US : WAIT_US);
}

void work_begin(const char *title, const char *what)
{
    work_reset(title, what);
    work_top("Running diagnostics...", "Please keep the console powered on.");
    work_show("B: Cancel");
}

void work_begin_net(const char *title, const char *what)
{
    work_reset(title, what);
    W.net = true;
    work_top("Using the network...", "Keep the console near your access point.");
    work_show("B: Cancel");
}

void work_begin_repair(const char *title, const char *what)
{
    work_reset(title, what);
    W.locked = true;
    top_header();
    top_identity(62);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 104, C_WARN, G_WARN " Repair in progress " G_WARN);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 122, C_TEXT, "Do not turn the console off");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 134, C_TEXT, "or take out the SD card.");
    work_show("Please wait...");
}

void work_begin_part(const char *title, const char *what)
{
    work_reset(title, what);
    W.own_top = true;
    work_show("B: Skip");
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
    W.spin++;
    work_draw();
    if (!W.locked && !W.net) // a repair and the network have the console to themselves
        top_refresh();
    plat_frame();
    look_at_b(plat_in()->held & K_B);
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
    // The result may be a message on the bottom screen: "Running..." and "Do
    // not turn the console off" must not stay above it.
    top_header();
    top_identity(62);
}
