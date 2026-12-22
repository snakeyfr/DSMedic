// DS Medic - Wi-Fi scan and internet connection test screens.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ===========================================================================
// Wi-Fi scan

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
    snprintf(b, sizeof(b), "%d network%s found " G_BULLET " %lu.%lu s", sc->n, sc->n == 1 ? "" : "s",
             (unsigned long)(ms / 1000), (unsigned long)(ms % 1000 / 100));
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 78, C_TEXT, b);
    snprintf(b, sizeof(b), "Mode: %s", sc->dsi_mode ? "DSi Wi-Fi (open/WEP/WPA/WPA2)" : "DS Wi-Fi (open/WEP only)");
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
        snprintf(b, sizeof(b), "Least crowded of 1/6/11: channel %d", dm_best_channel(sc));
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
        ui_textn(SCR_BOT, &font_small, 6, y, col, ap->ssid[0] ? ap->ssid : "(hidden)", 21);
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

// ===========================================================================
// Network test

enum
{
    STEP_WAIT = 0,
    STEP_RUN,
    STEP_OK,
    STEP_BAD,
    STEP_NA,
};

typedef struct
{
    const char *name;
    int state;
    char detail[40];
} net_step;

enum
{
    NS_HW = 0,
    NS_CONNECT,
    NS_DHCP,
    NS_ROUTER,
    NS_DNS,
    NS_TCP,
    NS_HTTP,
    NS_PORTAL,
    NS_SPEED,
    NS_COUNT
};

static net_step g_ns[NS_COUNT] = {
    { "Wi-Fi hardware", 0, "" },     { "Join access point", 0, "" }, { "Get IP address (DHCP)", 0, "" },
    { "Router reachable", 0, "" },   { "DNS lookup", 0, "" },        { "Internet servers (TCP)", 0, "" },
    { "Web page (HTTP)", 0, "" },    { "Login page check", 0, "" },  { "Download speed", 0, "" },
};

static void net_draw(const char *status)
{
    top_header();
    top_identity(58);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 96, C_ACC_L, "Network Test");
    char lines[4][64];
    int n = ui_wrap(status, 40, lines, 4);
    for (int i = 0; i < n; i++)
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 116 + i * 11, C_TEXT, lines[i]);
    ui_clear(SCR_BOT, C_BG);
    bot_title("Network Test", "");
    for (int i = 0; i < NS_COUNT; i++)
    {
        const net_step *st = &g_ns[i];
        int y = 24 + i * 16;
        const char *g = G_BULLET;
        uint16_t c = C_DIMMER;
        switch (st->state)
        {
        case STEP_RUN:
            g = G_RIGHT;
            c = C_ACC;
            break;
        case STEP_OK:
            g = G_CHECK;
            c = C_PASS;
            break;
        case STEP_BAD:
            g = G_CROSS;
            c = C_FAIL;
            break;
        case STEP_NA:
            g = "-";
            c = C_DIMMER;
            break;
        default:
            break;
        }
        if (st->state == STEP_RUN)
            ui_round_rect(SCR_BOT, 2, y - 2, SCR_W - 4, 14, C_SEL);
        ui_text(SCR_BOT, &font_small, 8, y, c, g);
        ui_text(SCR_BOT, &font_small, 20, y, st->state == STEP_WAIT ? C_DIM : C_TEXT, st->name);
        ui_text_right(SCR_BOT, &font_small, SCR_W - 6, y, c, st->detail);
    }
    bot_footer("Please wait...  (B: cancel between steps)");
}

static void step(int i, int state, const char *fmt, ...) DM_PRINTF(3, 4);
static void step(int i, int state, const char *fmt, ...)
{
    g_ns[i].state = state;
    if (fmt)
    {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(g_ns[i].detail, sizeof(g_ns[i].detail), fmt, ap);
        va_end(ap);
    }
    else
        g_ns[i].detail[0] = 0;
}

// Redraws and gives the user a chance to cancel. Returns false if cancelled.
static bool net_show(const char *status)
{
    net_draw(status);
    plat_frame();
    return !(plat_in()->held & K_B);
}

static const struct
{
    const char *name;
    uint8_t ip[4];
    uint16_t port;
} k_probes[] = {
    { "Google DNS", { 8, 8, 8, 8 }, 53 },
    { "Cloudflare", { 1, 1, 1, 1 }, 80 },
    { "Quad9 DNS", { 9, 9, 9, 9 }, 53 },
};

static const struct
{
    const char *host, *path;
} k_speed[] = {
    { "ipv4.download.thinkbroadband.com", "/5MB.zip" },
    { "speedtest.tele2.net", "/10MB.zip" },
};

static char g_http[2048];

// DS mode cannot ask which saved slot was joined: take the first configured
// slot that the last scan saw, else the first configured slot.
static void joined_ssid(dm_net_result *r)
{
    if (r->ap_ssid[0])
        return;
    const dm_ap_slot *first = NULL;
    for (int i = 0; i < 6; i++)
    {
        const dm_ap_slot *a = &A.fwi.ap[i];
        if (!a->configured || !a->ssid[0])
            continue;
        if (!first)
            first = a;
        for (int j = 0; j < A.scan.n; j++)
            if (strcmp(A.scan.ap[j].ssid, a->ssid) == 0)
            {
                dm_strlcpy(r->ap_ssid, a->ssid, sizeof(r->ap_ssid));
                return;
            }
    }
    if (first)
        dm_strlcpy(r->ap_ssid, first->ssid, sizeof(r->ap_ssid));
}

static bool g_net_lines; // the section holds the last test's result (not "cancelled")
static int g_portal;     // -1 unknown, 0 none, 1 captive portal
static bool g_net_dsi, g_net_no_ap;

static void net_lines(dm_section *s)
{
    const dm_net_result *r = &A.net;
    sec_kv(s, ST_NONE, "Wi-Fi mode", "%s", g_net_dsi ? "DSi (WPA2 capable)" : "DS (open/WEP only)");
    dm_net_report(r, s, A.privacy);
    if (g_portal == 1)
    {
        sec_warn(s, 10, "A login page intercepts web traffic (captive portal)");
        sec_note(s, "Hotel or cafe Wi-Fi often needs a browser login first. The DS cannot complete most of them.");
    }
    else if (g_portal == 0)
        sec_kv(s, ST_PASS, "Login page", "none (direct internet)");
    if (r->http_ok && !r->throughput_kbs)
        sec_kv(s, ST_INFO, "Download", "speed test servers did not answer");
    if (r->http_date_unix)
    {
        sec_note(s, "The web server's clock was saved: the Clock test will now compare the RTC with internet "
                    "time.");
    }
    if (g_net_no_ap)
    {
        sec_note(s, A.hw.dsi_mode ? "Add a connection in System Settings > Internet, then run the test again."
                                  : "DS mode uses the Nintendo WFC settings (set up from a DS Wi-Fi game or "
                                    "the DS Lite/DSi settings) and only open or WEP networks.");
    }
}

static void result_again(sec_id id, void (*lines)(dm_section *s))
{
    dm_section *s = &A.sec[id];
    uint32_t ms = s->run_ms;
    sec_clear(s);
    lines(s);
    sec_finish(s);
    s->run_ms = ms;
}

void net_results_again(void)
{
    if (g_scan_lines)
        result_again(SEC_WIFI, scan_lines);
    if (g_net_lines)
        result_again(SEC_NETWORK, net_lines);
}

static void net_run(void)
{
    g_net_lines = false;
    dm_net_result *r = &A.net;
    memset(r, 0, sizeof(*r));
    r->ap_signal_pct = -1; // unknown until measured
    for (int i = 0; i < NS_COUNT; i++)
        step(i, STEP_WAIT, NULL);
    dm_section *s = sec_begin(SEC_NETWORK);
    bool cancelled = false;
    g_portal = -1;
    char portal_host[40] = "";

    step(NS_HW, STEP_RUN, NULL);
    net_show("Starting Wi-Fi...");
    plat_snapshot("network_start");
    r->wifi_hw_ok = plat_wifi_init();
    if (!r->wifi_hw_ok)
    {
        step(NS_HW, STEP_BAD, "failed");
        goto report;
    }
    step(NS_HW, STEP_OK, "%s", plat_wifi_dsi_mode() ? "DSi mode" : "DS mode");
    int nwfc = plat_wifi_wfc_count();
    if (nwfc <= 0)
    {
        step(NS_CONNECT, STEP_BAD, "no saved AP");
        dm_strlcpy(r->error, "No saved Wi-Fi connection was found", sizeof(r->error));
        r->attempted = true;
        goto report;
    }
    r->attempted = true;
    step(NS_CONNECT, STEP_RUN, "%d saved", nwfc);
    if (!net_show("Connecting with your saved Wi-Fi settings. This can take up to 30 seconds."))
    {
        cancelled = true;
        goto report;
    }
    if (plat_net_connect_start() < 0)
    {
        step(NS_CONNECT, STEP_BAD, "failed");
        dm_strlcpy(r->error, "Could not start the connection", sizeof(r->error));
        goto report;
    }
    int rc;
    uint32_t f = 0;
    while ((rc = plat_net_connect_poll(r)) == 0)
    {
        plat_frame();
        if (++f % 15 == 0)
        {
            if (r->associated && g_ns[NS_CONNECT].state == STEP_RUN)
            {
                step(NS_CONNECT, STEP_OK, "joined");
                step(NS_DHCP, STEP_RUN, NULL);
            }
            net_draw("Connecting with your saved Wi-Fi settings. This can take up to 30 seconds.");
        }
        if (plat_in()->down & K_B)
        {
            cancelled = true;
            break;
        }
    }
    if (r->associated)
        joined_ssid(r);
    if (cancelled)
        goto report;
    if (rc < 0)
    {
        if (r->associated)
        {
            step(NS_CONNECT, STEP_OK, "joined");
            step(NS_DHCP, STEP_BAD, "no address");
        }
        else
            step(NS_CONNECT, STEP_BAD, "failed");
        goto report;
    }
    step(NS_CONNECT, STEP_OK, "%lu ms", (unsigned long)r->assoc_ms);
    if (!r->dhcp_ok)
    {
        step(NS_DHCP, STEP_BAD, "no address");
        goto report;
    }
    if (A.privacy)
        step(NS_DHCP, STEP_OK, "OK");
    else
        step(NS_DHCP, STEP_OK, "%u.%u.%u.%u", r->ip[0], r->ip[1], r->ip[2], r->ip[3]);

    // router: any TCP answer (even "refused") proves it is reachable
    step(NS_ROUTER, STEP_RUN, NULL);
    if (!net_show("Checking the router..."))
    {
        cancelled = true;
        goto report;
    }
    {
        static const uint16_t ports[] = { 80, 53, 443 };
        for (unsigned i = 0; i < DM_ARRAY_LEN(ports) && !r->gw_ok; i++)
        {
            uint32_t ms = 0;
            int t = plat_net_tcp(r->gw, ports[i], 1500, &ms);
            if (t >= 0)
            {
                r->gw_ok = true;
                r->gw_ms = ms;
            }
        }
        if (r->gw_ok)
            step(NS_ROUTER, STEP_OK, "%lu ms", (unsigned long)r->gw_ms);
        else
            step(NS_ROUTER, STEP_NA, "no reply");
    }

    step(NS_DNS, STEP_RUN, NULL);
    if (!net_show("Looking up a web address (DNS)..."))
    {
        cancelled = true;
        goto report;
    }
    {
        uint8_t ip[4];
        dm_strlcpy(r->dns_host, "example.com", sizeof(r->dns_host));
        r->dns_ok = plat_net_dns(r->dns_host, ip, &r->dns_ms);
        if (r->dns_ok)
            step(NS_DNS, STEP_OK, "%lu ms", (unsigned long)r->dns_ms);
        else
            step(NS_DNS, STEP_BAD, "failed");
    }

    step(NS_TCP, STEP_RUN, NULL);
    if (!net_show("Contacting internet servers..."))
    {
        cancelled = true;
        goto report;
    }
    {
        int ok = 0;
        for (unsigned i = 0; i < DM_ARRAY_LEN(k_probes) && r->ntcp < 4; i++)
        {
            dm_net_probe *p = &r->tcp[r->ntcp++];
            p->name = k_probes[i].name;
            p->ok = plat_net_tcp(k_probes[i].ip, k_probes[i].port, 3000, &p->ms) == 1;
            if (p->ok)
                ok++;
            step(NS_TCP, STEP_RUN, "%d/%u", ok, i + 1);
            net_draw("Contacting internet servers...");
            plat_frame();
        }
        step(NS_TCP, ok ? STEP_OK : STEP_BAD, "%d of %d", ok, r->ntcp);
    }

    step(NS_HTTP, STEP_RUN, NULL);
    if (!net_show("Loading a web page..."))
    {
        cancelled = true;
        goto report;
    }
    {
        uint32_t first = 0, total = 0;
        dm_strlcpy(r->http_host, "example.com", sizeof(r->http_host));
        int32_t got = plat_net_http(r->http_host, "/", g_http, sizeof(g_http), 8000, &first, &total);
        uint64_t got_at = dm_time_us();
        if (got > 0)
        {
            r->http_status = dm_http_status(g_http);
            r->http_ok = r->http_status >= 200 && r->http_status < 400;
            r->http_ms = first;
            r->http_bytes = (uint32_t)got;
            char date[48];
            if (dm_http_header(g_http, "Date", date, sizeof(date)) > 0)
            {
                r->http_date_unix = dm_http_parse_date(date);
                if (r->http_date_unix)
                {
                    A.net_unix = r->http_date_unix;
                    A.net_unix_at_us = got_at;
                }
            }
        }
        if (r->http_ok)
            step(NS_HTTP, STEP_OK, "HTTP %d, %lu ms", r->http_status, (unsigned long)r->http_ms);
        else
            step(NS_HTTP, STEP_BAD, got > 0 ? "HTTP %d" : "failed", r->http_status);
    }

    step(NS_PORTAL, STEP_RUN, NULL);
    if (!net_show("Checking for a login page (captive portal)..."))
    {
        cancelled = true;
        goto report;
    }
    {
        uint32_t first = 0, total = 0;
        dm_strlcpy(portal_host, "detectportal.firefox.com", sizeof(portal_host));
        int32_t got = plat_net_http(portal_host, "/success.txt", g_http, sizeof(g_http), 6000, &first, &total);
        if (got > 0)
        {
            int st = dm_http_status(g_http);
            const char *body = strstr(g_http, "\r\n\r\n");
            g_portal = !(st == 200 && body && strstr(body, "success"));
            step(NS_PORTAL, g_portal ? STEP_BAD : STEP_OK, g_portal ? "intercepted" : "none");
        }
        else
            step(NS_PORTAL, STEP_NA, "no answer");
    }

    if (r->http_ok)
    {
        step(NS_SPEED, STEP_RUN, NULL);
        if (!net_show("Measuring the download speed (about 8 seconds)..."))
        {
            cancelled = true;
            goto report;
        }
        for (unsigned i = 0; i < DM_ARRAY_LEN(k_speed) && !r->throughput_kbs; i++)
        {
            uint32_t first = 0, total = 0;
            int32_t got = plat_net_http(k_speed[i].host, k_speed[i].path, g_http, sizeof(g_http), 8000, &first, &total);
            if (got > 32 * 1024 && dm_http_status(g_http) == 200 && total > first)
                r->throughput_kbs = (uint32_t)((uint64_t)got * 1000 / 1024 / DM_MAX(total, 1u));
        }
        if (r->throughput_kbs)
            step(NS_SPEED, STEP_OK, "%lu KB/s", (unsigned long)r->throughput_kbs);
        else
            step(NS_SPEED, STEP_NA, "not measured");
    }
    else
        step(NS_SPEED, STEP_NA, "skipped");

report:
    net_draw(cancelled ? "Cancelled." : "Finished.");
    plat_snapshot("network_steps");
    plat_net_disconnect();
    for (int i = 0; i < 60; i++)
        plat_frame();
    wait_release();
    if (cancelled)
    {
        sec_skip(s, "Network test cancelled");
        sec_unscored(s);
        sec_end(s);
        return;
    }
    A.net_done = true;
    g_net_dsi = plat_wifi_dsi_mode();
    g_net_no_ap = !r->associated && plat_wifi_wfc_count() <= 0;
    net_lines(s);
    g_net_lines = true;
    sec_end(s);
}

static void rerun_net(int idx)
{
    (void)idx;
    net_run();
}

void test_network(void)
{
    if (!ask_yes_no("Network Test",
                    "Connects with the Wi-Fi settings saved on this console, then checks the router, DNS, internet "
                    "servers, a web page and the download speed.\n\nNo personal data is sent.",
                    "Start", "Cancel"))
        return;
    net_run();
    view_section(&A.sec[SEC_NETWORK], rerun_net);
}
