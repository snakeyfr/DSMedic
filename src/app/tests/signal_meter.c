// DS Medic - Tests > Wi-Fi > Signal Meter (an unlocked feature): follows
// the signal of one network while the user walks around.
//
// It keeps scanning and never connects. The numbers are the ones of the Wi-Fi
// scan, as the hardware gives them: dBm in DSi mode, 0 to 255 in DS mode. They
// say how two places compare, not how fast a download would be.
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "test_parts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EVERY 15 // frames between two readings: four a second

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
    int n;
    bool dsi_mode;
    ui_list list;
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

static void top_draw(void)
{
    enum { X = 16, W = 2 * DM_METER_READINGS };
    top_page(k_title);
    ui_card(SCR_TOP, 6, 24, SCR_W - 12, 163);
    if (!g->n)
    {
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 96, C_ACC_L, "Looking for networks...");
        return;
    }
    const network *net = &g->net[g->list.sel];
    char t[64], now[24], best[24], worst[24];
    dm_signal(now, sizeof(now), net->ap.rssi, g->dsi_mode);
    dm_signal(best, sizeof(best), net->m.best, g->dsi_mode);
    dm_signal(worst, sizeof(worst), net->m.worst, g->dsi_mode);
    ui_text_fit_raw(SCR_TOP, &font_bold, X, 29, W, C_DIM, name_of(net));
    ui_text(SCR_TOP, &font_big, X, 46, net->here ? C_ACC_L : C_DIMMER, net->here ? now : "Out of range");
    ui_bar(SCR_TOP, X, 72, W, 9, net->here ? dm_signal_bar(net->ap.rssi, g->dsi_mode) : 0, C_ACC, C_PANEL2);
    test_graph graph = { .n = 0 };
    for (int i = 0; i < net->m.n; i++)
        graph_add(&graph, dm_signal_bar(net->m.v[i], g->dsi_mode));
    graph_draw(SCR_TOP, X, 89, W, 72, &graph, C_ACC);
    phrase(t, sizeof(t), "Best: %s  Weakest: %s", best, worst);
    ui_text(SCR_TOP, &font_small, X, 168, C_TEXT, t);
}

static void network_row(void *ctx, int i, list_row *r)
{
    static char value[24];
    const network *net = &g->net[i];
    (void)ctx;
    dm_signal(value, sizeof(value), net->ap.rssi, g->dsi_mode);
    r->raw = true;
    r->label = name_of(net);
    r->value = net->here ? tr(value) : "-";
    r->icon = ICO_WIFI;
    r->off = !net->here;
}

// Until B is pressed.
static void follow(void)
{
    static const page_button k_done[] = { { K_B, "Done", true } };
    list_open(&g->list, 0, network_row, NULL, 0, FOOT_Y - 2, 0);
    bot_page();
    ui_text_center(SCR_BOT, &font_text, SCR_W / 2, 70, C_DIM, "Listening...");
    buttons_draw(k_done, 1);
    for (uint32_t f = 0; !plat_quit_requested(); f++)
    {
        const int before = g->list.sel;
        if (buttons_input(k_done, 1))
            return;
        list_input(&g->list);
        if (f % EVERY == 0)
        {
            take_reading();
            list_update(&g->list, g->n);
        }
        if (f % EVERY == 0 || g->list.sel != before)
        {
            top_draw();
            if (g->n)
                plat_snapshot("signal_meter");
        }
        if (g->n)
            list_draw(&g->list);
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
    const bool ok = plat_wifi_init();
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
