// DS Medic - the Wi-Fi scan: the networks nearby, how strong they are, which
// channels they take and which of them this console can join.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

static const char k_title[] = "Wi-Fi Scan";

#define SCAN_FRAMES 480 // about 8 seconds: every channel is visited several times
#define LOOK_FRAMES 20

// ---------------------------------------------------------------------------
// the list, the strongest network first

typedef struct
{
    int order[DM_MAX_APS];
    ui_list list;
} networks;

static void sort(networks *w)
{
    for (int i = 0; i < A.scan.n; i++)
    {
        int j = i;
        for (; j > 0 && A.scan.ap[w->order[j - 1]].rssi < A.scan.ap[i].rssi; j--)
            w->order[j] = w->order[j - 1];
        w->order[j] = i;
    }
}

static uint16_t strength_color(const dm_ap *ap)
{
    const int bar = dm_signal_bar(ap->rssi, A.scan.dsi_mode);
    return bar >= 60 ? C_PASS : bar >= 25 ? C_ACC_L : C_WARN;
}

static void network_row(void *ctx, int i, list_row *r)
{
    static char note[64], value[24];
    const networks *w = ctx;
    const dm_ap *ap = &A.scan.ap[w->order[i]];
    phrase(note, sizeof(note), ap->compatible ? "Channel %d, %s" : "Channel %d, %s: not for this mode", ap->channel,
           dm_sec_name(ap->security));
    dm_signal(value, sizeof(value), ap->rssi, A.scan.dsi_mode);
    r->raw = true; // the name is somebody's, and the rest is in the console's language already
    r->label = ap->ssid[0] ? ap->ssid : tr("(hidden)");
    r->note = tr(note);
    r->value = tr(value);
    r->icon = ICO_WIFI;
    r->icon_color = strength_color(ap);
    r->off = !ap->compatible;
}

// ---------------------------------------------------------------------------
// the graph of the channels

#define BASE 170   // y of the axis
#define TALL 88    // a full signal
#define STEP 15    // from one channel to the next
#define FIRST 38   // x of channel 1

// A network as a hill: as high as its signal, and as wide as the channels that it takes.
static void hill_draw(const dm_ap *ap, uint16_t c, bool filled)
{
    enum { HALF = 2 * STEP }; // 20 MHz are two channels on each side
    if (ap->channel < 1 || ap->channel > DM_CHANNELS)
        return;
    const int cx = FIRST + (ap->channel - 1) * STEP;
    const int h = DM_MAX(dm_signal_bar(ap->rssi, A.scan.dsi_mode) * TALL / 100, 3);
    int last = BASE;
    for (int dx = -HALF; dx <= HALF; dx++)
    {
        const int y = BASE - h * (HALF * HALF - dx * dx) / (HALF * HALF);
        if (filled)
            ui_vline(SCR_TOP, cx + dx, y, BASE - y, ui_mix(C_PANEL, c, 110));
        ui_line(SCR_TOP, cx + dx - (dx > -HALF), last, cx + dx, y, c);
        last = y;
    }
}

static void graph_draw(const networks *w)
{
    char t[8];
    for (int c = 1; c <= DM_CHANNELS; c++)
    {
        snprintf(t, sizeof(t), "%d", c);
        ui_text_center(SCR_TOP, &font_small, FIRST + (c - 1) * STEP, BASE + 2, C_DIM, t);
    }
    const dm_ap *chosen = A.scan.n ? &A.scan.ap[w->order[w->list.sel]] : NULL;
    if (chosen)
        hill_draw(chosen, C_ACC, true);
    for (int i = 0; i < A.scan.n; i++)
        if (&A.scan.ap[i] != chosen)
            hill_draw(&A.scan.ap[i], ui_mix(C_PANEL, C_DIM, 170), false);
    ui_hline(SCR_TOP, 14, BASE, SCR_W - 28, C_DIMMER);
}

static void top_draw(const networks *w, bool live)
{
    char b[64];
    top_page(k_title);
    ui_card(SCR_TOP, 6, 23, SCR_W - 12, 164);
    ui_text_fit(SCR_TOP, &font_bold, 14, 27, 150, C_ACC_L, live ? "Scanning for networks..." : "Scan complete");
    phrase(b, sizeof(b), "%d {1?network|networks} found", A.scan.n);
    ui_text(SCR_TOP, &font_small, 14, 43, C_TEXT, b);
    ui_text_right(SCR_TOP, &font_small, SCR_W - 14, 29, C_DIM, A.scan.dsi_mode ? "DSi mode" : "DS mode");
    if (A.scan.n && !live)
    {
        phrase(b, sizeof(b), "Least used: channel %d", dm_channel_least_used(&A.scan));
        ui_text_right(SCR_TOP, &font_small, SCR_W - 14, 43, C_DIM, b);
    }
    graph_draw(w);
}

// ---------------------------------------------------------------------------
// scanning

static void bottom_empty(void)
{
    ui_rect(SCR_BOT, 0, 0, SCR_W, FOOT_Y - 2, C_PANEL);
    ui_text_center(SCR_BOT, &font_text, SCR_W / 2, 70, C_DIM, A.scan_done ? "No networks were found." : "Listening...");
}

static void show(networks *w, bool live)
{
    sort(w);
    list_update(&w->list, A.scan.n);
    if (A.scan.n)
        list_draw(&w->list);
    else
        bottom_empty();
    top_draw(w, live);
}

// Moves in the list. The graph shows the chosen one.
static void browse(networks *w, bool live)
{
    const int before = w->list.sel;
    list_input(&w->list);
    if (A.scan.n)
        list_draw(&w->list);
    if (w->list.sel != before)
        top_draw(w, live);
}

// Listens for some seconds. False: the user cancelled it.
static bool scan(networks *w)
{
    static const page_button k_live[] = { { K_B, "Cancel", false }, { K_A, "Finish now", true } };
    const uint64_t t0 = dm_time_us();
    uint32_t key = 0;
    bot_page();
    buttons_draw(k_live, 2);
    for (int f = 0; f < SCAN_FRAMES && !key; f++)
    {
        plat_frame();
        if (f % LOOK_FRAMES == 0)
        {
            plat_wifi_scan_get(&A.scan);
            show(w, true);
            if (f == 0)
                plat_snapshot("wifi_scanning");
        }
        key = buttons_input(k_live, 2);
        if (!key)
            browse(w, true);
    }
    plat_wifi_scan_get(&A.scan);
    A.scan.scan_ms = (uint32_t)((dm_time_us() - t0) / 1000);
    plat_wifi_off();
    return key != K_B;
}

// The finished list, until the user leaves it. True: for the report.
static bool look(networks *w)
{
    static const page_button k_done[] = { BACK_BUTTON, { K_A, "Report", true } };
    bot_page();
    show(w, false);
    buttons_draw(k_done, 2);
    plat_snapshot("wifi_scan");
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        const uint32_t key = buttons_input(k_done, 2);
        if (key || plat_quit_requested())
        {
            wait_release();
            return key == K_A;
        }
        browse(w, false);
    }
}

// ---------------------------------------------------------------------------
// the result

static bool g_lines; // the section holds the last scan's result

static void scan_lines(dm_section *s)
{
    sec_kv(s, ST_NONE, "Wi-Fi mode", "%s", A.scan.dsi_mode ? "DSi (Atheros, WPA2 capable)" : "DS (open/WEP only)");
    sec_kv(s, ST_NONE, "Driver", "%s", plat_wifi_lib_version());
    dm_wifi_scan_report(&A.scan, s, A.privacy);
}

void wifi_scan_again(void)
{
    if (g_lines)
        sec_again(SEC_WIFI, scan_lines);
}

bool test_wifi_scan(bool deep)
{
    networks w = { 0 };
    (void)deep;
    dm_section *s = sec_begin(SEC_WIFI);
    g_lines = A.scan_done = false;
    memset(&A.scan, 0, sizeof(A.scan));
    work_begin(k_title, "Starting the wireless hardware...");
    const bool on = plat_wifi_init();
    work_end();
    if (!on)
    {
        sec_fail(s, "The Wi-Fi hardware did not start");
        sec_note(s, "Switch the console off and on again, then try once more. If it stays like this, the Wi-Fi board "
                    "may be loose or broken.");
        sec_end(s);
        return true;
    }
    list_open(&w.list, 0, network_row, &w, 0, FOOT_Y - 2, 0);
    plat_wifi_scan_start();
    if (!scan(&w))
    {
        sec_skip(s, "Scan cancelled");
        sec_end(s);
        return false;
    }
    A.scan_done = true;
    const bool report = look(&w);
    scan_lines(s);
    g_lines = true;
    sec_end(s);
    return report;
}
