// DS Medic - the network test: connects with the console's saved Wi-Fi
// settings and checks one step after the other, from the router to a download.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdarg.h>
#include <string.h>

// ---- everything that this test connects to, besides your router ----------

// to see whether the internet can be reached: it only connects, and sends nothing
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

// to look up a name and load a page
#define WEB_PAGE "example.com"

// whether a login page is in between, as in hotels: this one always says "success"
#define LOGIN_CHECK "detectportal.firefox.com"

// for the speed: the second one if the first does not answer
static const struct
{
    const char *host, *path;
} k_speed[] = {
    { "ipv4.download.thinkbroadband.com", "/5MB.zip" },
    { "speedtest.tele2.net", "/10MB.zip" },
};

// ----------------------------------------------------------------------------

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
        vphrase(g_ns[i].detail, sizeof(g_ns[i].detail), fmt, ap);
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

void net_results_again(void)
{
    if (g_net_lines)
        sec_again(SEC_NETWORK, net_lines);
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
        dm_strlcpy(r->dns_host, WEB_PAGE, sizeof(r->dns_host));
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
        dm_strlcpy(r->http_host, WEB_PAGE, sizeof(r->http_host));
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
        dm_strlcpy(portal_host, LOGIN_CHECK, sizeof(portal_host));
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
