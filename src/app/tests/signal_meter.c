// DS Medic - All Tests > Wi-Fi > Signal Meter (an unlocked feature): follows
// the signal of one network while the user walks around.
//
// It keeps scanning and never connects. The numbers are the ones of the Wi-Fi
// scan, as the hardware gives them: dBm in DSi mode, 0 to 255 in DS mode. They
// say how two places compare, not how fast a download would be.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROWS 9
#define ROW_Y 32
#define ROW_H 15
#define EVERY 15 // frames between two readings: four a second
#define GRAPH_X 16
#define GRAPH_Y 116
#define GRAPH_H 48

static const char k_title[] = "Signal Meter";

typedef struct
{
    dm_ap ap;
    bool here; // it was in the last scan
    dm_meter m;
} network;

static struct
{
    network net[DM_MAX_APS]; // in the order in which they were found, so that none jumps away from the cursor
    int n, sel;
    bool dsi_mode;
} *g;

static network *find(const dm_ap *ap)
{
    for (int i = 0; i < g->n; i++)
        if (!memcmp(g->net[i].ap.bssid, ap->bssid, sizeof(ap->bssid)))
            return &g->net[i];
    return g->n < DM_MAX_APS ? &g->net[g->n++] : NULL;
}

static void take_reading(void)
{
    static dm_scan sc;
    plat_wifi_scan_get(&sc);
    g->dsi_mode = sc.dsi_mode;
    for (int i = 0; i < g->n; i++)
        g->net[i].here = false;
    for (int i = 0; i < sc.n; i++)
    {
        network *net = find(&sc.ap[i]);
        if (!net)
            continue;
        net->ap = sc.ap[i];
        net->here = true;
        dm_meter_add(&net->m, sc.ap[i].rssi);
    }
}

static const char *name_of(const network *net)
{
    return net->ap.ssid[0] ? net->ap.ssid : tr("(hidden)");
}

static void draw_graph(const dm_meter *m)
{
    ui_rect(SCR_TOP, GRAPH_X, GRAPH_Y, DM_METER_READINGS * 2, GRAPH_H, C_PANEL2);
    for (int i = 0; i < m->n; i++)
    {
        int h = DM_MAX(dm_signal_bar(m->v[i], g->dsi_mode) * GRAPH_H / 100, 1);
        ui_rect(SCR_TOP, GRAPH_X + i * 2, GRAPH_Y + GRAPH_H - h, 2, h, C_ACC);
    }
}

static void draw_top(void)
{
    top_header();
    ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
    if (!g->n)
    {
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 110, C_ACC_L, "Looking for networks...");
        return;
    }
    const network *net = &g->net[g->sel];
    char t[64], now[24], best[24], worst[24];
    dm_signal(now, sizeof(now), net->ap.rssi, g->dsi_mode);
    dm_signal(best, sizeof(best), net->m.best, g->dsi_mode);
    dm_signal(worst, sizeof(worst), net->m.worst, g->dsi_mode);
    phrase(t, sizeof(t), "%-s", name_of(net));
    ui_textn(SCR_TOP, &font_small, GRAPH_X, 63, C_DIM, t, 36);
    ui_text(SCR_TOP, &font_big, GRAPH_X, 76, net->here ? C_ACC_L : C_DIMMER, net->here ? now : "Out of range");
    ui_bar(SCR_TOP, GRAPH_X, 98, DM_METER_READINGS * 2, 10,
           net->here ? dm_signal_bar(net->ap.rssi, g->dsi_mode) : 0, C_ACC, C_PANEL2);
    draw_graph(&net->m);
    phrase(t, sizeof(t), "Best: %s  Weakest: %s", best, worst);
    ui_text(SCR_TOP, &font_small, GRAPH_X, 172, C_TEXT, t);
}

static void draw_bottom(int first)
{
    ui_clear(SCR_BOT, C_BG);
    bot_title(k_title, "");
    ui_text(SCR_BOT, &font_small, 8, 20, C_DIMMER, "Network");
    ui_text_right(SCR_BOT, &font_small, 176, 20, C_DIMMER, "Ch");
    ui_text_right(SCR_BOT, &font_small, SCR_W - 8, 20, C_DIMMER, "Signal");
    for (int r = 0; r < ROWS && first + r < g->n; r++)
    {
        const network *net = &g->net[first + r];
        const bool on = first + r == g->sel;
        const int y = ROW_Y + r * ROW_H;
        char t[24];
        if (on)
            ui_round_rect(SCR_BOT, 3, y - 2, SCR_W - 6, ROW_H, C_SEL);
        ui_textn(SCR_BOT, &font_small, 8, y, on ? C_ON_SEL : net->here ? C_TEXT : C_DIMMER, name_of(net), 24);
        snprintf(t, sizeof(t), "%d", net->ap.channel);
        ui_text_right(SCR_BOT, &font_small, 176, y, on ? C_ON_SEL : C_DIM, t);
        dm_signal(t, sizeof(t), net->ap.rssi, g->dsi_mode);
        ui_text_right(SCR_BOT, &font_small, SCR_W - 8, y, on ? C_ON_SEL : C_DIM, net->here ? t : "-");
    }
    bot_footer("B: done  " G_UP G_DOWN ": another network");
}

// Until B is pressed.
static void follow(void)
{
    int first = 0;
    for (uint32_t f = 0;; f++)
    {
        const plat_input *in = plat_in();
        int old = g->sel;
        if (in->down & K_B)
            return;
        if (in->repeat & K_DOWN)
            g->sel++;
        if (in->repeat & K_UP)
            g->sel--;
        for (int r = 0; r < ROWS && first + r < g->n; r++)
            if (hit(0, ROW_Y - 2 + r * ROW_H, SCR_W, ROW_H))
                g->sel = first + r;
        g->sel = DM_CLAMP(g->sel, 0, DM_MAX(g->n - 1, 0));
        first = DM_CLAMP(first, g->sel - ROWS + 1, g->sel);
        if (f % EVERY == 0 || g->sel != old)
        {
            if (f % EVERY == 0)
                take_reading();
            draw_top();
            draw_bottom(first);
            if (g->n)
                plat_snapshot("signal_meter");
        }
        plat_frame();
    }
}

void signal_meter(void)
{
    g = calloc(1, sizeof(*g));
    if (!g)
    {
        msg_box(k_title, "Not enough memory.");
        return;
    }
    work_begin(k_title, "Starting the wireless hardware...");
    bool ok = plat_wifi_init();
    work_end();
    if (ok)
    {
        plat_wifi_scan_start();
        plat_sleep_allowed(false);
        follow();
        plat_sleep_allowed(true);
        plat_wifi_off();
    }
    else
        msg_box(k_title, "The Wi-Fi hardware did not start.");
    free(g);
    g = NULL;
}
