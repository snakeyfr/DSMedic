// DS Medic - the Wi-Fi scan: the networks nearby, how strong they are and
// which of them this console can join.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>

#define SCAN_ROWS 9

static void scan_sort(const dm_scan *sc, int *order)
{
    for (int i = 0; i < sc->n; i++)
        order[i] = i;
    // insertion sort by signal strength, strongest first
    for (int i = 1; i < sc->n; i++)
    {
        int v = order[i], j = i - 1;
        int pv = dm_signal_percent(&sc->ap[v], sc->dsi_mode);
        while (j >= 0 && dm_signal_percent(&sc->ap[order[j]], sc->dsi_mode) < pv)
        {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = v;
    }
}

static void scan_draw(const dm_scan *sc, int first, uint32_t ms, bool live)
{
    int order[DM_MAX_APS];
    scan_sort(sc, order);
    top_header();
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 60, C_ACC_L, live ? "Scanning for networks..." : "Scan complete");
    char b[64];
    phrase(b, sizeof(b), "%d {1?network|networks} found " G_BULLET " %lu.%lu s", sc->n, (unsigned long)(ms / 1000),
           (unsigned long)(ms % 1000 / 100));
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 78, C_TEXT, b);
    phrase(b, sizeof(b), "Mode: %s", sc->dsi_mode ? "DSi Wi-Fi (open/WEP/WPA/WPA2)" : "DS Wi-Fi (open/WEP only)");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 92, C_DIM, b);
    // channel usage chart, channels 1..13
    int used[14] = { 0 };
    for (int i = 0; i < sc->n; i++)
        if (sc->ap[i].channel >= 1 && sc->ap[i].channel <= 13)
            used[sc->ap[i].channel]++;
    int maxu = 1;
    for (int c = 1; c <= 13; c++)
        maxu = DM_MAX(maxu, used[c]);
    ui_text(SCR_TOP, &font_small, 16, 108, C_DIM, "Networks per channel");
    for (int c = 1; c <= 13; c++)
    {
        int x = 16 + (c - 1) * 17;
        int h = used[c] * 44 / maxu;
        ui_rect(SCR_TOP, x, 164 - h, 13, h, (c == 1 || c == 6 || c == 11) ? C_ACC : C_ACC_D);
        char n[4];
        snprintf(n, sizeof(n), "%d", c);
        ui_text_center(SCR_TOP, &font_small, x + 6, 168, C_DIM, n);
    }
    if (sc->n)
    {
        phrase(b, sizeof(b), "Least crowded of 1/6/11: channel %d", dm_best_channel(sc));
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 180, C_TEXT, b);
    }

    ui_clear(SCR_BOT, C_BG);
    bot_title("Wi-Fi Scan", live ? "scanning" : "done");
    ui_text(SCR_BOT, &font_small, 6, 20, C_DIMMER, "Network");
    ui_text_right(SCR_BOT, &font_small, 150, 20, C_DIMMER, "Ch");
    ui_text(SCR_BOT, &font_small, 156, 20, C_DIMMER, "Signal");
    ui_text(SCR_BOT, &font_small, 196, 20, C_DIMMER, "Security");
    for (int r = 0; r < SCAN_ROWS && first + r < sc->n; r++)
    {
        const dm_ap *ap = &sc->ap[order[first + r]];
        int y = 32 + r * 15;
        int pct = dm_signal_percent(ap, sc->dsi_mode);
        uint16_t col = ap->compatible ? C_TEXT : C_DIMMER;
        ui_textn(SCR_BOT, &font_small, 6, y, col, ap->ssid[0] ? ap->ssid : tr("(hidden)"), 21);
        char ch[4];
        snprintf(ch, sizeof(ch), "%d", ap->channel);
        ui_text_right(SCR_BOT, &font_small, 150, y, C_DIM, ch);
        ui_bar(SCR_BOT, 156, y + 2, 34, 6, pct, pct >= 60 ? C_PASS : (pct >= 30 ? C_WARN : C_FAIL), C_PANEL2);
        ui_text(SCR_BOT, &font_small, 196, y, ap->security == DM_SEC_OPEN ? C_WARN : C_DIM, dm_sec_name(ap->security));
    }
    if (sc->n > SCAN_ROWS)
    {
        int track = SCAN_ROWS * 15;
        int h = DM_MAX(track * SCAN_ROWS / sc->n, 8);
        int y = 32 + (track - h) * first / (sc->n - SCAN_ROWS);
        ui_rect(SCR_BOT, SCR_W - 4, 32, 3, track, C_PANEL2);
        ui_rect(SCR_BOT, SCR_W - 4, y, 3, h, C_ACC_D);
    }
    bot_footer(live ? "A: finish now  B: cancel  " G_UP G_DOWN ": scroll" : "A: report  B: back  " G_UP G_DOWN ": scroll");
}

static bool g_scan_lines; // the section holds the last scan's result (not "cancelled")

static void scan_lines(dm_section *s)
{
    sec_kv(s, ST_NONE, "Wi-Fi mode", "%s", A.scan.dsi_mode ? "DSi (Atheros, WPA2 capable)" : "DS (open/WEP only)");
    sec_kv(s, ST_NONE, "Driver", "%s", plat_wifi_lib_version());
    dm_wifi_scan_report(&A.scan, s, A.privacy);
}

void wifi_scan_again(void)
{
    if (g_scan_lines)
        sec_again(SEC_WIFI, scan_lines);
}

static void scan_run(void)
{
    g_scan_lines = false;
    dm_section *s = sec_begin(SEC_WIFI);
    work_begin("Wi-Fi Scan", "Starting the wireless hardware...");
    bool ok = plat_wifi_init();
    work_end();
    if (!ok)
    {
        sec_fail(s, 60, "The Wi-Fi hardware did not start");
        sec_note(s, "A broken Wi-Fi board or antenna cable, or firmware settings with a bad Wi-Fi calibration.");
        sec_end(s);
        return;
    }
    plat_wifi_scan_start();
    A.scan_done = false; // System Info's "Last scan": a finished one
    uint64_t t0 = dm_time_us();
    int first = 0;
    bool cancelled = false;
    // scan for ~8 seconds (all channels are visited several times)
    for (int f = 0; f < 480; f++)
    {
        plat_frame();
        const plat_input *in = plat_in();
        if (f % 20 == 0 || (in->repeat & (K_UP | K_DOWN)))
        {
            plat_wifi_scan_get(&A.scan);
            if (in->repeat & K_DOWN)
                first++;
            if (in->repeat & K_UP)
                first--;
            first = DM_CLAMP(first, 0, DM_MAX(A.scan.n - SCAN_ROWS, 0));
            scan_draw(&A.scan, first, (uint32_t)((dm_time_us() - t0) / 1000), true);
            if (f == 0)
                plat_snapshot("wifi_scanning");
        }
        if (in->down & K_A)
            break;
        if (in->down & K_B)
        {
            cancelled = true;
            break;
        }
    }
    plat_wifi_scan_get(&A.scan);
    A.scan.scan_ms = (uint32_t)((dm_time_us() - t0) / 1000);
    plat_wifi_off();
    if (cancelled)
    {
        sec_skip(s, "Scan cancelled");
        sec_unscored(s);
        sec_end(s);
        return;
    }
    A.scan_done = true;
    // let the user browse the final list
    scan_draw(&A.scan, first, A.scan.scan_ms, false);
    plat_snapshot("wifi_scan");
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        int old = first;
        if (in->repeat & K_DOWN)
            first++;
        if (in->repeat & K_UP)
            first--;
        first = DM_CLAMP(first, 0, DM_MAX(A.scan.n - SCAN_ROWS, 0));
        if (first != old)
            scan_draw(&A.scan, first, A.scan.scan_ms, false);
        if (in->down & (K_A | K_B))
            break;
    }
    scan_lines(s);
    g_scan_lines = true;
    sec_end(s);
}

static void rerun_scan(int idx)
{
    (void)idx;
    scan_run();
}

void test_wifi_scan(void)
{
    scan_run();
    view_section(&A.sec[SEC_WIFI], rerun_scan);
}
